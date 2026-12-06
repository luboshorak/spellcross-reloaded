//=============================================================================
// Spellcross Reloaded
// https://github.com/luboshorak/spellcross-reloaded
// CPAL-1.0 applies only to designated project-owned contributions.
// Previously granted MIT and third-party rights remain in force.
//=============================================================================
/*
 * The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
 * Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
 * The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
 * The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
 * Contributor: see docs/legal/AUTHORS.md and the Git history.
 * SPDX-License-Identifier: CPAL-1.0
 * Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.
 */


#include "../form_level.h"
#include "level_internal.h"
#include "../../main.h"
#include "../../spellcross.h"
#include "../../other.h"
#include "../../game_menu_bar.h"
#include "../../game_dialogs.h"
#include "../../strategic_ui_theme.h"
#include "../../runtime_diagnostics.h"
#include "../../campaign_company_identity.h"
#include "../../strategic_unit_timer_rules.h"
#include "../../strategic_commander_experience_rules.h"
#include "../../strategic_battle_recovery_rules.h"
#include "../../strategic_mission_flow.h"
#include "../../portable_level_def_path.h"
#include "../../LZ_spell.h"
#include <wx/choicdlg.h>
#include <wx/filedlg.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <limits>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using spellcross_level_detail::GetStrategicSaveSlotPath;
using spellcross_level_detail::PeekStrategicSaveSummary;
using spellcross_level_detail::GetStrategicStatePath;
using spellcross_level_detail::FindPreviousLevelSavePath;
using spellcross_level_detail::ChooseStartTerritories_NoBriefing;
using spellcross_level_detail::GetStableBaseDir;
using spellcross_level_detail::GetCumulativeResearchFlags;
using spellcross_level_detail::StrategicLevelNumberFromPath;
using spellcross_level_detail::ParseJsonIntField;
using spellcross_level_detail::ParseJsonStringField;
using spellcross_level_detail::to_upper;
using spellcross_level_detail::to_lower;
using spellcross_level_detail::trim;
using spellcross_level_detail::kResourcesMetaTerritoryId;

namespace
{
    // ---------------------------------------------------------------------
    // Original Spellcross BIG_MAP.SAV support.
    //
    // The binary layout below follows the original-save parser from
    // Stanislav Maslan's Spellcross Mod Launcher.  We intentionally keep the
    // decoder local to the strategic frame instead of pulling the launcher
    // project in as a dependency: this project already contains the same
    // Spellcross LZW codec used for map assets.
    // ---------------------------------------------------------------------
    constexpr size_t kOriginalBigMapMinSize = 21165;
    constexpr size_t kOriginalBigMapLevelOffset = 0x4834;
    constexpr size_t kOriginalBigMapRoundOffset = 0x4835;
    constexpr size_t kOriginalBigMapUnitsOffset = 0x396C;
    constexpr size_t kOriginalBigMapCommandersOffset = 0x45CC;
    constexpr size_t kOriginalBigMapTerritoriesOffset = 0x48E3;
    constexpr size_t kOriginalBigMapUnitAvailabilityOffset = 0x38B8;
    constexpr size_t kOriginalBigMapPlayerRankOffset = 0x50ED;
    constexpr size_t kOriginalBigMapPlayerXpOffset = 0x50EF;
    constexpr size_t kOriginalBigMapMoneyOffset = 0x50F9;
    constexpr size_t kOriginalBigMapResearchPoolOffset = 0x50FD;

    static uint16_t OriginalReadU16(const std::vector<uint8_t>& data, size_t off)
    {
        if (off + 2 > data.size()) return 0;
        return static_cast<uint16_t>(data[off]) |
            (static_cast<uint16_t>(data[off + 1]) << 8);
    }

    static int16_t OriginalReadI16(const std::vector<uint8_t>& data, size_t off)
    {
        return static_cast<int16_t>(OriginalReadU16(data, off));
    }

    static uint32_t OriginalReadU32(const std::vector<uint8_t>& data, size_t off)
    {
        if (off + 4 > data.size()) return 0;
        return static_cast<uint32_t>(data[off]) |
            (static_cast<uint32_t>(data[off + 1]) << 8) |
            (static_cast<uint32_t>(data[off + 2]) << 16) |
            (static_cast<uint32_t>(data[off + 3]) << 24);
    }

    static int32_t OriginalReadI32(const std::vector<uint8_t>& data, size_t off)
    {
        return static_cast<int32_t>(OriginalReadU32(data, off));
    }

    static std::string OriginalReadString(const std::vector<uint8_t>& data,
        size_t off, size_t maxLen)
    {
        if (off >= data.size())
            return {};
        const size_t end = std::min(data.size(), off + maxLen);
        size_t n = off;
        while (n < end && data[n] != 0)
            ++n;
        std::string out(reinterpret_cast<const char*>(data.data() + off), n - off);
        while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back())))
            out.pop_back();
        return out;
    }

    static std::string OriginalCp895ToUtf8(const std::string& value)
    {
        if (value.empty())
            return {};
        const wxString converted(char2wstringCP895(value.c_str()));
        const wxScopedCharBuffer utf8 = converted.ToUTF8();
        return utf8 ? std::string(utf8.data()) : value;
    }

    enum class OriginalMissionAssetSet
    {
        Unknown = 0,
        English,
        Czech
    };

    static std::string OriginalLowerAscii(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    static const std::unordered_set<std::string>& OriginalCzechOnlyMissionTokens()
    {
        // Mission DEFs present in the supplied Czech COMMON.FS but absent from
        // the supplied English COMMON.FS.  English is therefore a strict
        // gameplay-content subset of Czech for these tactical missions.
        static const std::unordered_set<std::string> tokens = {
            "m03_02a", "m03_06a", "m03_08a", "m03_10a", "m03_11a",
            "m04_03a", "m04_03b", "m04_03c", "m04_06a", "m04_06b",
            "m04_06c", "m04_08a", "m04_09a", "m04_09b", "m04_13a",
            "m04_15a", "m05_06a", "m05_06b", "m06_01a", "m06_03a",
            "m06_05a", "m06_08a", "m06_08b", "m06_09a", "m06_09b",
            "m06_12d", "m07_04a", "m07_04b", "m07_06a", "m07_09a",
            "m07_10a", "m07_12a", "m08_05a", "m08_07a", "m08_07b",
            "m08_14a", "m08_15a", "m09_03a", "m09_05a", "m09_07a",
            "m09_09a"
        };
        return tokens;
    }

    static bool OriginalIsTacticalMissionDefName(const std::string& name)
    {
        static const std::regex missionRe(R"(^M[0-9]{2}_[0-9]{2}[A-Z]?\.DEF$)",
            std::regex_constants::icase);
        return std::regex_match(name, missionRe);
    }

    static OriginalMissionAssetSet OriginalDetectMissionAssetSet(SpellData* spellData)
    {
        if (!spellData || !spellData->GetCommonFS())
            return OriginalMissionAssetSet::Unknown;

        int missionDefCount = 0;
        int czechOnlyPresent = 0;
        const auto& czechOnly = OriginalCzechOnlyMissionTokens();
        for (const auto& rawName : spellData->GetCommonFS()->GetFileNames("*.DEF"))
        {
            if (!OriginalIsTacticalMissionDefName(rawName))
                continue;
            ++missionDefCount;
            std::string stem = OriginalLowerAscii(std::filesystem::path(rawName).stem().string());
            if (czechOnly.count(stem) != 0)
                ++czechOnlyPresent;
        }

        // Exact clean retail sets supplied with the project/reference data:
        // ENG = 95 tactical mission DEFs, CZ = 136 (ENG + 41 CZ-only).
        // Requiring the full CZ-only set avoids mislabelling partially modded
        // data as the Czech retail set.
        if (czechOnlyPresent == static_cast<int>(czechOnly.size()) && missionDefCount >= 136)
            return OriginalMissionAssetSet::Czech;
        if (czechOnlyPresent == 0 && missionDefCount == 95)
            return OriginalMissionAssetSet::English;
        return OriginalMissionAssetSet::Unknown;
    }

    static std::vector<std::string> OriginalFindCzechOnlyMissionsInSave(
        const std::vector<uint8_t>& raw, const LevelData& level)
    {
        std::set<std::string> unique;
        const auto& czechOnly = OriginalCzechOnlyMissionTokens();
        for (const auto& territory : level.territories)
        {
            const int index = territory.id - 1;
            if (index < 0)
                continue;
            const size_t off = kOriginalBigMapTerritoriesOffset +
                static_cast<size_t>(index) * 56;
            if (off + 56 > raw.size())
                continue;

            std::string mission = OriginalLowerAscii(OriginalReadString(raw, off + 14, 13));
            if (mission.size() > 4 && mission.substr(mission.size() - 4) == ".def")
                mission.resize(mission.size() - 4);
            if (czechOnly.count(mission) != 0)
                unique.insert(mission);
        }
        return std::vector<std::string>(unique.begin(), unique.end());
    }

    static bool DecodeOriginalBigMapSave(const std::filesystem::path& inputPath,
        std::vector<uint8_t>& raw, std::string* error)
    {
        namespace fs = std::filesystem;
        raw.clear();

        fs::path path = inputPath;
        std::error_code ec;
        if (fs::is_directory(path, ec))
            path /= "BIG_MAP.SAV";

        std::ifstream f(path, std::ios::binary);
        if (!f)
        {
            if (error) *error = "Cannot open BIG_MAP.SAV.";
            return false;
        }

        std::vector<uint8_t> compressed((std::istreambuf_iterator<char>(f)),
            std::istreambuf_iterator<char>());
        if (compressed.empty())
        {
            if (error) *error = "BIG_MAP.SAV is empty.";
            return false;
        }

        LZWexpand decoder(100000);
        std::vector<uint8_t>& decoded = decoder.Decode(
            compressed.data(), compressed.data() + compressed.size());
        if (decoded.empty())
        {
            if (error) *error = "Spellcross LZW decompression failed.";
            return false;
        }
        raw.assign(decoded.begin(), decoded.end());

        if (raw.size() < kOriginalBigMapMinSize)
        {
            if (error)
            {
                std::ostringstream ss;
                ss << "Decompressed BIG_MAP.SAV is too small (" << raw.size()
                   << " bytes, expected at least " << kOriginalBigMapMinSize << ").";
                *error = ss.str();
            }
            return false;
        }

        const uint32_t researchCount = OriginalReadU32(raw, 0);
        if (researchCount > 200)
        {
            if (error) *error = "BIG_MAP.SAV has an invalid research-record count.";
            return false;
        }

        const int level = static_cast<int>(raw[kOriginalBigMapLevelOffset]);
        if (level < 1 || level > 10)
        {
            if (error) *error = "BIG_MAP.SAV contains an invalid strategic level number.";
            return false;
        }

        return true;
    }

}

static std::string EscapeJson(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s)
    {
        switch (c)
        {
        case '\\': out += "\\\\"; break;
        case '"':  out += "\\\""; break;
        case '\n': out += "\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

static std::string NowIsoLocal()
{
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    return std::string(buf);
}

static wxString RankNameCz(int rank)
{
    switch (rank)
    {
    case 0: return wxString(L"Lieutenant");
    case 1: return wxString(L"First Lieutenant");
    case 2: return wxString(L"Captain");
    case 3: return wxString(L"Major");
    case 4: return wxString(L"Lieutenant Colonel");
    case 5: return wxString(L"Colonel");
    case 6: return wxString(L"Major General");
    case 7: return wxString(L"Lieutenant General");
    case 8: return wxString(L"General");
    default: return wxString::Format(L"Hodnost %d", rank);
    }
}


// Forward declarations (definitions are later in this file)

// ------------------------------------------------------------------
// Research persistence glue.
// Research has a larger nested state than the core strategic save arguments,
// so it is passed through a narrow thread-local view while the common JSON
// reader/writer handles the campaign fields (including statistics) directly.
// ------------------------------------------------------------------
struct ResearchPersistSaveView
{
    int activeId = -1;
    int activeIndex = -1;
    int allocPerTurn = 0;
    const std::unordered_map<int, int>* progressById = nullptr;
    const std::unordered_set<int>* completed = nullptr;
};

struct ResearchPersistLoadView
{
    int* activeId = nullptr;
    int* activeIndex = nullptr;
    int* allocPerTurn = nullptr;
    std::unordered_map<int, int>* progressById = nullptr;
    std::unordered_set<int>* completed = nullptr;
};

static thread_local const ResearchPersistSaveView* g_researchPersistSave = nullptr;
static thread_local ResearchPersistLoadView* g_researchPersistLoad = nullptr;

// ------------------------------------------------------------------
// Unit-state persistence glue (same pattern as research)
// ------------------------------------------------------------------
struct UnitStatePersistSaveView
{
    const std::vector<StrategicLevelFrame::UnitInstanceState>* states = nullptr;
};

struct UnitStatePersistLoadView
{
    std::vector<StrategicLevelFrame::UnitInstanceState>* states = nullptr;
};

static thread_local const UnitStatePersistSaveView* g_unitStatePersistSave = nullptr;
static thread_local UnitStatePersistLoadView* g_unitStatePersistLoad = nullptr;

// ------------------------------------------------------------------
// Hierarchy persistence glue. The compact records only reference the stable
// unit/commander UIDs already persisted by the common strategic state writer.
// ------------------------------------------------------------------
struct HierarchyPersistSaveView
{
    const std::vector<StrategicLevelFrame::HierarchyPersistRec>* records = nullptr;
};

struct HierarchyPersistLoadView
{
    std::vector<StrategicLevelFrame::HierarchyPersistRec>* records = nullptr;
};

static thread_local const HierarchyPersistSaveView* g_hierarchyPersistSave = nullptr;
static thread_local HierarchyPersistLoadView* g_hierarchyPersistLoad = nullptr;

// ------------------------------------------------------------------
// Mission-flow persistence: time limits, campaign events and counter-attacks.
// These are strategic state too; resetting them on load changes the campaign.
// ------------------------------------------------------------------
struct MissionFlowPersistSaveView
{
    const std::unordered_map<int, int>* timeoutTurn = nullptr;
    const std::set<int>* triggeredEvents = nullptr;
    const std::unordered_map<int, int>* activatedEvents = nullptr;
    const std::vector<StrategicLevelFrame::CounterAttackState>* counterAttacks = nullptr;
    const int* nextAttackId = nullptr;
    const int* lastEnemyAttackTurn = nullptr;
};

struct MissionFlowPersistLoadView
{
    std::unordered_map<int, int>* timeoutTurn = nullptr;
    std::set<int>* triggeredEvents = nullptr;
    std::unordered_map<int, int>* activatedEvents = nullptr;
    std::vector<StrategicLevelFrame::CounterAttackState>* counterAttacks = nullptr;
    int* nextAttackId = nullptr;
    int* lastEnemyAttackTurn = nullptr;
};

static thread_local const MissionFlowPersistSaveView* g_missionFlowPersistSave = nullptr;
static thread_local MissionFlowPersistLoadView* g_missionFlowPersistLoad = nullptr;


static bool LoadStrategicStateFile(
    const std::filesystem::path& path,
    const LevelData& level,
    int& turn,
    int& money,
    int& research,
    int& selected_territory,
    StrategicLevelFrame::PlayerProgress& player,
    std::unordered_map<int, std::string>& territoryMission,
    std::unordered_map<int, int>& territoryLaunchCount,
    std::vector<LevelData::PlayerUnitAdd>& units,
    std::vector<StrategicLevelFrame::CommanderRec>& playerCommanders,
    std::vector<StrategicLevelFrame::CommanderRec>& availableCommanders,
    int& cmdGenWindowStartTurn,
    int& cmdGenCountInWindow,
    bool& gameModeEnabled,
    std::vector<int>& ownedTerritories,
    std::unordered_map<int, StrategicLevelFrame::TerritoryResourceState>& territoryResources,
    StrategicLevelFrame::LossStats* lossStats,
    StrategicLevelFrame::MissionStats* missionStats,
    std::string* out_level_def,
    std::string* out_timestamp,
    int* out_difficulty);

static bool SaveStrategicStateFile(
    const std::filesystem::path& path,
    const LevelData& level,
    int turn,
    int money,
    int research,
    int selected_territory,
    const StrategicLevelFrame::PlayerProgress& player,
    const std::unordered_map<int, std::string>& territoryMission,
    const std::unordered_map<int, int>& territoryLaunchCount,
    const std::vector<LevelData::PlayerUnitAdd>& units,
    const std::vector<StrategicLevelFrame::CommanderRec>& playerCommanders,
    const std::vector<StrategicLevelFrame::CommanderRec>& availableCommanders,
    int cmdGenWindowStartTurn,
    int cmdGenCountInWindow,
    bool gameModeEnabled,
    const std::vector<int>& ownedTerritories,
    const std::unordered_map<int, StrategicLevelFrame::TerritoryResourceState>& territoryResources,
    const StrategicLevelFrame::LossStats* lossStats,
    const StrategicLevelFrame::MissionStats* missionStats,
    int difficulty,
    const std::string& timestamp);


static std::string LevelKeyFromSourcePath(const std::string& src)
{
    // English identifiers/comments, Czech UI is fine elsewhere.
    // We want stable per-level key like "level_03" even if path differs.
    std::filesystem::path p(src);
    std::string stem = p.stem().string(); // e.g. "LEVEL_03"
    stem = to_lower(stem);
    if (stem.empty())
        stem = "unknown_level";
    return stem;
}

static std::filesystem::path GetStrategicSaveDir(const LevelData& level)
{
    namespace fs = std::filesystem;
    std::error_code ec;

    // One stable root for ALL strategic saves (autosave + slots)
    fs::path dir = fs::path(GetStableBaseDir()) / "save" / "strategic" / LevelKeyFromSourcePath(level.source_path);
    fs::create_directories(dir, ec);
    return dir;
}


std::filesystem::path spellcross_level_detail::GetStrategicSaveSlotPath(const LevelData& level, int slot)
{
    namespace fs = std::filesystem;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "slot_%02d.json", slot);

    // The retail game has ONE set of nine player save slots for the entire
    // campaign. Level-specific directories remain for internal autosaves only.
    const fs::path root = fs::path(GetStableBaseDir()) / "save" / "strategic";
    std::error_code ec;
    fs::create_directories(root, ec);
    const fs::path globalSlot = root / buf;

    // Non-destructive migration from the former level_XX/slot_YY.json layout:
    // the most recently written copy wins if this global slot is still empty.
    // All legacy saves remain in their original folders for manual recovery.
    // This helper is called for every Options-page repaint. Scan old save
    // directories only once per global slot, not every frame.
    static std::unordered_set<std::string> migrationAttempted;
    if (!fs::exists(globalSlot, ec) &&
        migrationAttempted.insert(globalSlot.lexically_normal().string()).second)
    {
        fs::path newest;
        fs::file_time_type newestTime = fs::file_time_type::min();
        ec.clear();
        fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
        const fs::directory_iterator end;
        for (; !ec && it != end; it.increment(ec))
        {
            std::error_code entryEc;
            if (!it->is_directory(entryEc) || entryEc)
                continue;
            const std::string dirName = to_lower(it->path().filename().string());
            if (dirName.rfind("level_", 0) != 0)
                continue;
            const fs::path candidate = it->path() / buf;
            if (!fs::is_regular_file(candidate, entryEc) || entryEc)
                continue;
            const auto mtime = fs::last_write_time(candidate, entryEc);
            if (entryEc)
                continue;
            if (newest.empty() || mtime > newestTime)
            {
                newest = candidate;
                newestTime = mtime;
            }
        }
        ec.clear();
        if (!newest.empty())
            fs::copy_file(newest, globalSlot, fs::copy_options::skip_existing, ec);
    }
    return globalSlot;
}

bool spellcross_level_detail::PeekStrategicSaveSummary(const std::filesystem::path& path, int& outMoney, int& outRank, int& outExp, std::string& outTs)
{
    outMoney = 0; outRank = 0; outExp = 0; outTs.clear();

    std::ifstream f(path);
    if (!f)
        return false;

    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.empty())
        return false;

    std::smatch m;
    if (std::regex_search(data, m, std::regex("\"money\"\\s*:\\s*(-?\\d+)")) && m.size() > 1)
        outMoney = std::stoi(m[1].str());

    // timestamp optional
    std::regex ts_re("\"timestamp\"\\s*:\\s*\"([^\"]*)\"");
    if (std::regex_search(data, m, ts_re) && m.size() > 1)
        outTs = m[1].str();

    // player object optional
    std::regex player_obj_re("\"player\"\\s*:\\s*\\{([^}]*)\\}");
    if (std::regex_search(data, m, player_obj_re) && m.size() > 1)
    {
        const std::string pobj = m[1].str();
        (void)ParseJsonIntField(pobj, "rank", outRank);
        (void)ParseJsonIntField(pobj, "experience", outExp);
    }

    return true;
}

bool StrategicLevelFrame::SaveStrategicGameToPath(const std::filesystem::path& path, bool notify)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!path.parent_path().empty())
        fs::create_directories(path.parent_path(), ec);

    ResearchPersistSaveView rsv;
    rsv.activeId = m_researchActiveId;
    rsv.activeIndex = m_researchActiveIndex;
    rsv.allocPerTurn = m_researchAllocPerTurn;
    rsv.progressById = &m_researchProgressById;
    rsv.completed = &m_researchCompleted;
    const ResearchPersistSaveView* prevR = g_researchPersistSave;
    g_researchPersistSave = &rsv;

    UnitStatePersistSaveView usv;
    usv.states = &m_unitStates;
    const UnitStatePersistSaveView* prevU = g_unitStatePersistSave;
    g_unitStatePersistSave = &usv;

    const std::vector<HierarchyPersistRec> hierarchyRecords = CaptureHierarchyAssignments();
    HierarchyPersistSaveView hsv;
    hsv.records = &hierarchyRecords;
    const HierarchyPersistSaveView* prevH = g_hierarchyPersistSave;
    g_hierarchyPersistSave = &hsv;

    MissionFlowPersistSaveView mfsv;
    mfsv.timeoutTurn = &m_territoryTimeoutTurn;
    mfsv.triggeredEvents = &m_triggeredLevelEvents;
    mfsv.activatedEvents = &m_activatedEvents;
    mfsv.counterAttacks = &m_counterAttacks;
    mfsv.nextAttackId = &m_nextCounterAttackId;
    mfsv.lastEnemyAttackTurn = &m_lastEnemyAttackTurn;
    const MissionFlowPersistSaveView* prevMF = g_missionFlowPersistSave;
    g_missionFlowPersistSave = &mfsv;

    const bool saved = SaveStrategicStateFile(path, m_level, m_turn, m_money, m_research, m_selectedTerritory, m_player,
        m_territoryCurrentMission, m_territoryLaunchCount, m_playerUnits,
        m_playerCommanders, m_availableCommanders, m_cmdGenWindowStartTurn, m_cmdGenCountInWindow,
        m_gameModeEnabled, m_ownedTerritories, m_territoryResources,
        &m_lossStats, &m_stats,
        m_main ? (int)m_main->GetGameDifficulty() : (int)SpellMap::GameDifficulty::NORMAL,
        /*timestamp*/NowIsoLocal());

    g_missionFlowPersistSave = prevMF;
    g_hierarchyPersistSave = prevH;
    g_unitStatePersistSave = prevU;
    g_researchPersistSave = prevR;

    spellcross_diag::Log(saved ? spellcross_diag::Level::Info : spellcross_diag::Level::Error,
        "SAVE", "Strategic save result=%d chapter_turn=%d selected=%d",
        static_cast<int>(saved), m_turn, m_selectedTerritory);
    m_originalStrategicDirty = true;
    if (notify)
        spellcross_dialog_ui::ShowThemedMessage(saved ? "Game saved." : "Save game failed.", "Save game",
            wxOK | (saved ? wxICON_INFORMATION : wxICON_ERROR), this);
    return saved;
}

void StrategicLevelFrame::SaveStrategicGameToSlot(int slot, bool notify)
{
    slot = std::clamp(slot, 1, 10);
    SaveStrategicGameToPath(GetStrategicSaveSlotPath(m_level, slot), false);
    if (notify)
        spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Saved to slot %02d.", slot), "Save game", wxOK | wxICON_INFORMATION, this);
}

void StrategicLevelFrame::LoadStrategicGameFromSlot(int slot, bool notify)
{
    slot = std::clamp(slot, 1, 10);
    const auto path = GetStrategicSaveSlotPath(m_level, slot);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
    {
        if (notify)
            spellcross_dialog_ui::ShowThemedMessage("This slot is empty.", "Load game", wxOK | wxICON_WARNING, this);
        return;
    }

    // Cross-chapter slots must resolve and load their OWN LEVEL_XX.DEF before
    // mutating this frame. The shared loader already handles save portability,
    // chapter switching and recreating the strategic window safely.
    if (m_main)
    {
        // The native Options click handler still refreshes this frame after
        // returning. Defer replacement until that event finishes to avoid
        // refreshing a frame the shared loader has just destroyed.
        MainFrame* main = m_main;
        main->CallAfter([main, path]() { (void)main->OpenStrategicSaveGame(path); });
        return;
    }

    std::string loaded_level_def;
    std::string ts;
    int loadedDifficulty = m_main ? (int)m_main->GetGameDifficulty() : (int)SpellMap::GameDifficulty::NORMAL;

    int loadedResearchActiveId = -1;
    int loadedResearchActiveIndex = -1;
    int loadedResearchAllocPerTurn = 0;
    std::unordered_map<int, int> loadedResearchProgress;
    std::unordered_set<int> loadedResearchCompleted;
    ResearchPersistLoadView rlv;
    rlv.activeId = &loadedResearchActiveId;
    rlv.activeIndex = &loadedResearchActiveIndex;
    rlv.allocPerTurn = &loadedResearchAllocPerTurn;
    rlv.progressById = &loadedResearchProgress;
    rlv.completed = &loadedResearchCompleted;
    ResearchPersistLoadView* prevRL = g_researchPersistLoad;
    g_researchPersistLoad = &rlv;

    std::vector<UnitInstanceState> loadedUnitStates;
    UnitStatePersistLoadView ulv;
    ulv.states = &loadedUnitStates;
    UnitStatePersistLoadView* prevUL = g_unitStatePersistLoad;
    g_unitStatePersistLoad = &ulv;

    std::vector<HierarchyPersistRec> loadedHierarchy;
    HierarchyPersistLoadView hlv;
    hlv.records = &loadedHierarchy;
    HierarchyPersistLoadView* prevHL = g_hierarchyPersistLoad;
    g_hierarchyPersistLoad = &hlv;

    MissionFlowPersistLoadView mflv;
    mflv.timeoutTurn = &m_territoryTimeoutTurn;
    mflv.triggeredEvents = &m_triggeredLevelEvents;
    mflv.activatedEvents = &m_activatedEvents;
    mflv.counterAttacks = &m_counterAttacks;
    mflv.nextAttackId = &m_nextCounterAttackId;
    mflv.lastEnemyAttackTurn = &m_lastEnemyAttackTurn;
    MissionFlowPersistLoadView* prevMFL = g_missionFlowPersistLoad;
    g_missionFlowPersistLoad = &mflv;

    if (!LoadStrategicStateFile(path, m_level, m_turn, m_money, m_research, m_selectedTerritory, m_player,
        m_territoryCurrentMission, m_territoryLaunchCount, m_playerUnits,
        m_playerCommanders, m_availableCommanders, m_cmdGenWindowStartTurn, m_cmdGenCountInWindow,
        m_gameModeEnabled, m_ownedTerritories, m_territoryResources,
        &m_lossStats, &m_stats,
        &loaded_level_def, &ts, &loadedDifficulty))
    {
        g_missionFlowPersistLoad = prevMFL;
        g_hierarchyPersistLoad = prevHL;
        g_unitStatePersistLoad = prevUL;
        g_researchPersistLoad = prevRL;
        if (notify)
            spellcross_dialog_ui::ShowThemedMessage("Failed to load the saved game.", "Load game", wxOK | wxICON_ERROR, this);
        return;
    }
    g_missionFlowPersistLoad = prevMFL;
    g_hierarchyPersistLoad = prevHL;
    g_unitStatePersistLoad = prevUL;
    g_researchPersistLoad = prevRL;
    if (m_main) m_main->SetGameDifficulty((SpellMap::GameDifficulty)std::clamp(loadedDifficulty, 0, 2));
    m_unitStates = std::move(loadedUnitStates);
    m_researchActiveId = loadedResearchActiveId;
    m_researchActiveIndex = loadedResearchActiveIndex;
    m_researchAllocPerTurn = loadedResearchAllocPerTurn;
    m_researchProgressById = std::move(loadedResearchProgress);
    m_researchCompleted = std::move(loadedResearchCompleted);

    NormalizeCommanderIdentities();
    RestoreHierarchyAssignments(loadedHierarchy);

    if (spellcross_menu::Model(this))
    {
        auto* item = spellcross_menu::Model(this)->FindItem(ID_MENU_GAME_MODE_TOGGLE);
        if (item) item->Check(m_gameModeEnabled);
    }

    if (!loaded_level_def.empty() && loaded_level_def != m_level.source_path)
    {
        if (!m_main)
        {
            if (notify)
            {
                wxString msg;
                msg << L"This save belongs to a different level/DEF:\n\n";
                msg << wxString::FromUTF8(loaded_level_def) << L"\n\n";
                msg << L"Current level is:\n\n";
                msg << wxString::FromUTF8(m_level.source_path) << L"\n";
                spellcross_dialog_ui::ShowThemedMessage(msg, L"Load game", wxOK | wxICON_WARNING, this);
            }
            return;
        }

        LevelData lvl;
        std::string err;
        LevelLoader loader;
        if (!loader.LoadLevelDef(loaded_level_def, lvl, &err))
        {
            if (notify)
                spellcross_dialog_ui::ShowThemedMessage(L"Failed to load the level DEF from this save:\n" + wxString::FromUTF8(err),
                    L"Load game", wxOK | wxICON_ERROR, this);
            return;
        }

        int turn = 1, money = 0, research = 0, selTerr = -1;
        PlayerProgress pl;
        std::unordered_map<int, std::string> terrMission;
        std::unordered_map<int, int> terrLaunch;
        std::vector<LevelData::PlayerUnitAdd> units;
        std::string def2, ts2;
        std::vector<CommanderRec> playerCmds2;
        std::vector<CommanderRec> availCmds2;
        int windowStart2 = 1;
        int genCount2 = 0;
        bool gm2 = false;
        std::vector<int> owned2;
        std::unordered_map<int, TerritoryResourceState> terrRes;
        LossStats loadedLossStats2{};
        MissionStats loadedMissionStats2{};
        int loadedDifficulty2 = loadedDifficulty;

        int resActiveId2 = -1;
        int resActiveIndex2 = -1;
        int resAllocPerTurn2 = 0;
        std::unordered_map<int, int> resProgressById2;
        std::unordered_set<int> resCompleted2;
        ResearchPersistLoadView rlv2;
        rlv2.activeId = &resActiveId2;
        rlv2.activeIndex = &resActiveIndex2;
        rlv2.allocPerTurn = &resAllocPerTurn2;
        rlv2.progressById = &resProgressById2;
        rlv2.completed = &resCompleted2;
        ResearchPersistLoadView* prevRL2 = g_researchPersistLoad;
        g_researchPersistLoad = &rlv2;

        std::vector<UnitInstanceState> loadedUnitStates2;
        UnitStatePersistLoadView ulv2;
        ulv2.states = &loadedUnitStates2;
        UnitStatePersistLoadView* prevUL2 = g_unitStatePersistLoad;
        g_unitStatePersistLoad = &ulv2;

        std::vector<HierarchyPersistRec> loadedHierarchy2;
        HierarchyPersistLoadView hlv2;
        hlv2.records = &loadedHierarchy2;
        HierarchyPersistLoadView* prevHL2 = g_hierarchyPersistLoad;
        g_hierarchyPersistLoad = &hlv2;

        if (!LoadStrategicStateFile(path, lvl, turn, money, research, selTerr, pl, terrMission, terrLaunch,
            units, playerCmds2, availCmds2, windowStart2, genCount2, gm2, owned2, terrRes,
            &loadedLossStats2, &loadedMissionStats2, &def2, &ts2, &loadedDifficulty2))
        {
            g_hierarchyPersistLoad = prevHL2;
            g_unitStatePersistLoad = prevUL2;
            g_researchPersistLoad = prevRL2;
            if (notify)
                spellcross_dialog_ui::ShowThemedMessage(L"Failed to load the saved game.", L"Load game", wxOK | wxICON_ERROR, this);
            return;
        }
        g_hierarchyPersistLoad = prevHL2;
        g_unitStatePersistLoad = prevUL2;
        g_researchPersistLoad = prevRL2;

        if (m_main) m_main->SetGameDifficulty((SpellMap::GameDifficulty)std::clamp(loadedDifficulty2, 0, 2));
        auto* win = new StrategicLevelFrame(m_main, lvl, /*skipAutosave=*/true);
        win->m_lossStats = loadedLossStats2;
        win->m_stats = loadedMissionStats2;
        win->m_turn = turn;
        win->m_money = money;
        win->m_research = research;
        win->m_researchActiveId = resActiveId2;
        win->m_researchActiveIndex = resActiveIndex2;
        win->m_researchAllocPerTurn = resAllocPerTurn2;
        win->m_researchProgressById = std::move(resProgressById2);
        win->m_researchCompleted = std::move(resCompleted2);
        win->m_selectedTerritory = selTerr;
        win->m_player = pl;
        win->m_territoryCurrentMission = std::move(terrMission);
        win->m_territoryLaunchCount = std::move(terrLaunch);
        win->m_playerUnits = std::move(units);
        win->m_unitStates = std::move(loadedUnitStates2);
        win->m_playerCommanders = std::move(playerCmds2);
        win->m_availableCommanders = std::move(availCmds2);
        win->NormalizeCommanderIdentities();
        win->m_cmdGenWindowStartTurn = windowStart2;
        win->m_cmdGenCountInWindow = genCount2;
        win->m_gameModeEnabled = gm2;
        win->m_ownedTerritories = std::move(owned2);
        win->m_territoryResources = std::move(terrRes);
        const auto metaIt2 = win->m_territoryResources.find(kResourcesMetaTerritoryId);
        win->m_resourcesGlobalResearch = metaIt2 != win->m_territoryResources.end()
            ? std::max(0, metaIt2->second.researchCarry) : 0;
        win->SetGlobalResearchAllocation(win->m_resourcesGlobalResearch);
        win->RestoreHierarchyAssignments(loadedHierarchy2);
        win->TryLoadBackground();
        win->RefreshUI();
        win->SetOriginalStrategicUi(true);
        if (win->m_selectedTerritory >= 0)
            win->SelectTerritoryById(win->m_selectedTerritory);
        if (m_main)
            m_main->m_strategicLevel = win;
        win->Show();
        win->Raise();
        Close(true);
        return;
    }

    TryLoadBackground();
    CheckTimeouts();
    if (m_selectedTerritory >= 0)
        SelectTerritoryById(m_selectedTerritory);
    RefreshUI();
    m_originalStrategicDirty = true;
    if (notify)
        spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Loaded slot %02d.", slot), "Load game", wxOK | wxICON_INFORMATION, this);
}

bool StrategicLevelFrame::PromptStrategicSaveSlot(int maxSlots, bool notify)
{
    maxSlots = std::clamp(maxSlots, 1, 10);

    wxArrayString choices;
    choices.reserve(static_cast<size_t>(maxSlots));

    for (int i = 1; i <= maxSlots; ++i)
    {
        const auto p = GetStrategicSaveSlotPath(m_level, i);
        std::error_code ec;
        if (std::filesystem::exists(p, ec))
        {
            int money = 0, rank = 0, xp = 0;
            std::string ts;
            PeekStrategicSaveSummary(p, money, rank, xp, ts);
            wxString line = wxString::Format("Slot %02d  |  %s  |  $%d  |  XP %d  |  %s",
                i,
                ts.empty() ? wxString(L"(no time)") : wxString::FromUTF8(ts),
                money,
                xp,
                RankNameCz(rank));
            choices.Add(line);
        }
        else
        {
            choices.Add(wxString::Format("Slot %02d  |  (empty)", i));
        }
    }

    wxSingleChoiceDialog dlg(this, "Choose a slot to save:", "Save game", choices);
    dlg.SetSelection(0);
    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return false;

    SaveStrategicGameToSlot(dlg.GetSelection() + 1, notify);
    return true;
}

bool StrategicLevelFrame::PromptStrategicSaveFile(bool notify)
{
    // Match the normal file-picker workflow used by the rest of the remake.
    // The old strategic top-menu implementation had its own 10-slot selector,
    // which made Load/Save behave differently from the startup/main-menu path.
    const std::filesystem::path startDir = GetStrategicSaveDir(m_level);
    const std::string defaultName = LevelKeyFromSourcePath(m_level.source_path) + ".json";

    wxFileDialog dlg(
        this,
        "Save game",
        wxString::FromUTF8(startDir.string()),
        wxString::FromUTF8(defaultName),
        "Remake strategic save (*.json)|*.json|All files (*.*)|*.*",
        wxFD_SAVE | wxFD_OVERWRITE_PROMPT);

    if (dlg.ShowModal() != wxID_OK)
        return false;

    std::filesystem::path path(dlg.GetPath().ToStdWstring());
    if (path.extension().empty())
        path.replace_extension(".json");

    return SaveStrategicGameToPath(path, notify);
}

void StrategicLevelFrame::OnSaveGame(wxCommandEvent&)
{
    // Route through the same Save entry point as the tactical/main window.
    // The shared dispatcher detects that this strategic frame is active and
    // writes the campaign JSON rather than a stale hidden tactical snapshot.
    if (m_main)
        (void)m_main->ShowUnifiedSaveGameDialog(this);
    else
        (void)PromptStrategicSaveFile(false);
}

void StrategicLevelFrame::OnLoadGame(wxCommandEvent&)
{
    // Use the same unified picker as the startup/main-menu Load action.  This
    // also means a tactical .scsave, a remake strategic .json or an original
    // BIG_MAP.SAV can be selected from either screen with identical dispatch.
    if (m_main)
    {
        (void)m_main->ShowUnifiedLoadGameDialog(this);
        return;
    }

    // Defensive standalone fallback (StrategicLevelFrame normally always has
    // MainFrame in the game).
    wxFileDialog dlg(
        this,
        "Load game",
        wxString::FromUTF8(GetStrategicSaveDir(m_level).string()),
        "",
        "Remake strategic save (*.json)|*.json|Original BIG_MAP.SAV (*.sav)|*.sav|All files (*.*)|*.*",
        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK)
        return;

    const std::filesystem::path path(dlg.GetPath().ToStdWstring());
    if (to_lower(path.extension().string()) == ".sav")
    {
        std::string warning;
        if (!LoadOriginalBigMapSaveFromPath(path, &warning))
            spellcross_dialog_ui::ShowThemedMessage("The selected BIG_MAP.SAV could not be loaded.", "Load game", wxOK | wxICON_ERROR, this);
        else if (!warning.empty())
            spellcross_dialog_ui::ShowThemedMessage(wxString::FromUTF8(warning), "Original save imported", wxOK | wxICON_INFORMATION, this);
    }
    else if (!LoadStrategicStateFromPath(path))
    {
        spellcross_dialog_ui::ShowThemedMessage("The selected file is not a valid strategic save.", "Load game", wxOK | wxICON_ERROR, this);
    }
}


std::filesystem::path spellcross_level_detail::GetStrategicStatePath(const LevelData& level)
{
    return GetStrategicSaveDir(level) / "autosave.json";
}

// Find autosave.json from the most recent previous level (LEVEL_N-1, N-2, ... 1)
std::filesystem::path spellcross_level_detail::FindPreviousLevelSavePath(const LevelData& currentLevel)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    std::string stem = fs::path(currentLevel.source_path).stem().string();
    std::regex re(R"([Ll][Ee][Vv][Ee][Ll]_?(\d+))");
    std::smatch m;
    int currentNum = -1;
    if (std::regex_search(stem, m, re) && m.size() >= 2)
        currentNum = std::stoi(m[1].str());
    if (currentNum <= 1)
        return {};
    for (int prev = currentNum - 1; prev >= 1; --prev)
    {
        std::string prevKey = "level_" + std::string(prev < 10 ? "0" : "") + std::to_string(prev);
        fs::path savePath = fs::path(GetStableBaseDir()) / "save" / "strategic" / prevKey / "autosave.json";
        if (fs::exists(savePath, ec))
            return savePath;
    }
    return {};
}

// Extract a JSON array or object value for a given key, properly handling
// nested brackets and quoted strings.  Returns the full block including
// the outer delimiters ("[...]" or "{...}"), or "null", or empty string.
static std::string ExtractJsonBlock(const std::string& data, const char* key)
{
    const std::string needle = std::string("\"" ) + key + "\"";
    size_t pos = data.find(needle);
    if (pos == std::string::npos)
        return {};
    pos = data.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return {};
    ++pos;
    while (pos < data.size() && std::isspace(static_cast<unsigned char>(data[pos])))
        ++pos;
    if (pos >= data.size())
        return {};
    if (pos + 4 <= data.size() && data.compare(pos, 4, "null") == 0)
        return "null";
    const char open = data[pos];
    char close;
    if (open == '[') close = ']';
    else if (open == '{') close = '}';
    else return {};
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    for (size_t i = pos; i < data.size(); ++i)
    {
        const char c = data[i];
        if (inStr)
        {
            if (esc) { esc = false; continue; }
            if (c == '\\') { esc = true; continue; }
            if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == open) ++depth;
        else if (c == close)
        {
            --depth;
            if (depth == 0)
                return data.substr(pos, i - pos + 1);
        }
    }
    return {};
}

static bool LoadStrategicStateFile(
    const std::filesystem::path& path,
    const LevelData& level,
    int& turn,
    int& money,
    int& research,
    int& selected_territory,
    StrategicLevelFrame::PlayerProgress& player,
    std::unordered_map<int, std::string>& territoryMission,
    std::unordered_map<int, int>& territoryLaunchCount,
    std::vector<LevelData::PlayerUnitAdd>& units,
    std::vector<StrategicLevelFrame::CommanderRec>& playerCommanders,
    std::vector<StrategicLevelFrame::CommanderRec>& availableCommanders,
    int& cmdGenWindowStartTurn,
    int& cmdGenCountInWindow,
    bool& gameModeEnabled,
    std::vector<int>& ownedTerritories,
    std::unordered_map<int, StrategicLevelFrame::TerritoryResourceState>& territoryResources,
    StrategicLevelFrame::LossStats* lossStats,
    StrategicLevelFrame::MissionStats* missionStats,
    std::string* out_level_def = nullptr,
    std::string* out_timestamp = nullptr,
    int* out_difficulty = nullptr)

{
    units.clear();
    playerCommanders.clear();
    availableCommanders.clear();
    gameModeEnabled = false;
    ownedTerritories.clear();
    territoryResources.clear();
    cmdGenWindowStartTurn = 1;
    cmdGenCountInWindow = 0;

    // defaults
    turn = 1;
    money = 0;
    research = 0;
    selected_territory = -1;
    player = StrategicLevelFrame::PlayerProgress{};
    if (lossStats) *lossStats = StrategicLevelFrame::LossStats{};
    if (missionStats) *missionStats = StrategicLevelFrame::MissionStats{};
    gameModeEnabled = false;
    ownedTerritories.clear();

    territoryMission.clear();
    territoryLaunchCount.clear();
    for (const auto& t : level.territories)
    {
        territoryMission[t.id] = t.mission;
        territoryLaunchCount[t.id] = 0;
    }

    // Default finite strategic-point state from LEVEL_XX.DEF.
    for (const auto& t : level.territories)
    {
        StrategicLevelFrame::TerritoryResourceState st;
        st.total = std::max(0, t.strategic_points_total);
        st.remaining = st.total;
        st.incomePerTurn = std::max(0, t.strategic_points_per_turn);
        territoryResources[t.id] = st;
    }
    territoryResources[0] = StrategicLevelFrame::TerritoryResourceState{};

    if (out_level_def) out_level_def->clear();
    if (out_timestamp) out_timestamp->clear();
    if (out_difficulty) *out_difficulty = (int)SpellMap::GameDifficulty::NORMAL;

    std::ifstream f(path);
    if (!f)
        return false;

    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.empty())
        return false;

    // Normalize newlines to spaces so regex (.*?) can match across lines
    // (ECMAScript '.' does not match \n). JSON string values use escaped \\n,
    // so replacing literal newlines with spaces is safe.
    for (auto& ch : data)
    {
        if (ch == '\n' || ch == '\r')
            ch = ' ';
    }

    std::smatch m;

    // version/level_def/timestamp are optional but recommended
    std::regex leveldef_re("\"level_def\"\\s*:\\s*\"([^\"]*)\"");
    if (out_level_def && std::regex_search(data, m, leveldef_re) && m.size() > 1)
        *out_level_def = m[1].str();

    std::regex ts_re("\"timestamp\"\\s*:\\s*\"([^\"]*)\"");
    if (out_timestamp && std::regex_search(data, m, ts_re) && m.size() > 1)
        *out_timestamp = m[1].str();

    if (std::regex_search(data, m, std::regex("\"turn\"\\s*:\\s*(-?\\d+)")) && m.size() > 1)
        turn = std::stoi(m[1].str());

    if (std::regex_search(data, m, std::regex("\"money\"\\s*:\\s*(-?\\d+)")) && m.size() > 1)
        money = std::stoi(m[1].str());

    if (std::regex_search(data, m, std::regex("\"research\"\\s*:\\s*(-?\\d+)")) && m.size() > 1)
        research = std::stoi(m[1].str());

    if (std::regex_search(data, m, std::regex("\"selected_territory\"\\s*:\\s*(-?\\d+)")) && m.size() > 1)
        selected_territory = std::stoi(m[1].str());

    if (out_difficulty && std::regex_search(data, m, std::regex("\"difficulty\"\\s*:\\s*(-?\\d+)")) && m.size() > 1)
        *out_difficulty = std::clamp(std::stoi(m[1].str()), 0, 2);

    // game mode (optional)
    std::regex gm_re("\"game_mode\"\\s*:\\s*(true|false)");
    if (std::regex_search(data, m, gm_re) && m.size() > 1)
        gameModeEnabled = (m[1].str() == "true");

    // Embedded strategic statistics (v20+). Older saves remain valid and
    // simply leave these structures at zero unless they are explicitly
    // migrated from the legacy installation-global sidecar.
    const std::string statsVal = ExtractJsonBlock(data, "statistics");
    if (!statsVal.empty() && statsVal != "null" && statsVal.front() == '{')
    {
        auto readLoss = [&](const char* key, StrategicLevelFrame::LossBlock& b)
        {
            const std::string block = ExtractJsonBlock(statsVal, key);
            if (block.empty() || block == "null") return;
            (void)ParseJsonIntField(block, "light", b.light);
            (void)ParseJsonIntField(block, "heavy", b.heavy);
            (void)ParseJsonIntField(block, "air", b.air);
            (void)ParseJsonIntField(block, "commanders", b.commanders);
        };
        if (lossStats)
        {
            readLoss("all_alliance", lossStats->alliance_all);
            readLoss("all_enemy", lossStats->enemy_all);
            readLoss("level_alliance", lossStats->alliance_level);
            readLoss("level_enemy", lossStats->enemy_level);
        }
        if (missionStats)
        {
            (void)ParseJsonIntField(statsVal, "missions_completed", missionStats->missions_completed);
            (void)ParseJsonIntField(statsVal, "missions_failed", missionStats->missions_failed);
            (void)ParseJsonIntField(statsVal, "territories_conquered", missionStats->territories_conquered);
            (void)ParseJsonIntField(statsVal, "territories_lost", missionStats->territories_lost);
            (void)ParseJsonIntField(statsVal, "turns_total", missionStats->turns_total);
        }
    }

    // owned territories (optional)
    std::smatch mm2;
    std::regex owned_arr_re("\"owned_territories\"\\s*:\\s*\\[(.*?)\\]");
    if (std::regex_search(data, mm2, owned_arr_re) && mm2.size() > 1)
    {
        const std::string arr = mm2[1].str();
        std::regex int_re("(\\d+)");
        for (auto it = std::sregex_iterator(arr.begin(), arr.end(), int_re); it != std::sregex_iterator(); ++it)
        {
            int id = std::stoi((*it)[1].str());
            ownedTerritories.push_back(id);
        }
    }

    // research_state (optional)
    if (g_researchPersistLoad && g_researchPersistLoad->progressById && g_researchPersistLoad->completed)
    {
        // defaults
        if (g_researchPersistLoad->activeId) *g_researchPersistLoad->activeId = -1;
        if (g_researchPersistLoad->activeIndex) *g_researchPersistLoad->activeIndex = -1;
        if (g_researchPersistLoad->allocPerTurn) *g_researchPersistLoad->allocPerTurn = 0;
        g_researchPersistLoad->progressById->clear();
        g_researchPersistLoad->completed->clear();

        // Extract "research_state": {...} with proper bracket matching (handles nested {})
        const std::string rsVal = ExtractJsonBlock(data, "research_state");
        {
            if (!rsVal.empty() && rsVal != "null" && rsVal[0] == '{')
            {
                (void)ParseJsonIntField(rsVal, "active_id", *g_researchPersistLoad->activeId);
                (void)ParseJsonIntField(rsVal, "active_index", *g_researchPersistLoad->activeIndex);
                (void)ParseJsonIntField(rsVal, "alloc_per_turn", *g_researchPersistLoad->allocPerTurn);

                // progress object
                std::smatch mmProg;
                std::regex prog_re(R"("progress"\s*:\s*\{(.*?)\})", std::regex_constants::ECMAScript | std::regex_constants::icase);
                if (std::regex_search(rsVal, mmProg, prog_re) && mmProg.size() > 1)
                {
                    const std::string pobj = mmProg[1].str();
                    // match pairs like "12": 3
                    std::regex pair_re("\"(\\d+)\"\\s*:\\s*(-?\\d+)");
                    for (auto it = std::sregex_iterator(pobj.begin(), pobj.end(), pair_re); it != std::sregex_iterator(); ++it)
                    {
                        const int id = std::atoi((*it)[1].str().c_str());
                        const int val = std::atoi((*it)[2].str().c_str());
                        (*g_researchPersistLoad->progressById)[id] = val;
                    }
                }

                // completed array
                std::smatch mmComp;
                std::regex comp_re(R"("completed"\s*:\s*\[(.*?)\])", std::regex_constants::ECMAScript | std::regex_constants::icase);
                if (std::regex_search(rsVal, mmComp, comp_re) && mmComp.size() > 1)
                {
                    const std::string carr = mmComp[1].str();
                    std::regex num_re("(-?\\d+)");
                    for (auto it = std::sregex_iterator(carr.begin(), carr.end(), num_re); it != std::sregex_iterator(); ++it)
                    {
                        const int id = std::atoi((*it)[1].str().c_str());
                        g_researchPersistLoad->completed->insert(id);
                    }
                }
            }
        }
    }

    // resources (optional)
    {
        std::smatch mmRes;
        std::regex res_arr_re(R"("resources"\s*:\s*\[(.*?)\])", std::regex_constants::ECMAScript | std::regex_constants::icase);
        if (std::regex_search(data, mmRes, res_arr_re) && mmRes.size() > 1)
        {
            const std::string arr = mmRes[1].str();
            // match objects like {"id": 1, "total": 20, ...}
            std::regex obj_re("\\{[^\\}]*\\}");
            for (auto it = std::sregex_iterator(arr.begin(), arr.end(), obj_re); it != std::sregex_iterator(); ++it)
            {
                const std::string obj = (*it)[0].str();
                std::smatch mo;
                int id = -1;
                StrategicLevelFrame::TerritoryResourceState st;
                if (std::regex_search(obj, mo, std::regex("\\\"id\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1)
                    id = std::stoi(mo[1].str());
                if (id < 0) continue;
                if (std::regex_search(obj, mo, std::regex("\\\"total\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1)
                    st.total = std::max(0, std::stoi(mo[1].str()));
                if (std::regex_search(obj, mo, std::regex("\\\"remaining\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1)
                    st.remaining = std::max(0, std::stoi(mo[1].str()));
                const bool hasIncomePerTurn =
                    std::regex_search(obj, mo, std::regex("\\\"income_per_turn\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1;
                if (hasIncomePerTurn)
                    st.incomePerTurn = std::max(0, std::stoi(mo[1].str()));
                if (std::regex_search(obj, mo, std::regex("\\\"research_percent\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1)
                    st.researchPercent = std::clamp(std::stoi(mo[1].str()), 0, 100);
                if (std::regex_search(obj, mo, std::regex("\\\"alloc_accum\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1)
                    st.allocAccum = std::clamp(std::stoi(mo[1].str()), 0, 99);
                if (std::regex_search(obj, mo, std::regex("\\\"research_carry\\\"\\s*:\\s*(-?\\d+)")) && mo.size() > 1)
                    st.researchCarry = id == 0 ? std::max(0, std::stoi(mo[1].str()))
                                               : std::clamp(std::stoi(mo[1].str()), 0, 3);
                if (id > 0)
                {
                    for (const auto& t : level.territories)
                    {
                        if (t.id != id) continue;
                        // Stage 6 originally saved a synthetic 20/20 pool and did not
                        // persist income_per_turn at all. Such saves cannot describe
                        // the real Spellcross economy, so rebuild those legacy pools
                        // from DefineStrategicPoints() instead of preserving bad data.
                        if (!hasIncomePerTurn)
                        {
                            st.total = std::max(0, t.strategic_points_total);
                            st.remaining = st.total;
                            st.incomePerTurn = std::max(0, t.strategic_points_per_turn);
                        }
                        else
                        {
                            if (st.total <= 0 && t.strategic_points_total > 0)
                                st.total = t.strategic_points_total;
                            if (st.incomePerTurn <= 0)
                                st.incomePerTurn = std::max(0, t.strategic_points_per_turn);
                            if (st.remaining > st.total && st.total > 0)
                                st.remaining = st.total;
                        }
                        break;
                    }
                }
                territoryResources[id] = st;
            }
        }
    }

    // mission-flow runtime state (optional/backward compatible)
    if (g_missionFlowPersistLoad)
    {
        if (g_missionFlowPersistLoad->timeoutTurn) g_missionFlowPersistLoad->timeoutTurn->clear();
        if (g_missionFlowPersistLoad->triggeredEvents) g_missionFlowPersistLoad->triggeredEvents->clear();
        if (g_missionFlowPersistLoad->activatedEvents) g_missionFlowPersistLoad->activatedEvents->clear();
        if (g_missionFlowPersistLoad->counterAttacks) g_missionFlowPersistLoad->counterAttacks->clear();
        if (g_missionFlowPersistLoad->nextAttackId) *g_missionFlowPersistLoad->nextAttackId = 1;
        // Legacy saves have no cooldown; anchor it to their current turn
        // rather than allowing an immediate random attack after migration.
        if (g_missionFlowPersistLoad->lastEnemyAttackTurn)
            *g_missionFlowPersistLoad->lastEnemyAttackTurn = turn;

        const std::string mf = ExtractJsonBlock(data, "mission_flow");
        if (!mf.empty() && mf != "null")
        {
            if (g_missionFlowPersistLoad->lastEnemyAttackTurn)
            {
                int lastTurn = turn;
                if (ParseJsonIntField(mf, "last_enemy_attack_turn", lastTurn))
                    *g_missionFlowPersistLoad->lastEnemyAttackTurn = std::clamp(lastTurn, 0, std::max(0, turn));
            }
            if (g_missionFlowPersistLoad->timeoutTurn)
            {
                const std::string obj = ExtractJsonBlock(mf, "timeouts");
                std::regex pair_re("\"(\\d+)\"\\s*:\\s*(-?\\d+)");
                for (auto it = std::sregex_iterator(obj.begin(), obj.end(), pair_re); it != std::sregex_iterator(); ++it)
                    (*g_missionFlowPersistLoad->timeoutTurn)[std::stoi((*it)[1].str())] = std::stoi((*it)[2].str());
            }
            if (g_missionFlowPersistLoad->triggeredEvents)
            {
                const std::string arr = ExtractJsonBlock(mf, "triggered_events");
                std::regex num_re("(-?\\d+)");
                for (auto it = std::sregex_iterator(arr.begin(), arr.end(), num_re); it != std::sregex_iterator(); ++it)
                    g_missionFlowPersistLoad->triggeredEvents->insert(std::stoi((*it)[1].str()));
            }
            if (g_missionFlowPersistLoad->activatedEvents)
            {
                const std::string obj = ExtractJsonBlock(mf, "activated_events");
                std::regex pair_re("\"(\\d+)\"\\s*:\\s*(-?\\d+)");
                for (auto it = std::sregex_iterator(obj.begin(), obj.end(), pair_re); it != std::sregex_iterator(); ++it)
                    (*g_missionFlowPersistLoad->activatedEvents)[std::stoi((*it)[1].str())] = std::stoi((*it)[2].str());
            }
            if (g_missionFlowPersistLoad->counterAttacks)
            {
                // Replace the campaign's attack records rather than appending
                // them to whatever state the frame had before loading.  A
                // repeated load must be idempotent, including legacy saves.
                g_missionFlowPersistLoad->counterAttacks->clear();
                const std::string arr = ExtractJsonBlock(mf, "counter_attacks");
                std::regex obj_re("\\{[^\\}]*\\}");
                for (auto it = std::sregex_iterator(arr.begin(), arr.end(), obj_re); it != std::sregex_iterator(); ++it)
                {
                    const std::string obj = (*it)[0].str();
                    StrategicLevelFrame::CounterAttackState ca;
                    (void)ParseJsonIntField(obj, "attack_id", ca.attack_id);
                    (void)ParseJsonIntField(obj, "territory_id", ca.territory_id);
                    (void)ParseJsonIntField(obj, "conquest_turn", ca.conquest_turn);
                    (void)ParseJsonIntField(obj, "trigger_turn", ca.trigger_turn);
                    (void)ParseJsonStringField(obj, "counter_mission", ca.counter_mission);
                    ca.triggered = obj.find("\"triggered\":true") != std::string::npos || obj.find("\"triggered\": true") != std::string::npos;
                    ca.completed = obj.find("\"completed\":true") != std::string::npos || obj.find("\"completed\": true") != std::string::npos;
                    ca.territory_lost = obj.find("\"territory_lost\":true") != std::string::npos || obj.find("\"territory_lost\": true") != std::string::npos;
                    const std::string enemyUnits = ExtractJsonBlock(obj, "enemy_units");
                    std::regex enemy_num_re("(-?\\d+)");
                    for (auto uit = std::sregex_iterator(enemyUnits.begin(), enemyUnits.end(), enemy_num_re); uit != std::sregex_iterator(); ++uit)
                        ca.enemy_units.push_back(std::stoi((*uit)[1].str()));
                    if (ca.territory_id > 0) g_missionFlowPersistLoad->counterAttacks->push_back(std::move(ca));
                }
                // Pre-ID saves lack attack_id. Repair absent/duplicate IDs
                // deterministically in file order without changing the attack
                // history or assigning a different force to a territory.
                auto& attacks = *g_missionFlowPersistLoad->counterAttacks;
                std::set<int> usedIds;
                int nextId = 1;
                for (auto& attack : attacks)
                {
                    if (attack.attack_id > 0 && usedIds.insert(attack.attack_id).second)
                        nextId = std::max(nextId, attack.attack_id + (attack.attack_id < std::numeric_limits<int>::max() ? 1 : 0));
                    else
                        attack.attack_id = 0;
                }
                for (auto& attack : attacks)
                {
                    if (attack.attack_id != 0) continue;
                    while (usedIds.count(nextId) && nextId < std::numeric_limits<int>::max())
                        ++nextId;
                    if (usedIds.count(nextId)) break;
                    attack.attack_id = nextId;
                    usedIds.insert(nextId);
                }
                if (g_missionFlowPersistLoad->nextAttackId)
                {
                    int storedNextId = 1;
                    (void)ParseJsonIntField(mf, "next_counter_attack_id", storedNextId);
                    // Persisted allocator survives pruning completed records.
                    *g_missionFlowPersistLoad->nextAttackId =
                        std::max(storedNextId, nextId);
                    for (const auto& attack : attacks)
                        if (attack.attack_id < std::numeric_limits<int>::max())
                            *g_missionFlowPersistLoad->nextAttackId =
                                std::max(*g_missionFlowPersistLoad->nextAttackId, attack.attack_id + 1);
                }
            }
        }
    }

    // player object optional (backward compatible)
    std::regex player_obj_re("\"player\"\\s*:\\s*\\{([^}]*)\\}");
    if (std::regex_search(data, m, player_obj_re) && m.size() > 1)
    {
        const std::string pobj = m[1].str();
        (void)ParseJsonStringField(pobj, "name", player.name);
        (void)ParseJsonIntField(pobj, "rank", player.rank);
        (void)ParseJsonIntField(pobj, "experience", player.experience);
        (void)ParseJsonIntField(pobj, "actions", player.actions);
    }

    // territory list optional (backward compatible)
    // {"id":7,"mission":"M02_01","launches":2}
    std::regex terr_re("\\{\\s*\"id\"\\s*:\\s*(\\d+)\\s*,\\s*\"mission\"\\s*:\\s*\"([^\"]*)\"\\s*,\\s*\"launches\"\\s*:\\s*(\\d+)\\s*\\}");
    for (auto it = std::sregex_iterator(data.begin(), data.end(), terr_re); it != std::sregex_iterator(); ++it)
    {
        const auto& mm = *it;
        if (mm.size() < 4)
            continue;
        const int id = std::stoi(mm[1].str());
        const std::string mission = mm[2].str();
        const int launches = std::stoi(mm[3].str());
        territoryMission[id] = mission;
        territoryLaunchCount[id] = launches;
    }

    // units list – parse each unit object individually to also extract state fields
    {
        // Extract "units": [...] with proper bracket matching (handles nested [] in upgrades)
        std::string unitsBlock = ExtractJsonBlock(data, "units");
        std::string unitsArr;
        if (unitsBlock.size() >= 2 && unitsBlock.front() == '[' && unitsBlock.back() == ']')
            unitsArr = unitsBlock.substr(1, unitsBlock.size() - 2);

        if (!unitsArr.empty())
        {
            std::regex obj_re("\\{[^\\}]*\\}");
            for (auto it = std::sregex_iterator(unitsArr.begin(), unitsArr.end(), obj_re); it != std::sregex_iterator(); ++it)
            {
                const std::string obj = (*it)[0].str();
                int uid = -1, cnt = 0, hp = 100;
                if (!ParseJsonIntField(obj, "unit_id", uid) || uid < 0)
                    continue;
                (void)ParseJsonIntField(obj, "count", cnt);
                (void)ParseJsonIntField(obj, "health", hp);

                LevelData::PlayerUnitAdd entry;
                entry.unit_id = uid;
                entry.count = cnt;
                entry.health = hp;
                entry.extra = "-";
                units.push_back(entry);

                // Parse unit instance state (optional fields)
                if (g_unitStatePersistLoad && g_unitStatePersistLoad->states)
                {
                    StrategicLevelFrame::UnitInstanceState st;
                    {
                        int stateUid = 0;
                        if (ParseJsonIntField(obj, "uid", stateUid) && stateUid > 0)
                            st.uid = static_cast<uint32_t>(stateUid);
                    }
                    (void)ParseJsonIntField(obj, "cooldown", st.cooldown_turns);
                    (void)ParseJsonIntField(obj, "cooldown_reason", st.cooldown_reason);
                    st.cooldown_reason = std::clamp(st.cooldown_reason, 0, 4);
                    (void)ParseJsonIntField(obj, "experience", st.experience);
                    (void)ParseJsonIntField(obj, "level", st.level);
                    (void)ParseJsonIntField(obj, "pending_kind", st.pending_kind);
                    (void)ParseJsonIntField(obj, "pending_value", st.pending_value);
                    (void)ParseJsonIntField(obj, "pending_cost", st.pending_cost);
                    {
                        std::smatch mp;
                        std::regex pending_cancel_re(R"("pending_cancelable"\s*:\s*(true|false))",
                            std::regex_constants::ECMAScript | std::regex_constants::icase);
                        if (std::regex_search(obj, mp, pending_cancel_re) && mp.size() > 1)
                            st.pending_cancelable = (to_lower(mp[1].str()) == "true");
                    }
                    const char* slotNames[3] = { "engine", "weapon", "armor" };
                    for (int slot = 0; slot < 3; ++slot)
                    {
                        const std::string keyId = std::string("pending_") + slotNames[slot] + "_id";
                        const std::string keyTurns = std::string("pending_") + slotNames[slot] + "_turns";
                        const std::string keyCost = std::string("pending_") + slotNames[slot] + "_cost";
                        (void)ParseJsonIntField(obj, keyId.c_str(), st.pending_upgrade_id[slot]);
                        (void)ParseJsonIntField(obj, keyTurns.c_str(), st.pending_upgrade_turns[slot]);
                        (void)ParseJsonIntField(obj, keyCost.c_str(), st.pending_upgrade_cost[slot]);
                        std::smatch mu;
                        std::regex cre(std::string("\"") + "pending_" + slotNames[slot] + "_cancelable\"\\s*:\\s*(true|false)",
                            std::regex_constants::ECMAScript | std::regex_constants::icase);
                        if (std::regex_search(obj, mu, cre) && mu.size() > 1)
                            st.pending_upgrade_cancelable[slot] = (to_lower(mu[1].str()) == "true");
                    }
                    // Saves from older builds store three independent upgrade
                    // countdowns. Keep all paid upgrades, but use their longest
                    // remaining time as one shared completion deadline.
                    if (st.pending_kind == 0)
                        for (int slot = 0; slot < 3; ++slot)
                            if (st.pending_upgrade_id[slot] >= 0)
                                st.cooldown_turns = spellcross_strategy::ExtendUnitCooldown(
                                    st.cooldown_turns, st.pending_upgrade_turns[slot]);
                    (void)ParseJsonStringField(obj, "custom_name", st.custom_name);
                    {
                        std::smatch mt;
                        std::regex temp_re(R"("temporary"\s*:\s*(true|false))",
                            std::regex_constants::ECMAScript | std::regex_constants::icase);
                        if (std::regex_search(obj, mt, temp_re) && mt.size() > 1)
                            st.temporary = (to_lower(mt[1].str()) == "true");
                    }

                    // Parse upgrades array: "upgrades": [1, 3, 5]
                    std::smatch mmUpg;
                    std::regex upg_re(R"("upgrades"\s*:\s*\[(.*?)\])");
                    if (std::regex_search(obj, mmUpg, upg_re) && mmUpg.size() > 1)
                    {
                        const std::string uArr = mmUpg[1].str();
                        std::regex num_re("(-?\\d+)");
                        for (auto uit = std::sregex_iterator(uArr.begin(), uArr.end(), num_re); uit != std::sregex_iterator(); ++uit)
                            st.upgrades.push_back(std::stoi((*uit)[1].str()));
                    }

                    g_unitStatePersistLoad->states->push_back(std::move(st));
                }
            }
        }
    }


    // commander generation (optional)
    std::regex gen_re("\"commander_generation\"\\s*:\\s*\\{([^}]*)\\}");
    if (std::regex_search(data, m, gen_re) && m.size() > 1)
    {
        const std::string g = m[1].str();
        (void)ParseJsonIntField(g, "window_start_turn", cmdGenWindowStartTurn);
        (void)ParseJsonIntField(g, "generated_in_window", cmdGenCountInWindow);
    }

    auto parse_commander_array = [&](const char* key, std::vector<StrategicLevelFrame::CommanderRec>& out)
        {
            out.clear();
            std::smatch mm;
            std::regex arr_re(std::string("\"") + key + "\"\\s*:\\s*\\[(.*?)\\]", std::regex_constants::ECMAScript);
            if (!std::regex_search(data, mm, arr_re) || mm.size() < 2)
                return;

            const std::string arr = mm[1].str();
            std::regex item_re("\\{([^}]*)\\}");
            for (auto it = std::sregex_iterator(arr.begin(), arr.end(), item_re); it != std::sregex_iterator(); ++it)
            {
                const std::string obj = (*it)[1].str();
                StrategicLevelFrame::CommanderRec c;
                (void)ParseJsonStringField(obj, "name", c.name);
                (void)ParseJsonIntField(obj, "rank", c.rank);
                (void)ParseJsonIntField(obj, "battles_fought", c.battles_fought);
                c.battles_fought = std::max(0, c.battles_fought);
                {
                    int uid = 0;
                    if (ParseJsonIntField(obj, "uid", uid) && uid > 0)
                        c.uid = static_cast<uint32_t>(uid);
                }
                if (!c.name.empty())
                    out.push_back(c);
            }
        };

    parse_commander_array("player_commanders", playerCommanders);
    parse_commander_array("available_commanders", availableCommanders);

    // Strategic hierarchy (optional/backward compatible).
    if (g_hierarchyPersistLoad && g_hierarchyPersistLoad->records)
    {
        auto& records = *g_hierarchyPersistLoad->records;
        records.clear();
        const std::string hv = ExtractJsonBlock(data, "hierarchy");
        if (!hv.empty() && hv != "null" && hv.front() == '[')
        {
            std::regex item_re("\\{([^}]*)\\}");
            for (auto it = std::sregex_iterator(hv.begin(), hv.end(), item_re);
                it != std::sregex_iterator(); ++it)
            {
                const std::string obj = (*it)[1].str();
                StrategicLevelFrame::HierarchyPersistRec rec;
                (void)ParseJsonStringField(obj, "slot", rec.slot_id);
                int v = 0;
                if (ParseJsonIntField(obj, "commander_uid", v) && v > 0)
                    rec.commander_uid = static_cast<uint32_t>(v);
                v = 0;
                if (ParseJsonIntField(obj, "unit_uid", v) && v > 0)
                    rec.unit_uid = static_cast<uint32_t>(v);
                v = 0;
                if (ParseJsonIntField(obj, "assigned_unit_uid", v) && v > 0)
                    rec.assigned_unit_uid = static_cast<uint32_t>(v);
                if (!rec.slot_id.empty())
                    records.push_back(std::move(rec));
            }
        }
    }

    return true;
}

static bool SaveStrategicStateFile(
    const std::filesystem::path& path,
    const LevelData& level,
    int turn,
    int money,
    int research,
    int selected_territory,
    const StrategicLevelFrame::PlayerProgress& player,
    const std::unordered_map<int, std::string>& territoryMission,
    const std::unordered_map<int, int>& territoryLaunchCount,
    const std::vector<LevelData::PlayerUnitAdd>& units,
    const std::vector<StrategicLevelFrame::CommanderRec>& playerCommanders,
    const std::vector<StrategicLevelFrame::CommanderRec>& availableCommanders,
    int cmdGenWindowStartTurn,
    int cmdGenCountInWindow,
    bool gameModeEnabled,
    const std::vector<int>& ownedTerritories,
    const std::unordered_map<int, StrategicLevelFrame::TerritoryResourceState>& territoryResources,
    const StrategicLevelFrame::LossStats* lossStats,
    const StrategicLevelFrame::MissionStats* missionStats,
    int difficulty,
    const std::string& timestamp)
{
    std::ofstream f(path);
    if (!f)
        return false;

    f << "{\n";
    f << "  \"version\": 2,\n";
    f << "  \"timestamp\": \"" << EscapeJson(timestamp) << "\",\n";
    f << "  \"level_def\": \"" << EscapeJson(level.source_path) << "\",\n";
    f << "  \"turn\": " << turn << ",\n";
    f << "  \"money\": " << money << ",\n";
    f << "  \"research\": " << research << ",\n";
    f << "  \"selected_territory\": " << selected_territory << ",\n";
    f << "  \"difficulty\": " << std::clamp(difficulty, 0, 2) << ",\n";
    f << "  \"game_mode\": " << (gameModeEnabled ? "true" : "false") << ",\n";

    // Statistics are part of the campaign state. Keep them inside the same
    // JSON blob so normal strategic saves and embedded tactical-save context
    // cannot lose or accidentally pick up counters from another playthrough.
    f << "  \"statistics\": {\n";
    auto writeEmbeddedLoss = [&](const char* key, const StrategicLevelFrame::LossBlock& b, bool comma)
    {
        f << "    \"" << key << "\": {\"light\": " << b.light
          << ", \"heavy\": " << b.heavy
          << ", \"air\": " << b.air
          << ", \"commanders\": " << b.commanders << "}" << (comma ? "," : "") << "\n";
    };
    if (lossStats)
    {
        writeEmbeddedLoss("all_alliance", lossStats->alliance_all, true);
        writeEmbeddedLoss("all_enemy", lossStats->enemy_all, true);
        writeEmbeddedLoss("level_alliance", lossStats->alliance_level, true);
        writeEmbeddedLoss("level_enemy", lossStats->enemy_level, true);
    }
    else
    {
        const StrategicLevelFrame::LossBlock z{};
        writeEmbeddedLoss("all_alliance", z, true);
        writeEmbeddedLoss("all_enemy", z, true);
        writeEmbeddedLoss("level_alliance", z, true);
        writeEmbeddedLoss("level_enemy", z, true);
    }
    const StrategicLevelFrame::MissionStats zeroMission{};
    const auto& ms = missionStats ? *missionStats : zeroMission;
    f << "    \"missions_completed\": " << ms.missions_completed << ",\n";
    f << "    \"missions_failed\": " << ms.missions_failed << ",\n";
    f << "    \"territories_conquered\": " << ms.territories_conquered << ",\n";
    f << "    \"territories_lost\": " << ms.territories_lost << ",\n";
    f << "    \"turns_total\": " << ms.turns_total << "\n";
    f << "  },\n";

    f << "  \"owned_territories\": [";
    for (size_t i = 0; i < ownedTerritories.size(); ++i)
    {
        f << ownedTerritories[i];
        if (i + 1 < ownedTerritories.size())
            f << ", ";
    }
    f << "],\n";


    // Research (optional; driven by g_researchPersistSave)
    if (g_researchPersistSave && g_researchPersistSave->progressById && g_researchPersistSave->completed)
    {
        f << "  \"research_state\": {\n";
        f << "    \"active_id\": " << g_researchPersistSave->activeId << ",\n";
        f << "    \"active_index\": " << g_researchPersistSave->activeIndex << ",\n";
        f << "    \"alloc_per_turn\": " << g_researchPersistSave->allocPerTurn << ",\n";

        // progress object: { "0": 12, "1": 3, ... }
        f << "    \"progress\": {";
        bool first = true;
        for (const auto& kv : *g_researchPersistSave->progressById)
        {
            if (!first) f << ", ";
            first = false;
            f << "\"" << kv.first << "\": " << kv.second;
        }
        f << "},\n";

        // completed array
        f << "    \"completed\": [";
        bool firstC = true;
        for (const auto& id : *g_researchPersistSave->completed)
        {
            if (!firstC) f << ", ";
            firstC = false;
            f << id;
        }
        f << "]\n";
        f << "  },\n";
    }
    else
    {
        f << "  \"research_state\": null,\n";
    }

    // Resources state.  id=0 stores the global research allocation; positive
    // IDs store the finite strategic-point pools for each territory.
    f << "  \"resources\": [\n";
    {
        const auto mit = territoryResources.find(0);
        const auto meta = mit != territoryResources.end()
            ? mit->second : StrategicLevelFrame::TerritoryResourceState{};
        f << "    {\"id\": 0, \"total\": 0, \"remaining\": 0, \"income_per_turn\": 0"
          << ", \"research_percent\": 0, \"alloc_accum\": 0"
          << ", \"research_carry\": " << meta.researchCarry << "}";
        if (!level.territories.empty()) f << ",";
        f << "\n";
    }
    for (size_t i = 0; i < level.territories.size(); ++i)
    {
        const int tid = level.territories[i].id;
        auto it = territoryResources.find(tid);
        auto st = (it != territoryResources.end()) ? it->second : StrategicLevelFrame::TerritoryResourceState{};
        if (st.total <= 0 && level.territories[i].strategic_points_total > 0)
        {
            st.total = level.territories[i].strategic_points_total;
            if (st.remaining <= 0) st.remaining = st.total;
        }
        if (st.incomePerTurn <= 0)
            st.incomePerTurn = std::max(0, level.territories[i].strategic_points_per_turn);
        f << "    {\"id\": " << tid
            << ", \"total\": " << st.total
            << ", \"remaining\": " << st.remaining
            << ", \"income_per_turn\": " << st.incomePerTurn
            << ", \"research_percent\": " << st.researchPercent
            << ", \"alloc_accum\": " << st.allocAccum
            << ", \"research_carry\": " << st.researchCarry
            << "}";
        if (i + 1 < level.territories.size()) f << ",";
        f << "\n";
    }
    f << "  ],\n";

    // Mission-flow runtime state. Deadlines are absolute strategic turns so
    // saving/loading cannot reset a timed mission.
    if (g_missionFlowPersistSave && g_missionFlowPersistSave->timeoutTurn &&
        g_missionFlowPersistSave->triggeredEvents && g_missionFlowPersistSave->activatedEvents &&
        g_missionFlowPersistSave->counterAttacks)
    {
        f << "  \"mission_flow\": {\n";
        f << "    \"next_counter_attack_id\": "
          << (g_missionFlowPersistSave->nextAttackId ? *g_missionFlowPersistSave->nextAttackId : 1)
          << ",\n";
        f << "    \"last_enemy_attack_turn\": "
          << (g_missionFlowPersistSave->lastEnemyAttackTurn ? *g_missionFlowPersistSave->lastEnemyAttackTurn : turn)
          << ",\n";
        f << "    \"timeouts\": {";
        bool firstT = true;
        for (const auto& kv : *g_missionFlowPersistSave->timeoutTurn)
        {
            if (!firstT) f << ", "; firstT = false;
            f << "\"" << kv.first << "\": " << kv.second;
        }
        f << "},\n";
        f << "    \"triggered_events\": [";
        bool firstE = true;
        for (int id : *g_missionFlowPersistSave->triggeredEvents)
        {
            if (!firstE) f << ", "; firstE = false; f << id;
        }
        f << "],\n";
        f << "    \"activated_events\": {";
        bool firstA = true;
        for (const auto& kv : *g_missionFlowPersistSave->activatedEvents)
        {
            if (!firstA) f << ", "; firstA = false;
            f << "\"" << kv.first << "\": " << kv.second;
        }
        f << "},\n";
        f << "    \"counter_attacks\": [";
        bool firstC = true;
        for (const auto& ca : *g_missionFlowPersistSave->counterAttacks)
        {
            if (!firstC) f << ", "; firstC = false;
            f << "{\"attack_id\":" << ca.attack_id
              << ",\"territory_id\":" << ca.territory_id
              << ",\"conquest_turn\":" << ca.conquest_turn
              << ",\"trigger_turn\":" << ca.trigger_turn
              << ",\"counter_mission\":\"" << EscapeJson(ca.counter_mission) << "\""
              << ",\"triggered\":" << (ca.triggered ? "true" : "false")
              << ",\"completed\":" << (ca.completed ? "true" : "false")
              << ",\"territory_lost\":" << (ca.territory_lost ? "true" : "false")
              << ",\"enemy_units\":[";
            for (size_t i = 0; i < ca.enemy_units.size(); ++i)
            {
                if (i) f << ",";
                f << ca.enemy_units[i];
            }
            f << "]}";
        }
        f << "]\n";
        f << "  },\n";
    }
    else
    {
        f << "  \"mission_flow\": null,\n";
    }

    f << "  \"player\": {"
        << "\"name\": \"" << EscapeJson(player.name) << "\", "
        << "\"rank\": " << player.rank << ", "
        << "\"experience\": " << player.experience << ", "
        << "\"actions\": " << player.actions
        << "},\n";

    // territories
    f << "  \"territories\": [\n";
    for (size_t i = 0; i < level.territories.size(); ++i)
    {
        const auto& t = level.territories[i];
        auto itM = territoryMission.find(t.id);
        auto itL = territoryLaunchCount.find(t.id);
        const std::string mission = (itM != territoryMission.end()) ? itM->second : t.mission;
        const int launches = (itL != territoryLaunchCount.end()) ? itL->second : 0;

        f << "    {\"id\": " << t.id
            << ", \"mission\": \"" << EscapeJson(mission)
            << "\", \"launches\": " << launches << "}";
        if (i + 1 < level.territories.size())
            f << ",";
        f << "\n";
    }
    f << "  ],\n";


    // commanders
    f << "  \"commander_generation\": {"
        << "\"window_start_turn\": " << cmdGenWindowStartTurn << ", "
        << "\"generated_in_window\": " << cmdGenCountInWindow
        << "},\n";

    f << "  \"player_commanders\": [\n";
    for (size_t i = 0; i < playerCommanders.size(); ++i)
    {
        const auto& c = playerCommanders[i];
        f << "    {\"name\": \"" << EscapeJson(c.name) << "\", \"rank\": " << c.rank
          << ", \"uid\": " << c.uid << ", \"battles_fought\": " << c.battles_fought << "}";
        if (i + 1 < playerCommanders.size())
            f << ",";
        f << "\n";
    }
    f << "  ],\n";

    f << "  \"available_commanders\": [\n";
    for (size_t i = 0; i < availableCommanders.size(); ++i)
    {
        const auto& c = availableCommanders[i];
        f << "    {\"name\": \"" << EscapeJson(c.name) << "\", \"rank\": " << c.rank
          << ", \"uid\": " << c.uid << ", \"battles_fought\": " << c.battles_fought << "}";
        if (i + 1 < availableCommanders.size())
            f << ",";
        f << "\n";
    }
    f << "  ],\n";

    // Hierarchy assignments. UIDs make these records independent of display
    // names and preserve formations after a native JSON save/reload.
    if (g_hierarchyPersistSave && g_hierarchyPersistSave->records)
    {
        f << "  \"hierarchy\": [\n";
        const auto& records = *g_hierarchyPersistSave->records;
        for (size_t i = 0; i < records.size(); ++i)
        {
            const auto& r = records[i];
            f << "    {\"slot\": \"" << EscapeJson(r.slot_id) << "\""
              << ", \"commander_uid\": " << r.commander_uid
              << ", \"unit_uid\": " << r.unit_uid
              << ", \"assigned_unit_uid\": " << r.assigned_unit_uid << "}";
            if (i + 1 < records.size()) f << ",";
            f << "\n";
        }
        f << "  ],\n";
    }
    else
    {
        f << "  \"hierarchy\": [],\n";
    }

    // units (with per-unit instance state if available)
    f << "  \"units\": [\n";
    for (size_t i = 0; i < units.size(); ++i)
    {
        const auto& u = units[i];
        f << "    {\"unit_id\": " << u.unit_id << ", \"count\": " << u.count << ", \"health\": " << u.health;

        // Write unit instance state (cooldown, experience, level, upgrades, custom_name)
        if (g_unitStatePersistSave && g_unitStatePersistSave->states && i < g_unitStatePersistSave->states->size())
        {
            const auto& st = (*g_unitStatePersistSave->states)[i];
            f << ", \"uid\": " << st.uid;
            f << ", \"cooldown\": " << st.cooldown_turns;
            f << ", \"cooldown_reason\": " << st.cooldown_reason;
            f << ", \"experience\": " << st.experience;
            f << ", \"level\": " << st.level;
            f << ", \"temporary\": " << (st.temporary ? "true" : "false");
            if (st.pending_kind != 0)
            {
                f << ", \"pending_kind\": " << st.pending_kind;
                f << ", \"pending_value\": " << st.pending_value;
                f << ", \"pending_cost\": " << st.pending_cost;
                f << ", \"pending_cancelable\": " << (st.pending_cancelable ? "true" : "false");
            }
            const char* saveSlotNames[3] = { "engine", "weapon", "armor" };
            for (int slot = 0; slot < 3; ++slot)
            {
                if (st.pending_upgrade_id[slot] < 0) continue;
                f << ", \"pending_" << saveSlotNames[slot] << "_id\": " << st.pending_upgrade_id[slot];
                f << ", \"pending_" << saveSlotNames[slot] << "_turns\": " << st.pending_upgrade_turns[slot];
                f << ", \"pending_" << saveSlotNames[slot] << "_cost\": " << st.pending_upgrade_cost[slot];
                f << ", \"pending_" << saveSlotNames[slot] << "_cancelable\": "
                  << (st.pending_upgrade_cancelable[slot] ? "true" : "false");
            }
            if (!st.custom_name.empty())
                f << ", \"custom_name\": \"" << EscapeJson(st.custom_name) << "\"";
            if (!st.upgrades.empty())
            {
                f << ", \"upgrades\": [";
                for (size_t ui = 0; ui < st.upgrades.size(); ++ui)
                {
                    f << st.upgrades[ui];
                    if (ui + 1 < st.upgrades.size()) f << ", ";
                }
                f << "]";
            }
        }

        f << "}";
        if (i + 1 < units.size())
            f << ",";
        f << "\n";
    }
    f << "  ]\n";
    f << "}\n";
    f.close();
    return !f.fail();
}

void StrategicLevelFrame::LoadStrategicState()
{
    (void)LoadStrategicStateFromPath(GetStrategicStatePath(m_level));
}

bool StrategicLevelFrame::PeekOriginalBigMapLevel(
    const std::filesystem::path& path, int& levelNumber, std::string* error)
{
    levelNumber = -1;
    std::vector<uint8_t> raw;
    if (!DecodeOriginalBigMapSave(path, raw, error))
        return false;
    levelNumber = static_cast<int>(raw[kOriginalBigMapLevelOffset]);
    return true;
}

bool StrategicLevelFrame::LoadOriginalBigMapSaveFromPath(
    const std::filesystem::path& path, std::string* warning)
{
    if (warning)
        warning->clear();

    std::vector<uint8_t> raw;
    std::string err;
    if (!DecodeOriginalBigMapSave(path, raw, &err))
    {
        if (warning) *warning = err;
        return false;
    }

    // Make sure a caller cannot accidentally apply a valid save to the wrong
    // strategic chapter.
    int expectedLevel = -1;
    {
        std::smatch m;
        const std::string fn = std::filesystem::path(m_level.source_path).filename().string();
        if (std::regex_search(fn, m, std::regex("LEVEL[_-]?(\\d{1,2})",
            std::regex_constants::icase)) && m.size() > 1)
        {
            expectedLevel = std::stoi(m[1].str());
        }
    }
    const int saveLevel = static_cast<int>(raw[kOriginalBigMapLevelOffset]);
    if (expectedLevel > 0 && expectedLevel != saveLevel)
    {
        if (warning)
        {
            std::ostringstream ss;
            ss << "BIG_MAP.SAV belongs to LEVEL_" << std::setfill('0')
               << std::setw(2) << saveLevel << ", but the opened DEF is LEVEL_"
               << std::setw(2) << expectedLevel << ".";
            *warning = ss.str();
        }
        return false;
    }

    // Czech retail data contains 41 tactical mission DEFs which do not exist
    // in the English release.  BIG_MAP.SAV does not store a language/version
    // flag, so compatibility is determined from the mission tokens actually
    // present in the save.  Czech assets can load both content sets; the clean
    // English set must reject a save as soon as it requires a Czech-only mission.
    const OriginalMissionAssetSet assetSet = OriginalDetectMissionAssetSet(m_spellData);
    const std::vector<std::string> czechOnlySaveMissions =
        OriginalFindCzechOnlyMissionsInSave(raw, m_level);
    if (assetSet == OriginalMissionAssetSet::English && !czechOnlySaveMissions.empty())
    {
        if (warning)
        {
            std::ostringstream ss;
            ss << "This BIG_MAP.SAV requires tactical missions from the Czech Spellcross data set, "
               << "but the currently loaded COMMON.FS is the English version.\n\n"
               << "The English release contains fewer missions and cannot continue this save reliably. "
               << "Load the Czech game assets and try again.\n\n"
               << "Czech-only mission" << (czechOnlySaveMissions.size() == 1 ? ": " : "s: ");
            const size_t limit = std::min<size_t>(czechOnlySaveMissions.size(), 8);
            for (size_t i = 0; i < limit; ++i)
            {
                if (i) ss << ", ";
                ss << czechOnlySaveMissions[i];
            }
            if (czechOnlySaveMissions.size() > limit)
                ss << ", ...";
            *warning = ss.str();
        }
        return false;
    }

    m_gameModeEnabled = true;
    m_turn = std::max(1, static_cast<int>(OriginalReadI16(raw, kOriginalBigMapRoundOffset)));
    m_money = OriginalReadI32(raw, kOriginalBigMapMoneyOffset);
    m_research = OriginalReadI32(raw, kOriginalBigMapResearchPoolOffset);
    m_player.name = "John Alexander";
    m_player.rank = static_cast<int>(static_cast<int8_t>(raw[kOriginalBigMapPlayerRankOffset]));
    m_player.experience = OriginalReadI32(raw, kOriginalBigMapPlayerXpOffset);
    m_player.actions = 0;

    // The save stores a 90-entry unit availability table separately from the
    // research records.  Use it as the authoritative campaign unlock state.
    m_levelResearchFlags.clear();
    for (int unitId = 0; unitId < 90; ++unitId)
    {
        if (OriginalReadI16(raw,
            kOriginalBigMapUnitAvailabilityOffset + static_cast<size_t>(unitId) * 2) != 0)
        {
            m_levelResearchFlags.insert(unitId);
        }
    }

    // Research records are ordered exactly like RESEARCH.DEF. State 3 means
    // completed/researched in original saves; 0/1/2 are not completed.
    m_researchCompleted.clear();
    m_researchProgressById.clear();
    m_researchActiveId = -1;
    m_researchActiveIndex = -1;
    m_researchBrowseIndex = -1;
    m_infoBrowseIndex = -1;
    m_researchAllocPerTurn = 0;
    const uint32_t researchCount = std::min<uint32_t>(200, OriginalReadU32(raw, 0));
    for (uint32_t i = 0; i < researchCount; ++i)
    {
        const size_t off = 8 + static_cast<size_t>(i) * 47;
        if (OriginalReadI16(raw, off) == 3)
            m_researchCompleted.insert(static_cast<int>(i));
    }
    EnsureResearchLoaded();
    NormalizeResearchSelection();

    // Territory state. Original territory record N corresponds to territory
    // id N+1; LEVEL_xx.DEF ids are built on the same numbering.
    m_ownedTerritories.clear();
    m_campaignOwnershipInitialized = true; // original save owns exactly its 0x0F flags
    m_territoryCurrentMission.clear();
    m_territoryLaunchCount.clear();
    m_territoryResources.clear();
    m_territoryTimeoutTurn.clear();
    m_territoryResources[kResourcesMetaTerritoryId] = TerritoryResourceState{};
    m_resourcesGlobalResearch = 0;
    SetGlobalResearchAllocation(0);

    int firstAttackable = -1;
    int firstOwned = -1;
    for (const auto& territory : m_level.territories)
    {
        const int index = territory.id - 1;
        if (index < 0)
            continue;
        const size_t off = kOriginalBigMapTerritoriesOffset +
            static_cast<size_t>(index) * 56;
        if (off + 56 > raw.size())
            continue;

        const int flags = raw[off];
        if (flags == 0x0F)
        {
            m_ownedTerritories.push_back(territory.id);
            if (firstOwned < 0) firstOwned = territory.id;
        }
        else if (firstAttackable < 0 && flags == 0x0D)
        {
            // Original Mod Launcher SpellSaveTerritories::isAccessible()
            // recognizes ONLY 0x0D. 0x0C = was accessible; 0x1D = was
            // unlocked (bug). Neither means a currently attackable target.
            firstAttackable = territory.id;
        }

        std::string mission = to_lower(OriginalReadString(raw, off + 14, 13));
        if (mission.size() > 4 && mission.substr(mission.size() - 4) == ".def")
            mission.resize(mission.size() - 4);
        if (mission.empty())
            mission = to_lower(territory.mission);
        m_territoryCurrentMission[territory.id] = mission;
        m_territoryLaunchCount[territory.id] = 0;

        TerritoryResourceState rs;
        const int remain = static_cast<int>(OriginalReadI16(raw, off + 0x2C));
        const int perTurn = static_cast<int>(OriginalReadI16(raw, off + 0x2E));
        rs.remaining = std::max(0, remain);
        rs.total = std::max(std::max(0, territory.strategic_points_total), rs.remaining);
        rs.incomePerTurn = std::max(0, perTurn);
        m_territoryResources[territory.id] = rs;

        const int remainTime = OriginalReadI32(raw, off + 0x28);
        if (remainTime >= 0)
            m_territoryTimeoutTurn[territory.id] = m_turn + remainTime;
    }
    m_selectedTerritory = firstAttackable >= 0 ? firstAttackable : firstOwned;

    // Player companies. Keep original slot number as UID (+1), so commander
    // host-company references can be translated without fuzzy name matching.
    m_playerUnits.clear();
    m_unitStates.clear();
    m_rosterRowUids.clear();
    std::array<uint32_t, 48> originalUnitUid{};
    std::array<int, 48> originalHierarchyPos{};
    originalHierarchyPos.fill(-1);

    int pendingRearms = 0;
    uint32_t maxUnitUid = 0;
    for (int slot = 0; slot < 48; ++slot)
    {
        const size_t off = kOriginalBigMapUnitsOffset + static_cast<size_t>(slot) * 66;
        const uint8_t flags = raw[off + 38];
        const std::string rawName = OriginalReadString(raw, off, 30);
        if (flags == 0 || rawName.empty())
            continue;

        int unitType = static_cast<int>(raw[off + 30]);
        const int pendingType = static_cast<int>(static_cast<int8_t>(raw[off + 62])) - 1;
        const int upgradeTimeout = static_cast<int>(static_cast<int8_t>(raw[off + 44]));
        if (pendingType >= 0)
            ++pendingRearms;

        const int hp = static_cast<int>(raw[off + 42]);
        const int hpMax = static_cast<int>(raw[off + 43]);
        const int health = hpMax > 0
            ? std::clamp((hp * 100 + hpMax / 2) / hpMax, 0, 100)
            : 100;

        const uint32_t uid = static_cast<uint32_t>(slot + 1);
        originalUnitUid[static_cast<size_t>(slot)] = uid;
        maxUnitUid = std::max(maxUnitUid, uid);
        originalHierarchyPos[static_cast<size_t>(slot)] =
            static_cast<int>(static_cast<int8_t>(raw[off + 46]));

        LevelData::PlayerUnitAdd add;
        add.unit_id = unitType;
        add.count = 1;
        add.health = health;
        add.extra = "-";
        add.strategic_uid = uid;
        add.experience = OriginalReadI32(raw, off + 32);
        add.experience_level = std::clamp(static_cast<int>(raw[off + 36]) + 1, 1, 12);
        m_playerUnits.push_back(add);

        UnitInstanceState state;
        state.uid = uid;
        state.cooldown_turns = std::max(
            static_cast<int>(raw[off + 39]), std::max(0, upgradeTimeout));
        state.experience = std::max(0, add.experience);
        state.level = add.experience_level;
        state.custom_name = OriginalCp895ToUtf8(rawName);
        state.temporary = ((flags & 0x01) == 0) || ((flags & 0x02) != 0);
        if (pendingType >= 0)
        {
            state.pending_kind = 3;
            state.pending_value = pendingType;
            state.pending_cost = 0; // original save does not expose/refund the already-paid amount here
            state.pending_cancelable = false;
        }

        const int engine = static_cast<int>(static_cast<int8_t>(raw[off + 48])) - 1;
        const int armor = static_cast<int>(static_cast<int8_t>(raw[off + 50])) - 1;
        const int weapon = static_cast<int>(static_cast<int8_t>(raw[off + 52])) - 1;
        for (int upgrade : {engine, armor, weapon})
        {
            if (upgrade >= 0 &&
                std::find(state.upgrades.begin(), state.upgrades.end(), upgrade) == state.upgrades.end())
            {
                state.upgrades.push_back(upgrade);
            }
        }

        m_unitStates.push_back(std::move(state));
    }
    m_nextRosterUid = std::max<uint32_t>(1, maxUnitUid + 1);
    RebuildRosterRowUidsFromUnitStates();

    // Commanders and hierarchy placement.
    m_playerCommanders.clear();
    m_availableCommanders.clear();
    m_commanderRankByUid.clear();
    std::vector<HierarchyPersistRec> hierarchy;
    hierarchy.reserve(64);

    // Unit positions are a flat 0..31 array: 8 battalions x 4 companies.
    for (int originalSlot = 0; originalSlot < 48; ++originalSlot)
    {
        const uint32_t uid = originalUnitUid[static_cast<size_t>(originalSlot)];
        const int pos = originalHierarchyPos[static_cast<size_t>(originalSlot)];
        if (uid == 0 || pos < 0 || pos >= 32)
            continue;

        HierarchyPersistRec rec;
        rec.slot_id = "battalion_" + std::to_string(pos / 4 + 1) +
            "_unit_" + std::to_string(pos % 4 + 1);
        rec.unit_uid = uid;
        hierarchy.push_back(std::move(rec));
    }

    // Load known commander-name pool so corrupt original name fields can be
    // repaired the same way Mašláň's editor repairs them.
    (void)EnsureCommanderNamesLoaded();
    std::unordered_set<std::string> usedCommanderNames;
    int repairedCommanderNames = 0;
    uint32_t maxCommanderUid = 0;

    struct OriginalCommanderPlacement
    {
        uint32_t uid = 0;
        uint16_t flags = 0;
        int unitSlot = -1;
    };
    std::vector<OriginalCommanderPlacement> commanderPlacements;

    for (int slot = 0; slot < 14; ++slot)
    {
        const size_t off = kOriginalBigMapCommandersOffset + static_cast<size_t>(slot) * 44;
        const uint16_t cflags = OriginalReadU16(raw, off + 40);

        const auto begin = raw.begin() + static_cast<std::ptrdiff_t>(off);
        const auto end = begin + 30;
        const auto nul = std::find(begin, end, static_cast<uint8_t>(0));
        std::string rawName;
        if (nul != end && nul != begin)
            rawName.assign(reinterpret_cast<const char*>(&*begin),
                static_cast<size_t>(std::distance(begin, nul)));

        // A zero-flags commander can still be an owned, currently unplaced
        // commander. A truly empty slot has neither a sane name nor placement.
        const bool hasPlacement = cflags != 0 && cflags != 0xFFFF;
        if (rawName.empty() && !hasPlacement)
            continue;

        std::string name = OriginalCp895ToUtf8(rawName);
        if (name.empty())
        {
            for (const auto& candidate : m_commanderNames)
            {
                if (!candidate.empty() && !usedCommanderNames.count(candidate))
                {
                    name = candidate;
                    ++repairedCommanderNames;
                    break;
                }
            }
        }
        if (name.empty())
        {
            name = "Commander " + std::to_string(slot + 1);
            ++repairedCommanderNames;
        }
        usedCommanderNames.insert(name);

        CommanderRec commander;
        commander.uid = static_cast<uint32_t>(slot + 1);
        commander.name = name;
        commander.rank = static_cast<int>(raw[off + 34]);
        commander.battles_fought = spellcross_strategy::ReadOriginalCommanderBattles(raw, off);
        maxCommanderUid = std::max(maxCommanderUid, commander.uid);
        m_commanderRankByUid[commander.uid] = commander.rank;
        m_playerCommanders.push_back(commander);

        OriginalCommanderPlacement placement;
        placement.uid = commander.uid;
        placement.flags = cflags;
        placement.unitSlot = static_cast<int>(static_cast<int8_t>(raw[off + 42]));
        commanderPlacements.push_back(placement);
    }
    m_nextCommanderUid = std::max<uint32_t>(1, maxCommanderUid + 1);

    for (const auto& placement : commanderPlacements)
    {
        if (placement.flags == 0 || placement.flags == 0xFFFF)
            continue;

        const int commandLevel = static_cast<int>(placement.flags >> 7);
        const int commandPos = static_cast<int>(placement.flags & 0x0F);
        std::string commanderSlot;
        std::string assignmentSlot;
        if (commandLevel == 0 && commandPos >= 0 && commandPos < 8)
        {
            const int n = commandPos + 1;
            commanderSlot = "battalion_" + std::to_string(n) + "_commander";
            assignmentSlot = commanderSlot + "_unit";
        }
        else if (commandLevel == 1 && commandPos >= 0 && commandPos < 4)
        {
            const int n = commandPos + 1;
            commanderSlot = "regiment_" + std::to_string(n) + "_commander";
            assignmentSlot = "regiment_" + std::to_string(n) + "_unit";
        }
        else if (commandLevel == 2 && commandPos >= 0 && commandPos < 2)
        {
            const int n = commandPos + 1;
            commanderSlot = "brigade_" + std::to_string(n) + "_commander";
            assignmentSlot = "brigade_" + std::to_string(n) + "_unit";
        }
        else
        {
            continue;
        }

        HierarchyPersistRec commanderRec;
        commanderRec.slot_id = commanderSlot;
        commanderRec.commander_uid = placement.uid;
        if (placement.unitSlot >= 0 && placement.unitSlot < 48)
            commanderRec.assigned_unit_uid =
                originalUnitUid[static_cast<size_t>(placement.unitSlot)];
        hierarchy.push_back(commanderRec);

        if (commanderRec.assigned_unit_uid != 0)
        {
            HierarchyPersistRec hostRec;
            hostRec.slot_id = assignmentSlot;
            hostRec.unit_uid = commanderRec.assigned_unit_uid;
            hierarchy.push_back(std::move(hostRec));
        }
    }
    RestoreHierarchyAssignments(hierarchy);

    // Original loss/kill counters.
    m_lossStats.enemy_all.light = OriginalReadI32(raw, 0x5101);
    m_lossStats.enemy_all.heavy = OriginalReadI32(raw, 0x5105);
    m_lossStats.enemy_all.air = OriginalReadI32(raw, 0x5109);
    m_lossStats.enemy_all.commanders = 0;
    m_lossStats.alliance_all.light = OriginalReadI32(raw, 0x510D);
    m_lossStats.alliance_all.heavy = OriginalReadI32(raw, 0x5111);
    m_lossStats.alliance_all.air = OriginalReadI32(raw, 0x5115);
    m_lossStats.alliance_all.commanders = OriginalReadI32(raw, 0x5119);
    m_lossStats.enemy_level.light = OriginalReadI32(raw, 0x511D);
    m_lossStats.enemy_level.heavy = OriginalReadI32(raw, 0x5121);
    m_lossStats.enemy_level.air = OriginalReadI32(raw, 0x5125);
    m_lossStats.enemy_level.commanders = 0;
    m_lossStats.alliance_level.light = OriginalReadI32(raw, 0x5129);
    m_lossStats.alliance_level.heavy = OriginalReadI32(raw, 0x512D);
    m_lossStats.alliance_level.air = OriginalReadI32(raw, 0x5131);
    m_lossStats.alliance_level.commanders = OriginalReadI32(raw, 0x5135);

    // Values that do not have a direct equivalent in BIG_MAP.SAV are reset
    // instead of inheriting stale data from the constructor/autosave.
    m_stats = MissionStats{};
    m_pendingMission = PendingMissionResult{};
    m_counterAttacks.clear();
    m_nextCounterAttackId = 1;
    // The DOS snapshot has no lossless mapping for this remake timer.
    m_lastEnemyAttackTurn = m_turn;
    m_selectedUnitsForMission.clear();
    m_selectedCommandersForMission.clear();
    m_cmdGenWindowStartTurn = ((m_turn - 1) / 25) * 25 + 1;
    m_cmdGenCountInWindow = 0;

    // We cannot losslessly map the original event runtime flags to the remake's
    // newer event bookkeeping. Reconstruct events that are certainly already
    // satisfied from current turn/territory state so past intro/condition events
    // are not replayed on the next end-turn.
    m_triggeredLevelEvents.clear();
    m_activatedEvents.clear();
    for (const auto& evt : m_level.events)
    {
        bool waitedTerritoriesOwned = true;
        for (int tid : evt.wait_for_territories)
        {
            if (std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid) ==
                m_ownedTerritories.end())
            {
                waitedTerritoriesOwned = false;
                break;
            }
        }

        if (evt.abs_time && evt.time_value >= 0 && m_turn >= evt.time_value &&
            (evt.wait_for_territories.empty() || waitedTerritoriesOwned))
        {
            m_triggeredLevelEvents.insert(evt.id);
        }
        else if (!evt.abs_time && evt.time_value < 0 &&
            !evt.wait_for_territories.empty() && waitedTerritoriesOwned)
        {
            m_triggeredLevelEvents.insert(evt.id);
        }
    }

    if (spellcross_menu::Model(this))
    {
        if (auto* item = spellcross_menu::Model(this)->FindItem(ID_MENU_GAME_MODE_TOGGLE))
            item->Check(true);
    }

    ApplyTerritoryVisibility();
    MarkOverlayDirty();

    // Immediately convert the imported state to our native JSON autosave. This
    // makes the import a one-time bridge: subsequent loads use the regular
    // campaign format, including hierarchy and stable instance UIDs.
    SaveStrategicState();

    if (warning && (repairedCommanderNames > 0 || pendingRearms > 0))
    {
        std::ostringstream ss;
        if (repairedCommanderNames > 0)
            ss << "Repaired " << repairedCommanderNames << " damaged commander name(s).";
        if (pendingRearms > 0)
        {
            if (repairedCommanderNames > 0) ss << " ";
            ss << "Preserved " << pendingRearms
               << " pending re-arm operation(s) from the original save.";
        }
        *warning = ss.str();
    }

    return true;
}

bool StrategicLevelFrame::LoadStrategicStateFromPath(const std::filesystem::path& path)
{
    spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
        "Strategic state load requested file=%s", path.filename().string().c_str());

    int turn = 1, money = 0, research = 0, selected = -1;
    PlayerProgress player{};
    std::unordered_map<int, std::string> terrM;
    std::unordered_map<int, int> terrL;
    std::vector<LevelData::PlayerUnitAdd> units;
    std::vector<CommanderRec> playerCmds;
    std::vector<CommanderRec> availCmds;
    int windowStart = 1;
    int genCount = 0;
    std::string level_def, ts;
    int loadedDifficulty = m_main ? (int)m_main->GetGameDifficulty() : (int)SpellMap::GameDifficulty::NORMAL;
    bool gm = false;
    std::vector<int> owned;
    std::unordered_map<int, TerritoryResourceState> terrRes;

    // Hook research persistence
    ResearchPersistLoadView rlv;
    rlv.activeId = &m_researchActiveId;
    rlv.activeIndex = &m_researchActiveIndex;
    rlv.allocPerTurn = &m_researchAllocPerTurn;
    rlv.progressById = &m_researchProgressById;
    rlv.completed = &m_researchCompleted;
    ResearchPersistLoadView* prevR = g_researchPersistLoad;
    g_researchPersistLoad = &rlv;

    // Hook unit state persistence
    std::vector<UnitInstanceState> loadedUnitStates;
    UnitStatePersistLoadView ulv;
    ulv.states = &loadedUnitStates;
    UnitStatePersistLoadView* prevU = g_unitStatePersistLoad;
    g_unitStatePersistLoad = &ulv;

    std::vector<HierarchyPersistRec> loadedHierarchy;
    HierarchyPersistLoadView hlv;
    hlv.records = &loadedHierarchy;
    HierarchyPersistLoadView* prevH = g_hierarchyPersistLoad;
    g_hierarchyPersistLoad = &hlv;

    MissionFlowPersistLoadView mflv;
    mflv.timeoutTurn = &m_territoryTimeoutTurn;
    mflv.triggeredEvents = &m_triggeredLevelEvents;
    mflv.activatedEvents = &m_activatedEvents;
    mflv.counterAttacks = &m_counterAttacks;
    mflv.nextAttackId = &m_nextCounterAttackId;
    mflv.lastEnemyAttackTurn = &m_lastEnemyAttackTurn;
    MissionFlowPersistLoadView* prevMF = g_missionFlowPersistLoad;
    g_missionFlowPersistLoad = &mflv;

    const bool ok = LoadStrategicStateFile(path, m_level, turn, money, research, selected, player, terrM, terrL, units,
        playerCmds, availCmds, windowStart, genCount,
        gm, owned, terrRes,
        &m_lossStats, &m_stats,
        &level_def, &ts, &loadedDifficulty);
    g_missionFlowPersistLoad = prevMF;
    g_hierarchyPersistLoad = prevH;
    g_unitStatePersistLoad = prevU;
    g_researchPersistLoad = prevR;

    if (ok)
    {
        if (m_main) m_main->SetGameDifficulty((SpellMap::GameDifficulty)std::clamp(loadedDifficulty, 0, 2));
        // Validate that this save matches current level (compare stem)
        const std::string curStem = spellcross_save::PortableStem(m_level.source_path);
        const std::string saveStem = spellcross_save::PortableStem(level_def);

        if (!curStem.empty() && !saveStem.empty() && curStem != saveStem)
        {
            return false; // save belongs to a different strategic level
        }

        m_pendingStrategicEventTexts.clear();
        m_turn = turn;
        m_money = money;
        m_research = research;
        m_selectedTerritory = selected;
        m_player = player;
        // Rank is derived data.  Recompute it from the canonical player-XP
        // thresholds so old saves made by the broken actions+XP logic repair
        // themselves immediately after loading.
        RecomputePlayerRank();
        m_territoryCurrentMission = std::move(terrM);
        m_territoryLaunchCount = std::move(terrL);
        m_playerUnits = std::move(units);
        m_unitStates = std::move(loadedUnitStates);
        NormalizeStrategicUnitInstances();
        m_playerCommanders = std::move(playerCmds);
        m_availableCommanders = std::move(availCmds);

        // Legacy Reloaded saves may store zero battles for officers already
        // holding First Lieutenant or a higher rank. Restore ONLY the retail
        // minimum implicit in the recorded rank (six for rank 1); campaign
        // mission totals cannot reconstruct each officer's actual deployments.
        if (m_ranks.empty())
            LoadRanksTable();
        for (auto& commander : m_playerCommanders)
            commander.battles_fought = spellcross_strategy::RestoreMinimumCommanderBattles(
                commander.rank, commander.battles_fought, m_ranks);
        for (auto& commander : m_availableCommanders)
            commander.battles_fought = spellcross_strategy::RestoreMinimumCommanderBattles(
                commander.rank, commander.battles_fought, m_ranks);

        // Keep references from the first saved UID; regenerate duplicates
        // without conflating unrelated officers in full hierarchies (#156).
        NormalizeCommanderIdentities();

        RestoreHierarchyAssignments(loadedHierarchy);
        ApplyCommanderRankPromotions();

        m_cmdGenWindowStartTurn = windowStart;
        m_cmdGenCountInWindow = genCount;

        m_gameModeEnabled = gm;
        m_ownedTerritories = std::move(owned);
        // Legacy saves may not have an ownership field at all. A present
        // empty array means the player lost every sector, while a missing
        // field means only that the old format could not store ownership.
        std::ifstream ownershipFile(path, std::ios::binary);
        const std::string ownershipJson(
            (std::istreambuf_iterator<char>(ownershipFile)),
            std::istreambuf_iterator<char>());
        const bool hasExplicitOwnership =
            ownershipJson.find("\"owned_territories\"") != std::string::npos;
        m_campaignOwnershipInitialized = hasExplicitOwnership;
        if (!hasExplicitOwnership && m_gameModeEnabled && m_ownedTerritories.empty())
        {
            m_ownedTerritories = ChooseStartTerritories_NoBriefing(m_level, m_spellData);
            m_campaignOwnershipInitialized = true;
        }

        // Repair saves produced by the old missing-TEXTS bug. It classified
        // every territory as a starting territory; such a fresh state has all
        // territories owned but no territory mission has ever been launched.
        bool noMissionWasLaunched = true;
        for (const auto& kv : m_territoryLaunchCount)
        {
            if (kv.second > 0)
            {
                noMissionWasLaunched = false;
                break;
            }
        }
        bool ownsEveryTerritory = !m_level.territories.empty();
        for (const auto& territory : m_level.territories)
        {
            if (std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), territory.id) == m_ownedTerritories.end())
            {
                ownsEveryTerritory = false;
                break;
            }
        }
        if (noMissionWasLaunched && ownsEveryTerritory)
        {
            const std::vector<int> expectedStart = ChooseStartTerritories_NoBriefing(m_level, m_spellData);
            if (!expectedStart.empty() && expectedStart.size() < m_ownedTerritories.size())
                m_ownedTerritories = expectedStart;
        }

        m_territoryResources = std::move(terrRes);
        // Backfill missing territories from the canonical LEVEL_XX.DEF economy.
        for (const auto& tt : m_level.territories)
        {
            if (m_territoryResources.find(tt.id) == m_territoryResources.end())
            {
                TerritoryResourceState st;
                st.total = std::max(0, tt.strategic_points_total);
                st.remaining = st.total;
                st.incomePerTurn = std::max(0, tt.strategic_points_per_turn);
                m_territoryResources[tt.id] = st;
            }
        }
        // Restore the global allocation immediately.  Previously it was only
        // copied out of the id=0 meta record after opening the Resources page,
        // so ending a turn straight after loading silently routed everything to money.
        const auto metaIt = m_territoryResources.find(kResourcesMetaTerritoryId);
        m_resourcesGlobalResearch = metaIt != m_territoryResources.end()
            ? std::max(0, metaIt->second.researchCarry) : 0;
        SetGlobalResearchAllocation(m_resourcesGlobalResearch);

        // A valid strategic save with zero owned sectors represents a defeat.
        // Never silently restore Start(n) after the Other Side captured it.
        if (spellcross_menu::Model(this))
        {
            auto* item = spellcross_menu::Model(this)->FindItem(ID_MENU_GAME_MODE_TOGGLE);
            if (item) item->Check(m_gameModeEnabled);
        }
        if (m_selectedTerritory >= 0)
            SelectTerritoryById(m_selectedTerritory);
    }

    return ok;

}

void StrategicLevelFrame::LoadPlayerStateFromPreviousLevel()
{
    const auto prevSave = FindPreviousLevelSavePath(m_level);
    if (prevSave.empty())
    {
        spellcross_dialog_ui::ShowThemedMessage("No previous level save found.", "Continue campaign", wxOK | wxICON_WARNING, this);
        return;
    }

    // Load previous level save into temporary variables
    int turn = 1, money = 0, research = 0, selected = -1;
    PlayerProgress player{};
    std::unordered_map<int, std::string> terrM;
    std::unordered_map<int, int> terrL;
    std::vector<LevelData::PlayerUnitAdd> units;
    std::vector<CommanderRec> playerCmds;
    std::vector<CommanderRec> availCmds;
    int windowStart = 1, genCount = 0;
    bool gm = false;
    std::vector<int> owned;
    std::unordered_map<int, TerritoryResourceState> terrRes;
    LossStats previousLossStats{};
    MissionStats previousMissionStats{};
    std::string level_def, ts;
    int loadedDifficulty = m_main ? (int)m_main->GetGameDifficulty() : (int)SpellMap::GameDifficulty::NORMAL;

    // Hook research persistence
    int resActiveId = -1, resActiveIndex = -1, resAllocPerTurn = 0;
    std::unordered_map<int, int> resProgressById;
    std::unordered_set<int> resCompleted;

    ResearchPersistLoadView rlv;
    rlv.activeId = &resActiveId;
    rlv.activeIndex = &resActiveIndex;
    rlv.allocPerTurn = &resAllocPerTurn;
    rlv.progressById = &resProgressById;
    rlv.completed = &resCompleted;
    ResearchPersistLoadView* prevR = g_researchPersistLoad;
    g_researchPersistLoad = &rlv;

    // Hook unit state persistence
    std::vector<UnitInstanceState> loadedUnitStates;
    UnitStatePersistLoadView ulv;
    ulv.states = &loadedUnitStates;
    UnitStatePersistLoadView* prevU = g_unitStatePersistLoad;
    g_unitStatePersistLoad = &ulv;

    std::vector<HierarchyPersistRec> loadedHierarchy;
    HierarchyPersistLoadView hlv;
    hlv.records = &loadedHierarchy;
    HierarchyPersistLoadView* prevH = g_hierarchyPersistLoad;
    g_hierarchyPersistLoad = &hlv;

    const bool ok = LoadStrategicStateFile(prevSave, m_level, turn, money, research, selected, player,
        terrM, terrL, units, playerCmds, availCmds, windowStart, genCount,
        gm, owned, terrRes, &previousLossStats, &previousMissionStats, &level_def, &ts, &loadedDifficulty);

    g_hierarchyPersistLoad = prevH;
    g_unitStatePersistLoad = prevU;
    g_researchPersistLoad = prevR;

    if (!ok)
    {
        spellcross_dialog_ui::ShowThemedMessage("Failed to load previous level save.", "Continue campaign", wxOK | wxICON_ERROR, this);
        return;
    }

    // --- Transfer player state (keep current level's territory/mission defaults) ---
    if (m_main) m_main->SetGameDifficulty((SpellMap::GameDifficulty)std::clamp(loadedDifficulty, 0, 2));
    m_money = money;
    m_research = research;
    m_player = player;
    // Never carry a stale serialized rank into a new chapter.
    RecomputePlayerRank();
    m_playerUnits = std::move(units);
    m_unitStates = std::move(loadedUnitStates);
    NormalizeStrategicUnitInstances();
    RemoveTemporaryUnitsForCampaignTransition();
    m_playerCommanders = std::move(playerCmds);
    m_availableCommanders.clear(); // pending offers don't carry over

    // Transfer research state
    m_researchActiveId = resActiveId;
    m_researchActiveIndex = resActiveIndex;
    m_researchAllocPerTurn = resAllocPerTurn;
    m_researchProgressById = std::move(resProgressById);
    m_researchCompleted = std::move(resCompleted);

    // Carry campaign-wide statistics into the new chapter while resetting the
    // per-level buckets.
    m_lossStats.alliance_all = previousLossStats.alliance_all;
    m_lossStats.enemy_all = previousLossStats.enemy_all;
    m_lossStats.alliance_level = {};
    m_lossStats.enemy_level = {};
    m_stats = previousMissionStats;

    // Enable game mode (campaign = game mode)
    m_gameModeEnabled = true;
    if (spellcross_menu::Model(this))
    {
        auto* item = spellcross_menu::Model(this)->FindItem(ID_MENU_GAME_MODE_TOGGLE);
        if (item) item->Check(m_gameModeEnabled);
    }

    // The new chapter gets its own original Start(n) territory set.
    m_campaignOwnershipInitialized = true;
    if (m_ownedTerritories.empty())
        m_ownedTerritories = ChooseStartTerritories_NoBriefing(m_level, m_spellData);
    if (m_ownedTerritories.empty() && !m_level.territories.empty())
        m_ownedTerritories.push_back(m_level.territories.front().id);

    // Add start_units from the new level (bonus units the player receives at level start)
    for (const auto& su : m_level.start_units)
        m_playerUnits.push_back(su);

    // New-level start units are permanent/core units. Split any count=N records
    // into one strategic company per row and allocate stable UIDs.
    NormalizeStrategicUnitInstances();

    NormalizeCommanderIdentities();

    // Keep surviving campaign formations. Temporary/support companies removed
    // above are simply skipped by the UID-based restoration.
    RestoreHierarchyAssignments(loadedHierarchy);

    // Load cumulative research flags for the new level (game mode unit filtering)
    {
        namespace fs = std::filesystem;
        fs::path defPath = fs::path(m_level.source_path);
        m_levelResearchFlags = GetCumulativeResearchFlags(defPath);
    }

    // Statistics have already been loaded from the exact previous-level save
    // selected above. Do not re-read strategic_stats.json here: that legacy
    // sidecar is global to an installation and may belong to a different save
    // slot/playthrough. The embedded JSON counters are authoritative.

    // Persist the merged state immediately
    SaveStrategicState();
}

void StrategicLevelFrame::SaveStrategicState() const
{
    const auto path = GetStrategicStatePath(m_level);
    ResearchPersistSaveView rsv;
    rsv.activeId = m_researchActiveId;
    rsv.activeIndex = m_researchActiveIndex;
    rsv.allocPerTurn = m_researchAllocPerTurn;
    rsv.progressById = &m_researchProgressById;
    rsv.completed = &m_researchCompleted;

    const ResearchPersistSaveView* prev = g_researchPersistSave;
    g_researchPersistSave = &rsv;

    UnitStatePersistSaveView usv;
    usv.states = &m_unitStates;
    const UnitStatePersistSaveView* prevU = g_unitStatePersistSave;
    g_unitStatePersistSave = &usv;

    const std::vector<HierarchyPersistRec> hierarchyRecords = CaptureHierarchyAssignments();
    HierarchyPersistSaveView hsv;
    hsv.records = &hierarchyRecords;
    const HierarchyPersistSaveView* prevH = g_hierarchyPersistSave;
    g_hierarchyPersistSave = &hsv;

    MissionFlowPersistSaveView mfsv;
    mfsv.timeoutTurn = &m_territoryTimeoutTurn;
    mfsv.triggeredEvents = &m_triggeredLevelEvents;
    mfsv.activatedEvents = &m_activatedEvents;
    mfsv.counterAttacks = &m_counterAttacks;
    mfsv.nextAttackId = &m_nextCounterAttackId;
    mfsv.lastEnemyAttackTurn = &m_lastEnemyAttackTurn;
    const MissionFlowPersistSaveView* prevMF = g_missionFlowPersistSave;
    g_missionFlowPersistSave = &mfsv;

    SaveStrategicStateFile(
        path, m_level, m_turn, m_money, m_research, m_selectedTerritory,
        m_player, m_territoryCurrentMission, m_territoryLaunchCount, m_playerUnits,
        m_playerCommanders, m_availableCommanders, m_cmdGenWindowStartTurn, m_cmdGenCountInWindow,
        m_gameModeEnabled, m_ownedTerritories, m_territoryResources,
        &m_lossStats, &m_stats,
        m_main ? (int)m_main->GetGameDifficulty() : (int)SpellMap::GameDifficulty::NORMAL,
        NowIsoLocal());

    g_missionFlowPersistSave = prevMF;
    g_hierarchyPersistSave = prevH;
    g_unitStatePersistSave = prevU;
    g_researchPersistSave = prev;
}

bool StrategicLevelFrame::ExportBattleSaveContext(std::string& level_def_path,
    std::string& strategic_state_json, PendingMissionResult& pending) const
{
    // A tactical save is a snapshot taken *inside* a mission.  Persist the
    // strategic side first, then embed those exact bytes into the battle save.
    // This is intentionally not just a filename link: loading an older battle
    // save must roll the strategic campaign back to the matching point in time.
    SaveStrategicState();

    level_def_path = m_level.source_path;
    pending = m_pendingMission;

    const auto path = GetStrategicStatePath(m_level);
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;

    strategic_state_json.assign(std::istreambuf_iterator<char>(f),
        std::istreambuf_iterator<char>());
    return !strategic_state_json.empty();
}

bool StrategicLevelFrame::ImportBattleSaveContext(const std::string& strategic_state_json,
    const PendingMissionResult& pending)
{
    if (strategic_state_json.empty())
        return false;

    const auto path = GetStrategicStatePath(m_level);
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec)
        return false;

    {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f)
            return false;
        f.write(strategic_state_json.data(), static_cast<std::streamsize>(strategic_state_json.size()));
        if (!f)
            return false;
    }

    LoadStrategicState();
    m_pendingMission = pending;
    return true;
}

bool StrategicLevelFrame::HasStrategicAutosave() const
{
    std::error_code ec;
    const auto path = GetStrategicStatePath(m_level);
    return std::filesystem::exists(path, ec) && !ec && std::filesystem::is_regular_file(path, ec);
}

bool StrategicLevelFrame::RecoverPendingMissionFromLoadedBattle(const std::string& mission_token)
{
    if (mission_token.empty())
        return false;

    const std::string token_up = to_upper(mission_token);
    int territory_id = -1;

    auto matches = [&](const std::string& candidate) -> bool
    {
        if (candidate.empty() || to_lower(candidate) == "none")
            return false;
        const std::string c = to_upper(candidate);
        return token_up == c || token_up.rfind(c, 0) == 0 || c.rfind(token_up, 0) == 0;
    };

    // Prefer the live mission state from the strategic autosave; fall back to
    // canonical territory mission/intro tokens for legacy saves.
    for (const auto& t : m_level.territories)
    {
        auto it = m_territoryCurrentMission.find(t.id);
        if (it != m_territoryCurrentMission.end() && matches(it->second))
        {
            territory_id = t.id;
            break;
        }
        if (matches(t.mission) || matches(t.intro_mission))
        {
            territory_id = t.id;
            break;
        }
    }
    // Legacy battle saves lack explicit mission identity. A mission family
    // can occur on several territories, so never guess a different sector
    // based on the first partial token match.
    if (territory_id < 0)
        return false;

    PendingMissionResult recovered;
    recovered.valid = true;
    recovered.territory_id = territory_id;
    recovered.mission_token = mission_token;
    // If this is an active strategic defence, bind it to the specific attack
    // found in the restored campaign snapshot. This is best-effort for legacy
    // saves, but prevents applying the recovered result as conquest rewards.
    for (auto it = m_counterAttacks.rbegin(); it != m_counterAttacks.rend(); ++it)
    {
        if (it->territory_id == territory_id && it->triggered && !it->completed)
        {
            recovered.counter_attack_id = it->attack_id;
            break;
        }
    }

    // Old .scsave files did not store the sent-roster mapping.  Reconstruct it
    // from tactical Alliance unit types and the strategic roster.  This is a
    // best-effort compatibility path only; new saves embed the exact mapping.
    SpellMap* tactical = m_main ? m_main->GetSpellMap() : nullptr;
    if (tactical && tactical->IsLoaded())
    {
        std::unordered_map<int, int> needed;
        std::unordered_map<uint32_t, int> tacticalUidTypes;
        for (auto* u : tactical->units)
        {
            if (!u || !u->unit || u->is_enemy)
                continue;
            if (u->strategic_uid != 0)
                tacticalUidTypes.emplace(u->strategic_uid, u->unit->type_id);
            else
                ++needed[u->unit->type_id];
        }

        // Rebuild the expanded strategic roster in exactly the order used at
        // launch. An exact tactical UID must be paired with its own strategic
        // company; collecting UIDs separately from indices used to misalign
        // them whenever different unit types or casualties were interleaved.
        std::vector<int> exactMatches(m_playerUnits.size(), 0);
        size_t row = 0;
        for (size_t i = 0; i < m_playerUnits.size(); ++i)
        {
            const auto& playerUnit = m_playerUnits[i];
            for (int k = 0; k < std::max(0, playerUnit.count); ++k, ++row)
            {
                const uint32_t uid = row < m_rosterRowUids.size()
                    ? m_rosterRowUids[row] : 0;
                auto match = tacticalUidTypes.find(uid);
                if (uid == 0 || match == tacticalUidTypes.end() ||
                    match->second != playerUnit.unit_id)
                    continue;
                recovered.sent_unit_indices.push_back(i);
                recovered.sent_unit_uids.push_back(uid);
                ++exactMatches[i];
                tacticalUidTypes.erase(match);
            }
        }

        // UID-less legacy survivors can only be matched by type. Their UID
        // slot is explicitly zero so indices/UIDs remain one-to-one.
        for (size_t i = 0; i < m_playerUnits.size(); ++i)
        {
            int& count = needed[m_playerUnits[i].unit_id];
            const int take = std::min(std::max(0, m_playerUnits[i].count - exactMatches[i]), count);
            for (int k = 0; k < take; ++k)
            {
                recovered.sent_unit_indices.push_back(i);
                recovered.sent_unit_uids.push_back(0);
            }
            count -= take;
        }
    }

    m_pendingMission = std::move(recovered);
    return true;
}


