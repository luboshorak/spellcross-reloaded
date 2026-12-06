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
#include "../../spellcross.h"
#include "../../fs_archive.h"
#include "../../strategic_campaign_unlock_rules.h"
#include "../../strategic_research_event_rules.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>

using spellcross_level_detail::GetStableBaseDir;
using spellcross_level_detail::StrategicLevelNumberFromPath;

std::filesystem::path spellcross_level_detail::GetStableBaseDir() {
    return std::filesystem::current_path();
}

int spellcross_level_detail::StrategicLevelNumberFromPath(const std::string& sourcePath)
{
    const std::string name = std::filesystem::path(sourcePath).filename().string();
    std::smatch match;
    std::regex re("LEVEL[_-]?(\\d{1,2})", std::regex_constants::icase);
    if (std::regex_search(name, match, re) && match.size() >= 2)
    {
        try { return std::stoi(match[1].str()); }
        catch (...) {}
    }
    return -1;
}

// ============================================================
// Research system (Strategic level)
// ============================================================

// CP895 (Kamenický / Czech DOS encoding) → Unicode codepoint table.
// Verified against test data from RESEARCH.CZ and sample BRF/INF files.
static const uint16_t kCp895ToUnicode[256] = {
    // 0x00-0x7F: identical to ASCII
    0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007,
    0x0008, 0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x000E, 0x000F,
    0x0010, 0x0011, 0x0012, 0x0013, 0x0014, 0x0015, 0x0016, 0x0017,
    0x0018, 0x0019, 0x001A, 0x001B, 0x001C, 0x001D, 0x001E, 0x001F,
    0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027,
    0x0028, 0x0029, 0x002A, 0x002B, 0x002C, 0x002D, 0x002E, 0x002F,
    0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037,
    0x0038, 0x0039, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F,
    0x0040, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045, 0x0046, 0x0047,
    0x0048, 0x0049, 0x004A, 0x004B, 0x004C, 0x004D, 0x004E, 0x004F,
    0x0050, 0x0051, 0x0052, 0x0053, 0x0054, 0x0055, 0x0056, 0x0057,
    0x0058, 0x0059, 0x005A, 0x005B, 0x005C, 0x005D, 0x005E, 0x005F,
    0x0060, 0x0061, 0x0062, 0x0063, 0x0064, 0x0065, 0x0066, 0x0067,
    0x0068, 0x0069, 0x006A, 0x006B, 0x006C, 0x006D, 0x006E, 0x006F,
    0x0070, 0x0071, 0x0072, 0x0073, 0x0074, 0x0075, 0x0076, 0x0077,
    0x0078, 0x0079, 0x007A, 0x007B, 0x007C, 0x007D, 0x007E, 0x007F,
    // 0x80-0xFF: CP895 Kamenický Czech/Slovak characters + box drawing + symbols
    0x010C, 0x00FC, 0x00E9, 0x010F, 0x00E4, 0x010E, 0x0164, 0x010D,  // 80-87: Č ü é ď ä Ď Ť č
    0x011B, 0x011A, 0x0139, 0x00CD, 0x00EE, 0x013D, 0x00C4, 0x00C1,  // 88-8F: ě Ě Ĺ Í î Ľ Ä Á
    0x00C9, 0x017E, 0x017D, 0x00F4, 0x00F6, 0x00D3, 0x016F, 0x00DA,  // 90-97: É ž Ž ô ö Ó ů Ú
    0x00FD, 0x00D6, 0x00DC, 0x0160, 0x013A, 0x0165, 0x0159, 0x0158,  // 98-9F: ý Ö Ü Š ĺ ť ř Ř
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x0148, 0x0147, 0x016E, 0x00D4,  // A0-A7: á í ó ú ň Ň Ů Ô
    0x0161, 0x0159, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,  // A8-AF: š ř ¬ ½ ¼ ¡ « »
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,  // B0-B7: box drawing
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,  // B8-BF
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,  // C0-C7
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,  // C8-CF
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,  // D0-D7
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,  // D8-DF
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,  // E0-E7: α ß Γ π Σ σ μ τ
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,  // E8-EF
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,  // F0-F7
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,  // F8-FF
};

static wxString DecodeCp895Text(const std::string& bytes)
{
    wxString ws;
    ws.reserve(bytes.size());
    for (unsigned char b : bytes)
        ws += static_cast<wxChar>(kCp895ToUnicode[b]);

    ws.Replace("\r\n", "\n");
    ws.Replace("\r", "\n");

    // Strip trailing ~ sentinel used in some INF/BRF files
    int tilde = ws.Find('~');
    if (tilde != wxNOT_FOUND)
        ws = ws.Left(tilde);

    ws.Trim(true).Trim(false);

    // Reflow hard line breaks from original game text files (designed for 320x200).
    // Replace single \n with space so text wraps to the full width of the text control.
    // Preserve paragraph breaks (double \n\n).
    {
        wxString reflowed;
        reflowed.reserve(ws.length());
        for (size_t i = 0; i < ws.length(); ++i)
        {
            if (ws[i] == '\n')
            {
                if (i + 1 < ws.length() && ws[i + 1] == '\n')
                {
                    reflowed += '\n';
                    reflowed += '\n';
                    ++i;
                    while (i + 1 < ws.length() && ws[i + 1] == '\n')
                        ++i;
                }
                else
                {
                    if (!reflowed.empty() && reflowed.Last() != ' ' && reflowed.Last() != '\n')
                        reflowed += ' ';
                }
            }
            else
            {
                reflowed += ws[i];
            }
        }
        ws = std::move(reflowed);
    }

    return ws;
}

// Keep old name as alias for any remaining call sites
static wxString DecodeCp852Text(const std::string& bytes)
{
    return DecodeCp895Text(bytes);
}

void StrategicLevelFrame::EnsureResearchLoaded()
{
    if (!m_researchDb.empty())
    {
        NormalizeResearchSelection();
        return;
    }

    namespace fs = std::filesystem;
    std::error_code ec;

    const fs::path base = GetStableBaseDir();
    const std::vector<fs::path> commonDirs = {
        base / "temp" / "COMMON",
        fs::current_path(ec) / "temp" / "COMMON",
        base / "builds" / "x64" / "Release" / "temp" / "COMMON",
        base / "builds" / "x64" / "Debug" / "temp" / "COMMON",
    };
    const std::vector<fs::path> researchDirs = {
        base / "temp" / "RESEARCH",
        fs::current_path(ec) / "temp" / "RESEARCH",
        base / "builds" / "x64" / "Release" / "temp" / "RESEARCH",
        base / "builds" / "x64" / "Debug" / "temp" / "RESEARCH",
    };

    auto loadFileBin = [&](const fs::path& p) -> std::string
        {
            std::ifstream f(p, std::ios::binary);
            if (!f) return {};
            return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        };

    auto loadExtracted = [&](const std::vector<fs::path>& dirs, const char* name) -> std::string
        {
            for (const auto& dir : dirs)
            {
                if (dir.empty()) continue;
                const fs::path pth = dir / name;
                if (!fs::exists(pth, ec)) continue;
                std::string raw = loadFileBin(pth);
                if (!raw.empty()) return raw;
            }
            return {};
        };

    auto archiveCandidates = [&](const wchar_t* archiveName) -> std::vector<fs::path>
        {
            std::vector<fs::path> out;
            if (m_spellData)
            {
                if (!m_spellData->data_path.empty())
                    out.emplace_back(fs::path(m_spellData->data_path) / archiveName);
                if (!m_spellData->cd_data_path.empty())
                    out.emplace_back(fs::path(m_spellData->cd_data_path) / archiveName);
            }
            out.emplace_back(base / archiveName);
            out.emplace_back(fs::current_path(ec) / archiveName);
            return out;
        };

    auto loadArchiveMember = [&](const wchar_t* archiveName, const char* member) -> std::string
        {
            for (const auto& pth : archiveCandidates(archiveName))
            {
                if (pth.empty() || !fs::exists(pth, ec) || fs::is_directory(pth, ec)) continue;
                try
                {
                    FSarchive arc(pth.wstring(), FSarchive::Options::NONE);
                    uint8_t* data = nullptr;
                    int size = 0;
                    if (arc.GetFile(member, &data, &size) == 0 && data && size > 0)
                        return std::string(reinterpret_cast<const char*>(data), static_cast<size_t>(size));
                }
                catch (...) {}
            }
            return {};
        };

    // ----------------------------------------------------------------
    // 1. Parse RESEARCH.DEF -> group, level, Time(), flags and OR prerequisites.
    //    Prefer the exported COMMON directory but fall back directly to COMMON.FS;
    //    this keeps Research/Info functional in a clean runtime with no pre-extract step.
    // ----------------------------------------------------------------
    struct DefRec
    {
        wxString group;
        int level = 0;
        int time = 0;
        int data = -1;
        wxString flags;
        std::vector<int> prereqs;
    };
    std::unordered_map<int, DefRec> defById;

    {
        std::string raw = loadExtracted(commonDirs, "RESEARCH.DEF");
        if (raw.empty()) raw = loadArchiveMember(L"COMMON.FS", "RESEARCH.DEF");
        if (!raw.empty())
        {
            DefRec cur;
            int curId = -1;
            bool inside = false;
            std::istringstream ss(raw);
            std::string line;
            while (std::getline(ss, line))
            {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                size_t first = line.find_first_not_of(" \t");
                if (first == std::string::npos) continue;
                line = line.substr(first);
                if (line.empty() || line[0] == ';') continue;

                static const std::regex rxItem(R"(Item\((\d+)\)\s*\{)");
                std::smatch m;
                if (std::regex_search(line, m, rxItem))
                {
                    cur = DefRec{};
                    curId = std::stoi(m[1].str());
                    inside = true;
                    continue;
                }
                if (!inside) continue;
                if (line == "}")
                {
                    if (curId >= 0) defById[curId] = std::move(cur);
                    inside = false;
                    curId = -1;
                    continue;
                }

                static const std::regex rxGroup(R"(Group\((\w+)\))");
                static const std::regex rxFlags(R"(Flags\((\w+)\))");
                static const std::regex rxLevel(R"(Level\((\d+)\))");
                static const std::regex rxTime(R"(Time\((\d+)\))");
                static const std::regex rxData(R"(Data\(([-]?\d+)\))");
                static const std::regex rxOr(R"(ORconnections\(([^)]+)\))");

                if (std::regex_search(line, m, rxGroup)) cur.group = wxString::FromUTF8(m[1].str());
                if (std::regex_search(line, m, rxFlags)) cur.flags = wxString::FromUTF8(m[1].str());
                if (std::regex_search(line, m, rxLevel)) cur.level = std::stoi(m[1].str());
                if (std::regex_search(line, m, rxTime)) cur.time = std::stoi(m[1].str());
                if (std::regex_search(line, m, rxData)) cur.data = std::stoi(m[1].str());
                if (std::regex_search(line, m, rxOr))
                {
                    std::istringstream argss(m[1].str());
                    std::string tok;
                    while (std::getline(argss, tok, ','))
                    {
                        size_t ts = tok.find_first_not_of(" \t");
                        if (ts == std::string::npos) continue;
                        try { cur.prereqs.push_back(std::stoi(tok.substr(ts))); }
                        catch (...) {}
                    }
                }
            }
        }
    }

    // Which Time(0)/Level(0) UnitType records are initially purchasable
    // cannot be decided from the CURRENT level's flags alone: some of these
    // same records are explicitly introduced by SetResearchFlag in later
    // chapters. Read all ten original campaign scripts, not a unit-ID list.
    // Require the complete inventory before inferring a default unlock; an
    // incomplete extracted installation must never unlock future tanks.
    m_campaignScriptedUnitFlags.clear();
    m_campaignUnlockScriptsComplete = false;
    constexpr int kRetailCampaignChapterCount = 10;
    auto collectFromDirectory = [&](const fs::path& dir) -> bool
        {
            std::set<int> allFlags;
            for (int lvl = 1; lvl <= kRetailCampaignChapterCount; ++lvl)
            {
                const std::string fileName = wxString::Format("LEVEL_%02d.DEF", lvl).ToStdString();
                const std::string source = loadFileBin(dir / fileName);
                if (source.empty()) return false;
                const auto flags = spellcross_strategy::ParseCampaignUnlockFlags(source);
                allFlags.insert(flags.begin(), flags.end());
            }
            m_campaignScriptedUnitFlags = std::move(allFlags);
            return true;
        };

    // Match the active campaign's extracted scripts if they are complete.
    // Prefer the actual source path to another installation's temp directory.
    std::vector<fs::path> campaignDirs = {fs::path(m_level.source_path).parent_path()};
    campaignDirs.insert(campaignDirs.end(), commonDirs.begin(), commonDirs.end());
    for (const auto& dir : campaignDirs)
    {
        if (dir.empty() || !fs::is_directory(dir, ec)) continue;
        if (collectFromDirectory(dir))
        {
            m_campaignUnlockScriptsComplete = true;
            break;
        }
    }

    // Clean installations usually keep scripts only inside COMMON.FS.
    // Open that archive once and collect all chapter unlocks in one pass.
    if (!m_campaignUnlockScriptsComplete)
    {
        for (const auto& pth : archiveCandidates(L"COMMON.FS"))
        {
            if (pth.empty() || !fs::exists(pth, ec) || fs::is_directory(pth, ec)) continue;
            try
            {
                FSarchive arc(pth.wstring(), FSarchive::Options::NONE);
                std::set<int> allFlags;
                bool complete = true;
                for (int lvl = 1; lvl <= kRetailCampaignChapterCount; ++lvl)
                {
                    const std::string fileName = wxString::Format("LEVEL_%02d.DEF", lvl).ToStdString();
                    uint8_t* data = nullptr;
                    int size = 0;
                    if (arc.GetFile(fileName.c_str(), &data, &size) != 0 || !data || size <= 0)
                    {
                        complete = false;
                        break;
                    }
                    const std::string script(reinterpret_cast<const char*>(data), static_cast<size_t>(size));
                    const auto flags = spellcross_strategy::ParseCampaignUnlockFlags(script);
                    allFlags.insert(flags.begin(), flags.end());
                }
                if (!complete) continue;
                m_campaignScriptedUnitFlags = std::move(allFlags);
                m_campaignUnlockScriptsComplete = true;
                break;
            }
            catch (...) {}
        }
    }

    // ----------------------------------------------------------------
    // 2. Research/encyclopedia titles from the current retail COMMON.FS.
    // These are positional RESEARCH.CZ/ENG entries indexed by Item(N).
    // ----------------------------------------------------------------
    std::vector<wxString> titleByIndex;
    if (m_spellData)
    {
        for (size_t index = 0; index < 512; ++index)
        {
            const std::string original = m_spellData->GetOriginalText("RESEARCH", index);
            if (original.empty()) break;
            titleByIndex.push_back(DecodeCp895Text(original));
        }
    }

    // ----------------------------------------------------------------
    // 3. BRF / INF texts. Read extracted temp/RESEARCH first, then fill gaps
    //    directly from RESEARCH.FS.  Stage 6 previously depended on a manually
    //    extracted directory, which is why this page could be visually present
    //    yet empty/non-functional in a normal build.
    // ----------------------------------------------------------------
    struct TextRec { wxString inf, brf; };
    std::unordered_map<int, TextRec> textById;
    static const std::regex rxTextFile(R"(^(R(\d{3})|RACES)\.(INF|BRF)$)",
        std::regex_constants::icase);

    auto absorbText = [&](const std::string& fn, const std::string& raw)
        {
            if (raw.empty()) return;
            std::smatch m;
            if (!std::regex_match(fn, m, rxTextFile) || !m[2].matched) return;
            std::string ext = m[3].str();
            for (auto& ch : ext) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            const int id = std::atoi(m[2].str().c_str());
            const wxString decoded = DecodeCp895Text(raw);
            if (ext == "INF") textById[id].inf = decoded;
            else              textById[id].brf = decoded;
        };

    for (const auto& researchDir : researchDirs)
    {
        if (!fs::exists(researchDir, ec) || !fs::is_directory(researchDir, ec)) continue;
        for (auto it = fs::directory_iterator(researchDir, ec); it != fs::directory_iterator(); ++it)
        {
            if (ec) break;
            if (!it->is_regular_file(ec)) continue;
            const std::string fn = it->path().filename().string();
            if (!std::regex_match(fn, rxTextFile)) continue;
            absorbText(fn, loadFileBin(it->path()));
        }
        if (!textById.empty()) break;
    }

    for (const auto& pth : archiveCandidates(L"RESEARCH.FS"))
    {
        if (pth.empty() || !fs::exists(pth, ec) || fs::is_directory(pth, ec)) continue;
        try
        {
            FSarchive arc(pth.wstring(), FSarchive::Options::NONE);
            for (auto* file : arc.GetFiles())
            {
                if (!file) continue;
                if (!std::regex_match(file->name, rxTextFile)) continue;
                if (file->data.empty()) continue;
                const std::string raw(reinterpret_cast<const char*>(file->data.data()), file->data.size());
                absorbText(file->name, raw);
            }
            break;
        }
        catch (...) {}
    }

    // ----------------------------------------------------------------
    // 4. Build database.  Keep Time(0) entries: they are not research choices,
    //    but they are essential encyclopedia/base-unit records for the Info page.
    // ----------------------------------------------------------------
    m_researchDb.clear();
    std::unordered_set<int> allIds;
    for (const auto& kv : defById) allIds.insert(kv.first);
    for (const auto& kv : textById) allIds.insert(kv.first);

    for (int id : allIds)
    {
        const DefRec* def = defById.count(id) ? &defById[id] : nullptr;
        const TextRec* textRec = textById.count(id) ? &textById[id] : nullptr;
        if (def && def->flags == "Special") continue;

        ResearchItem item;
        item.id = id;
        item.code = wxString::Format("R%03d", id);
        item.title = (id >= 0 && id < static_cast<int>(titleByIndex.size()) && !titleByIndex[id].empty())
            ? titleByIndex[id] : item.code;
        if (textRec) { item.brief = textRec->brf; item.info = textRec->inf; }

        if (def)
        {
            item.group = def->group;
            item.level = def->level;
            item.researchable = def->time > 0;
            item.cost = item.researchable ? std::max(1, def->time) : 0;
            item.flags = def->flags;
            item.data = def->data;
            item.prerequisites = def->prereqs;
        }
        else
        {
            item.researchable = true;
            item.cost = 20;
        }
        m_researchDb.push_back(std::move(item));
    }

    auto groupOrder = [](const wxString& g) -> int {
        if (g == "Global") return 0;
        if (g == "Technologies") return 1;
        if (g == "Upgrades") return 2;
        if (g == "Races") return 3;
        return 4;
    };
    std::sort(m_researchDb.begin(), m_researchDb.end(),
        [&](const ResearchItem& a, const ResearchItem& b)
        {
            const int ga = groupOrder(a.group), gb = groupOrder(b.group);
            if (ga != gb) return ga < gb;
            if (a.level != b.level) return a.level < b.level;
            return a.id < b.id;
        });

    NormalizeResearchSelection();
}

bool StrategicLevelFrame::IsResearchUnlocked(const ResearchItem& item) const
{
    // RESEARCH.DEF ORconnections can reference either an ordinary completed
    // research project OR a Special flag emitted by a LEVEL event. In LEVEL_09,
    // Item(135) needs flag 138 and Item(136) needs flag 139. Special records
    // are not selectable projects and must not be inserted into completed.
    //
    // Derive flags from persisted triggered-event IDs as well as LevelInit:
    // v0.9.6.6 saves do not persist mutations of m_level.research_flags.
    const auto flags = spellcross_strategy::EffectiveResearchFlags(
        m_level.research_flags, m_level.events, m_triggeredLevelEvents);
    return spellcross_strategy::AnyResearchPrerequisiteUnlocked(
        item.prerequisites, m_researchCompleted, flags);
}

bool StrategicLevelFrame::IsResearchAvailable(const ResearchItem& item) const
{
    if (!item.researchable || item.id < 0) return false;
    if (m_researchCompleted.count(item.id) > 0) return false;
    if (m_gameModeEnabled)
    {
        const int levelNum = StrategicLevelNumberFromPath(m_level.source_path);
        if (levelNum > 0 && item.level > levelNum) return false;
    }
    return IsResearchUnlocked(item);
}

bool StrategicLevelFrame::IsInfoItemVisible(const ResearchItem& item) const
{
    if (!m_gameModeEnabled) return true;
    if (item.id < 0) return false;

    // Player-researchable knowledge moves to Info only after completion.
    if (item.researchable)
        return m_researchCompleted.count(item.id) > 0;

    // Encyclopedia visibility for a base unit follows the same unlock policy
    // as the buy screen; the first SetResearchFlag need not mention every unit.
    if ((item.flags == "UnitType" || item.flags == "NewUnit") && item.data >= 0)
        return IsCampaignUnitUnlocked(item.data);

    return true;
}

bool StrategicLevelFrame::IsCampaignUnitUnlocked(int unitType) const
{
    if (!m_gameModeEnabled) return true;
    if (unitType < 0) return false;
    if (m_levelResearchFlags.count(unitType) > 0) return true;
    for (const auto& item : m_researchDb)
    {
        if (item.data != unitType) continue;
        if (item.flags == "UnitType")
        {
            if (spellcross_strategy::IsUnscriptedBaseUnit(
                    item.researchable, item.level, !item.prerequisites.empty(),
                    m_campaignUnlockScriptsComplete,
                    m_campaignScriptedUnitFlags.count(unitType) > 0))
                return true;
        }
        else if (item.flags == "NewUnit")
        {
            if (item.researchable)
            {
                if (item.id >= 0 && m_researchCompleted.count(item.id) > 0) return true;
            }
            else if (!item.prerequisites.empty() && IsResearchUnlocked(item))
                return true;
        }
    }
    return false;
}

void StrategicLevelFrame::NormalizeResearchSelection()
{
    if (m_researchDb.empty())
    {
        m_researchActiveId = -1;
        m_researchActiveIndex = -1;
        m_researchBrowseIndex = -1;
        m_infoBrowseIndex = -1;
        return;
    }

    int resolvedActive = -1;
    if (m_researchActiveId >= 0)
    {
        for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
            if (m_researchDb[static_cast<size_t>(i)].id == m_researchActiveId)
            { resolvedActive = i; break; }
    }
    else if (m_researchActiveIndex >= 0 && m_researchActiveIndex < static_cast<int>(m_researchDb.size()))
    {
        const ResearchItem& old = m_researchDb[static_cast<size_t>(m_researchActiveIndex)];
        if (old.researchable && old.id >= 0)
        {
            resolvedActive = m_researchActiveIndex;
            m_researchActiveId = old.id;
        }
    }

    if (resolvedActive >= 0)
    {
        const ResearchItem& active = m_researchDb[static_cast<size_t>(resolvedActive)];
        if (!active.researchable || m_researchCompleted.count(active.id) > 0)
            resolvedActive = -1;
    }
    m_researchActiveIndex = resolvedActive;
    if (resolvedActive < 0)
    {
        m_researchActiveId = -1;
        m_researchAllocPerTurn = 0;
    }

    if (m_researchBrowseIndex < 0 || m_researchBrowseIndex >= static_cast<int>(m_researchDb.size()) ||
        !IsResearchAvailable(m_researchDb[static_cast<size_t>(m_researchBrowseIndex)]))
    {
        // Native behaviour is friendlier when the browser follows the active
        // project first; only if there is no valid active project do we fall
        // back to the first researchable item in the list.
        m_researchBrowseIndex = -1;
        if (resolvedActive >= 0 && resolvedActive < static_cast<int>(m_researchDb.size()) &&
            IsResearchAvailable(m_researchDb[static_cast<size_t>(resolvedActive)]))
        {
            m_researchBrowseIndex = resolvedActive;
        }
        else
        {
            for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
                if (IsResearchAvailable(m_researchDb[static_cast<size_t>(i)]))
                { m_researchBrowseIndex = i; break; }
        }
    }

    if (m_infoBrowseIndex < 0 || m_infoBrowseIndex >= static_cast<int>(m_researchDb.size()) ||
        !IsInfoItemVisible(m_researchDb[static_cast<size_t>(m_infoBrowseIndex)]))
    {
        m_infoBrowseIndex = -1;
        for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
            if (IsInfoItemVisible(m_researchDb[static_cast<size_t>(i)]))
            { m_infoBrowseIndex = i; break; }
    }
}

bool StrategicLevelFrame::StartResearchIndex(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(m_researchDb.size())) return false;
    const ResearchItem& item = m_researchDb[static_cast<size_t>(idx)];
    if (!IsResearchAvailable(item)) return false;
    m_researchBrowseIndex = idx;
    m_researchActiveIndex = idx;
    m_researchActiveId = item.id;
    m_researchAllocPerTurn = 1;
    m_originalResearchBrowseTextScroll = 0;
    m_originalResearchActiveTextScroll = 0;
    return true;
}

void StrategicLevelFrame::EnterResearchMode()
{
    EnsureResearchLoaded();
    m_researchMode = true;

    // Switch pages: left details + middle list
    if (m_leftBook) m_leftBook->SetSelection(4);
    if (m_midBook)  m_midBook->SetSelection(1);

    // Button keeps its icon - clicking it again will leave research mode

    RefreshResearchUI();
}

void StrategicLevelFrame::LeaveResearchMode()
{
    m_researchMode = false;

    if (m_leftBook) m_leftBook->SetSelection(0);
    if (m_midBook)  m_midBook->SetSelection(0);

    RefreshUI();
}

void StrategicLevelFrame::SelectResearchIndex(int idx)
{
    if (idx < 0 || idx >= (int)m_researchDb.size())
        return;

    // Clicking in the list only updates the browse selection (bottom info box).
    // The active research item (top box) only changes when Start is pressed.
    m_researchBrowseIndex = idx;
    m_originalResearchBrowseTextScroll = 0;

    RefreshResearchUI();
}

void StrategicLevelFrame::OnResearchList(wxCommandEvent& ev)
{
    // Selection handling is done via wxEVT_LIST_ITEM_SELECTED lambda bound in BuildUI.
    // This stub remains for EVT_TABLE compatibility if needed.
    (void)ev;
}

void StrategicLevelFrame::OnResearchAlloc(wxCommandEvent&)
{
    // Allocation slider removed – research uses all available points automatically.
}

void StrategicLevelFrame::OnResearchStartStop(wxCommandEvent&)
{
    EnsureResearchLoaded();
    if (m_researchAllocPerTurn > 0)
        m_researchAllocPerTurn = 0;
    else if (m_researchActiveIndex >= 0 &&
             m_researchActiveIndex < static_cast<int>(m_researchDb.size()) &&
             IsResearchAvailable(m_researchDb[static_cast<size_t>(m_researchActiveIndex)]))
        m_researchAllocPerTurn = 1;
    else
        StartResearchIndex(m_researchBrowseIndex);

    RefreshResearchUI();
    SaveStrategicState();
}

void StrategicLevelFrame::RefreshResearchUI()
{
    if (!m_researchList && !m_researchText && !m_researchActiveText)
        return;

    // Re-entrancy guard: SetItemState fires wxEVT_LIST_ITEM_SELECTED which
    // calls SelectResearchIndex -> RefreshResearchUI -> DeleteAllItems -> crash.
    if (m_researchRefreshing)
        return;
    m_researchRefreshing = true;
    struct RGuard { bool& f; ~RGuard() { f = false; } } _rg{ m_researchRefreshing };

    EnsureResearchLoaded();

    NormalizeResearchSelection();

    // ----------------------------------------------------------------
    // Categorized list (wxListCtrl)
    // ItemData: (wxUIntPtr)-1 = group header row (not selectable)
    //           other values  = index into m_researchDb
    // ----------------------------------------------------------------
    static constexpr long kHdrSentinel = -1L;

    if (m_researchList)
    {
        m_researchList->Freeze();
        m_researchList->DeleteAllItems();

        const wxColour clrHeader = m_palette.heading;
        const wxColour clrNormal = m_palette.text;

        wxString lastGroup;
        long row = 0, selRow = -1;

        for (int i = 0; i < (int)m_researchDb.size(); ++i)
        {
            const ResearchItem& it = m_researchDb[i];
            if (!IsResearchAvailable(it))
                continue;

            // Group header
            if (it.group != lastGroup)
            {
                lastGroup = it.group;
                if (!lastGroup.empty())
                {
                    m_researchList->InsertItem(row, lastGroup);
                    m_researchList->SetItemData(row, kHdrSentinel);
                    m_researchList->SetItemTextColour(row, clrHeader);
                    ++row;
                }
            }

            const bool active = (it.id == m_researchActiveId && m_researchAllocPerTurn > 0);
            wxString label = wxString("  ") + it.title;
            if (active) label += " >";
            m_researchList->InsertItem(row, label);
            m_researchList->SetItemData(row, static_cast<wxUIntPtr>(i));
            m_researchList->SetItemTextColour(row, clrNormal);

            if (i == m_researchBrowseIndex)
                selRow = row;
            ++row;
        }

        // Auto-fit column
        if (row > 0)
        {
            m_researchList->SetColumnWidth(0, wxLIST_AUTOSIZE);
            const int lw = m_researchList->GetClientSize().GetWidth();
            if (m_researchList->GetColumnWidth(0) < lw)
                m_researchList->SetColumnWidth(0, lw);
        }

        // Select active item (guard prevents re-entrant call here)
        if (selRow >= 0)
        {
            m_researchList->SetItemState(selRow,
                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
            m_researchList->EnsureVisible(selRow);
        }
        m_researchList->Thaw();
    }

    // Start/Stop button
    if (m_btnResearchStart)
        m_btnResearchStart->SetLabel(m_researchAllocPerTurn > 0 ? "Stop" : "Start");

    // ----------------------------------------------------------------
    // Top box: BRF of the item currently being researched
    // ----------------------------------------------------------------
    if (m_researchActiveText)
    {
        if (m_researchActiveIndex >= 0
            && m_researchActiveIndex < (int)m_researchDb.size())
        {
            const ResearchItem& cur = m_researchDb[m_researchActiveIndex];
            m_researchActiveText->SetValue(cur.brief.empty() ? cur.info : cur.brief);
        }
        else
            m_researchActiveText->SetValue(wxEmptyString);
    }

    // ----------------------------------------------------------------
    // Progress gauge
    // ----------------------------------------------------------------
    if (m_researchGauge && m_researchGaugeLabel)
    {
        if (m_researchActiveIndex >= 0
            && m_researchActiveIndex < (int)m_researchDb.size())
        {
            const ResearchItem& cur = m_researchDb[m_researchActiveIndex];
            const int cost = std::max(1, cur.cost);
            const int prog = m_researchProgressById.count(cur.id)
                ? m_researchProgressById.at(cur.id) : 0;
            m_researchGauge->SetRange(cost);
            m_researchGauge->SetValue(std::min(prog, cost));
            m_researchGaugeLabel->SetLabel(
                wxString::Format("%d/%d", std::min(prog, cost), cost));
        }
        else
        {
            m_researchGauge->SetRange(100);
            m_researchGauge->SetValue(0);
            m_researchGaugeLabel->SetLabel("0/0");
        }
    }

    // ----------------------------------------------------------------
    // Bottom box: INF of the item selected for browsing
    // ----------------------------------------------------------------
    if (m_researchText)
    {
        const int bi = (m_researchBrowseIndex >= 0) ? m_researchBrowseIndex : m_researchActiveIndex;
        if (bi >= 0 && bi < (int)m_researchDb.size())
        {
            const ResearchItem& cur = m_researchDb[bi];
            wxString txt = cur.info.empty() ? cur.brief : cur.info;
            m_researchText->SetValue(txt);
        }
        else
            m_researchText->SetValue("Select an item from the list.");
    }
}


// ============================================================
// Info / Encyclopedia mode (read-only browsing of discovered items)
// ============================================================

void StrategicLevelFrame::EnterInfoMode()
{
    EnsureResearchLoaded();
    m_infoMode = true;

    // Switch pages: left info panel + middle info list
    // Page indices: 0=map, 1=hierarchy, 2=resources, 3=stats, 4=research, 5=info
    if (m_leftBook) m_leftBook->SetSelection(5);
    // Mid book: 0=roster, 1=research, 2=info
    if (m_midBook)  m_midBook->SetSelection(2);

    // Button keeps its icon - clicking it again will leave info mode

    RefreshInfoUI();
}

void StrategicLevelFrame::LeaveInfoMode()
{
    m_infoMode = false;

    if (m_leftBook) m_leftBook->SetSelection(0);
    if (m_midBook)  m_midBook->SetSelection(0);

    RefreshUI();
}

void StrategicLevelFrame::SelectInfoIndex(int idx)
{
    if (idx < 0 || idx >= (int)m_researchDb.size())
        return;

    m_infoBrowseIndex = idx;
    RefreshInfoUI();
}

void StrategicLevelFrame::RefreshInfoUI()
{
    if (!m_infoList && !m_infoText)
        return;

    // Re-entrancy guard
    if (m_infoRefreshing)
        return;
    m_infoRefreshing = true;
    struct RGuard { bool& f; ~RGuard() { f = false; } } _rg{ m_infoRefreshing };

    EnsureResearchLoaded();

    NormalizeResearchSelection();

    // ----------------------------------------------------------------
    // Categorized list (wxListCtrl)
    // ----------------------------------------------------------------
    static constexpr long kHdrSentinel = -1L;

    if (m_infoList)
    {
        m_infoList->Freeze();
        m_infoList->DeleteAllItems();

        const wxColour clrHeader = m_palette.heading;
        const wxColour clrNormal = m_palette.text;

        wxString lastGroup;
        long row = 0, selRow = -1;

        for (int i = 0; i < (int)m_researchDb.size(); ++i)
        {
            const ResearchItem& it = m_researchDb[i];

            // Filter: only show items that pass visibility check
            if (!IsInfoItemVisible(it))
                continue;

            // Group header
            if (it.group != lastGroup)
            {
                lastGroup = it.group;
                if (!lastGroup.empty())
                {
                    m_infoList->InsertItem(row, lastGroup);
                    m_infoList->SetItemData(row, kHdrSentinel);
                    m_infoList->SetItemTextColour(row, clrHeader);
                    ++row;
                }
            }

            wxString label = wxString("  ") + it.title;
            m_infoList->InsertItem(row, label);
            m_infoList->SetItemData(row, static_cast<wxUIntPtr>(i));
            m_infoList->SetItemTextColour(row, clrNormal);

            if (i == m_infoBrowseIndex)
                selRow = row;
            ++row;
        }

        // Auto-fit column
        if (row > 0)
        {
            m_infoList->SetColumnWidth(0, wxLIST_AUTOSIZE);
            const int lw = m_infoList->GetClientSize().GetWidth();
            if (m_infoList->GetColumnWidth(0) < lw)
                m_infoList->SetColumnWidth(0, lw);
        }

        // Select item
        if (selRow >= 0)
        {
            m_infoList->SetItemState(selRow,
                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
            m_infoList->EnsureVisible(selRow);
        }
        m_infoList->Thaw();
    }

    // ----------------------------------------------------------------
    // Info text box: detail of the selected item
    // ----------------------------------------------------------------
    if (m_infoText)
    {
        if (m_infoBrowseIndex >= 0 && m_infoBrowseIndex < (int)m_researchDb.size())
        {
            const ResearchItem& cur = m_researchDb[m_infoBrowseIndex];
            wxString txt = cur.info.empty() ? cur.brief : cur.info;
            m_infoText->SetValue(txt);
        }
        else
        {
            if (m_gameModeEnabled)
                m_infoText->SetValue("Select a discovered item from the list.\n\nIn campaign mode, only researched items are shown.");
            else
                m_infoText->SetValue("Select an item from the list to view details.");
        }
    }
}

void StrategicLevelFrame::OnShowInfo(wxCommandEvent&)
{
    // Leave buy mode if active
    if (m_buyModeActive)
        LeaveBuyMode();

    // Leave research mode if active
    if (m_researchMode)
        LeaveResearchMode();

    // Toggle info mode
    if (m_infoMode)
        LeaveInfoMode();
    else
        EnterInfoMode();
}


void StrategicLevelFrame::ApplyResearchTickEndTurn()
{
    // Research allocation is automatic: when research is active, the current
    // per-turn research allocation advances the active project.  The original
    // UI displays this allocation continuously in the top-right status panel;
    // it is not a bank that gets zeroed after every turn.
    if (m_researchAllocPerTurn <= 0)
        return;

    EnsureResearchLoaded();
    if (m_researchDb.empty() || m_researchActiveIndex < 0
        || m_researchActiveIndex >= (int)m_researchDb.size())
        return;

    const ResearchItem& cur = m_researchDb[m_researchActiveIndex];
    if (!cur.researchable || cur.id < 0 || m_researchCompleted.count(cur.id) || !IsResearchUnlocked(cur))
        return;

    const int spend = std::max(0, m_research);
    if (spend <= 0)
        return;

    const int cost = std::max(1, cur.cost);
    int& prog = m_researchProgressById[cur.id];

    // 3 strategic points produce one research point. Apply that point once;
    // Stage 6 both accumulated it as currency and multiplied it again by two.
    prog += spend;

    if (prog >= cost)
    {
        prog = cost;
        m_researchCompleted.insert(cur.id);
        m_researchAllocPerTurn = 0;
        m_researchActiveId = -1;
        m_researchActiveIndex = -1;
        NormalizeResearchSelection();
    }
}

void StrategicLevelFrame::OnShowStrategicMap(wxCommandEvent&)
{
    if (m_researchMode) LeaveResearchMode();
    if (m_infoMode) LeaveInfoMode();
    if (m_unitsModeActive) LeaveUnitsMode();
    if (m_leftBook)
        m_leftBook->SetSelection(0);
    if (m_midBook)
        m_midBook->SetSelection(0);
}
