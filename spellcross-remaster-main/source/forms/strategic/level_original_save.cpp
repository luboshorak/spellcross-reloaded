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

