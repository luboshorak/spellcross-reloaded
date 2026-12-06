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
#include "../../strategic_commander_experience_rules.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>

using spellcross_level_detail::kCleanUiMargin;
using spellcross_level_detail::ParseJsonIntField;

bool spellcross_level_detail::ParseJsonIntField(const std::string& obj, const char* key, int& outValue)
{
    if (!key)
        return false;

    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos)
        return false;

    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return false;

    ++pos;
    while (pos < obj.size() && std::isspace(static_cast<unsigned char>(obj[pos])))
        ++pos;

    const char* start = obj.c_str() + pos;
    char* end = nullptr;
    long value = std::strtol(start, &end, 10);
    if (end == start)
        return false;

    outValue = static_cast<int>(value);
    return true;
}

// ============================================================
// Statistics page (integrated from former form_strategic.*)
// ============================================================

void StrategicLevelFrame::BuildStatsPage()
{
    if (!m_statsPanel || !m_midStatsPanel)
        return;

    // Group boxes and text retain their layout and use the shared wx theme.
    auto* leftRoot = new wxBoxSizer(wxVERTICAL);

    auto buildLossGroup = [&](wxWindow* parent, const wxString& title,
                              wxStaticText*& lightA, wxStaticText*& lightE,
                              wxStaticText*& heavyA, wxStaticText*& heavyE,
                              wxStaticText*& airA, wxStaticText*& airE,
                              wxStaticText*& cmdA, wxStaticText*& cmdE)
        {
            auto* box = new wxStaticBoxSizer(wxVERTICAL, parent, title);
            auto* grid = new wxFlexGridSizer(0, 3, 8, 18);
            grid->AddGrowableCol(0, 1);

            auto* blank = new wxStaticText(box->GetStaticBox(), wxID_ANY, "");
            auto* alliance = new wxStaticText(box->GetStaticBox(), wxID_ANY, "Alliance");
            auto* enemy = new wxStaticText(box->GetStaticBox(), wxID_ANY, "Enemy");
            alliance->SetFont(m_fontHeading);
            enemy->SetFont(m_fontHeading);
            grid->Add(blank, 1, wxEXPAND);
            grid->Add(alliance, 0, wxALIGN_RIGHT);
            grid->Add(enemy, 0, wxALIGN_RIGHT);

            auto addRow = [&](const wxString& caption, wxStaticText*& outA, wxStaticText*& outE)
                {
                    auto* label = new wxStaticText(box->GetStaticBox(), wxID_ANY, caption);
                    label->SetFont(m_fontText);
                    outA = new wxStaticText(box->GetStaticBox(), wxID_ANY, "0");
                    outE = new wxStaticText(box->GetStaticBox(), wxID_ANY, "0");
                    outA->SetFont(m_fontText);
                    outE->SetFont(m_fontText);
                    outA->SetMinSize(wxSize(64, -1));
                    outE->SetMinSize(wxSize(64, -1));
                    grid->Add(label, 1, wxALIGN_CENTER_VERTICAL | wxEXPAND);
                    grid->Add(outA, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
                    grid->Add(outE, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
                };

            addRow("Light units", lightA, lightE);
            addRow("Heavy units", heavyA, heavyE);
            addRow("Air units", airA, airE);
            addRow("Commanders", cmdA, cmdE);

            box->Add(grid, 1, wxALL | wxEXPAND, kCleanUiMargin);
            return box;
        };

    leftRoot->Add(buildLossGroup(m_statsPanel, "Overall statistics",
        m_lblAllLightA, m_lblAllLightE,
        m_lblAllHeavyA, m_lblAllHeavyE,
        m_lblAllAirA, m_lblAllAirE,
        m_lblAllCmdA, m_lblAllCmdE),
        1, wxALL | wxEXPAND, kCleanUiMargin);

    leftRoot->Add(buildLossGroup(m_statsPanel, "Current level",
        m_lblLvlLightA, m_lblLvlLightE,
        m_lblLvlHeavyA, m_lblLvlHeavyE,
        m_lblLvlAirA, m_lblLvlAirE,
        m_lblLvlCmdA, m_lblLvlCmdE),
        1, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, kCleanUiMargin);

    m_statsPanel->SetSizer(leftRoot);

    // Use the previously empty middle Statistics page for player information.
    // This also makes the clean Statistics screen fill the same working area as
    // the other strategic screens instead of leaving a dead blank column.
    auto* middleRoot = new wxBoxSizer(wxVERTICAL);
    auto* playerBox = new wxStaticBoxSizer(wxVERTICAL, m_midStatsPanel, "Player");

    m_lblPlayerName = new wxStaticText(playerBox->GetStaticBox(), wxID_ANY, "Player - John Alexander");
    m_lblPlayerRank = new wxStaticText(playerBox->GetStaticBox(), wxID_ANY, "Rank: 0");
    m_lblPlayerExp = new wxStaticText(playerBox->GetStaticBox(), wxID_ANY, "Experience: 0");
    m_lblPlayerMaxUnits = new wxStaticText(playerBox->GetStaticBox(), wxID_ANY, "Max units: 0");
    m_lblPlayerMaxCmds = new wxStaticText(playerBox->GetStaticBox(), wxID_ANY, "Max commanders: 0");

    wxStaticText* playerLabels[] = {
        m_lblPlayerName, m_lblPlayerRank, m_lblPlayerExp,
        m_lblPlayerMaxUnits, m_lblPlayerMaxCmds
    };
    for (auto* label : playerLabels)
    {
        label->SetFont(m_fontText);
        playerBox->Add(label, 0, wxLEFT | wxRIGHT | wxTOP, kCleanUiMargin);
    }
    playerBox->AddSpacer(kCleanUiMargin);

    middleRoot->Add(playerBox, 0, wxALL | wxEXPAND, kCleanUiMargin);
    middleRoot->AddStretchSpacer(1);
    m_midStatsPanel->SetSizer(middleRoot);
}

void StrategicLevelFrame::RefreshStatsPage()
{
    if (!m_statsPanel || !m_midStatsPanel)
        return;

    auto setInt = [](wxStaticText* label, int value)
        {
            if (label) label->SetLabel(wxString::Format("%d", value));
        };

    setInt(m_lblAllLightA, m_lossStats.alliance_all.light);
    setInt(m_lblAllLightE, m_lossStats.enemy_all.light);
    setInt(m_lblAllHeavyA, m_lossStats.alliance_all.heavy);
    setInt(m_lblAllHeavyE, m_lossStats.enemy_all.heavy);
    setInt(m_lblAllAirA, m_lossStats.alliance_all.air);
    setInt(m_lblAllAirE, m_lossStats.enemy_all.air);
    setInt(m_lblAllCmdA, m_lossStats.alliance_all.commanders);
    setInt(m_lblAllCmdE, m_lossStats.enemy_all.commanders);

    setInt(m_lblLvlLightA, m_lossStats.alliance_level.light);
    setInt(m_lblLvlLightE, m_lossStats.enemy_level.light);
    setInt(m_lblLvlHeavyA, m_lossStats.alliance_level.heavy);
    setInt(m_lblLvlHeavyE, m_lossStats.enemy_level.heavy);
    setInt(m_lblLvlAirA, m_lossStats.alliance_level.air);
    setInt(m_lblLvlAirE, m_lossStats.enemy_level.air);
    setInt(m_lblLvlCmdA, m_lossStats.alliance_level.commanders);
    setInt(m_lblLvlCmdE, m_lossStats.enemy_level.commanders);

    const CommanderRankRec* rec = FindRankRec(m_player.rank);
    const int maxUnits = rec ? std::clamp(rec->max_units, 0, 32) : 0;
    const int maxCmds = rec ? std::clamp(rec->max_commanders, 0, 14) : 0;
    const int nextExp = FindNextRankExp(m_player.rank);

    if (m_lblPlayerName)
        m_lblPlayerName->SetLabel(wxString::Format("Player - %s", wxString::FromUTF8(m_player.name)));
    if (m_lblPlayerRank)
        m_lblPlayerRank->SetLabel(wxString::Format("Rank: %s", GetRankNameCz(m_player.rank)));
    if (m_lblPlayerExp)
        m_lblPlayerExp->SetLabel(wxString::Format("Experience: %d (%d)", m_player.experience, nextExp));
    if (m_lblPlayerMaxUnits)
        m_lblPlayerMaxUnits->SetLabel(wxString::Format("Max units: %d", maxUnits));
    if (m_lblPlayerMaxCmds)
        m_lblPlayerMaxCmds->SetLabel(wxString::Format("Max commanders: %d", maxCmds));

    m_statsPanel->Layout();
    m_midStatsPanel->Layout();
}

// ---------------- Data loading ----------------

wxString StrategicLevelFrame::FindStrategicStatsPath() const
{
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path base = fs::path(m_level.source_path).parent_path();
    if (base.empty() || !fs::exists(base, ec))
        base = fs::current_path(ec);
    return wxString::FromUTF8((base / "strategic_stats.json").string());
}

wxString StrategicLevelFrame::FindHodnostiDefPath() const
{
    namespace fs = std::filesystem;
    std::error_code ec;

    fs::path base = fs::path(m_level.source_path).parent_path();
    if (base.empty() || !fs::exists(base, ec))
        base = fs::current_path(ec);

    const std::array<fs::path, 6> candidates = {
        base / "HODNOSTI.DEF",
        base / "hodnosti.def",
        base / "DATA" / "HODNOSTI.DEF",
        base / "data" / "HODNOSTI.DEF",
        fs::current_path(ec) / "data" / "HODNOSTI.DEF",
        fs::current_path(ec) / "HODNOSTI.DEF"
    };

    for (const auto& p : candidates)
    {
        if (fs::exists(p, ec) && fs::is_regular_file(p, ec))
            return wxString::FromUTF8(p.string());
    }
    return "";
}

void StrategicLevelFrame::LoadRanksTable()
{
    if (!m_ranks.empty())
        return;

    wxString p = FindHodnostiDefPath();
    if (p.empty())
    {
        // Exact values from the original COMMON.FS/HODNOSTI.DEF.
        // Parameter 3 is the number of battles a *subordinate commander* needs
        // for that commander rank; parameter 4 is John Alexander's strategic
        // experience threshold.  Do not conflate the two progression systems.
        m_ranks = {
            {0,  2,  2,     0,  0},
            {1,  4,  6,     0,  0},
            {2,  9, 10,     0,  2},
            {3, 14, 18,   300,  4},
            {4, 18, 26,  2550,  6},
            {5, 22, 36,  5350,  8},
            {6, 28, 48, 10000, 10},
            {7, 34, 66, 16000, 12},
            {8, 40, 84, 26000, 14},
        };
        return;
    }

    std::ifstream f(p.ToStdString());
    if (!f)
        return;

    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.empty())
        return;

    std::regex re(R"(DefineCommander\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(-?\d+)\s*,\s*(\d+)\s*\))");
    for (auto it = std::sregex_iterator(data.begin(), data.end(), re); it != std::sregex_iterator(); ++it)
    {
        const auto& m = *it;
        if (m.size() < 6)
            continue;

        CommanderRankRec r;
        r.rank = std::stoi(m[1].str());
        r.max_units = std::stoi(m[2].str());
        r.actions_required = std::stoi(m[3].str());
        r.exp_required = std::stoi(m[4].str());
        r.max_commanders = std::stoi(m[5].str());
        m_ranks.push_back(r);
    }

    std::sort(m_ranks.begin(), m_ranks.end(),
        [](const CommanderRankRec& a, const CommanderRankRec& b) { return a.rank < b.rank; });
}

static bool ReadLossBlockFromObj_StrategicLevel(const std::string& obj, StrategicLevelFrame::LossBlock& out)
{
    bool any = false;
    any |= ParseJsonIntField(obj, "light", out.light);
    any |= ParseJsonIntField(obj, "heavy", out.heavy);
    any |= ParseJsonIntField(obj, "air", out.air);
    any |= ParseJsonIntField(obj, "commanders", out.commanders);
    return any;
}

void StrategicLevelFrame::LoadMissionStatsIfPresent()
{
    wxString p = FindStrategicStatsPath();
    std::ifstream f(p.ToStdString());
    if (!f)
        return;

    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.empty())
        return;

    // Flat format: "all_alliance": {...}, "all_enemy": {...}, "level_alliance": {...}, "level_enemy": {...}
    auto extractFlatBlock = [&](const char* key, LossBlock& out) -> bool
        {
            std::regex re(std::string("\"") + key + "\"\\s*:\\s*\\{([^}]*)\\}");
            std::smatch m;
            if (!std::regex_search(data, m, re) || m.size() < 2)
                return false;
            return ReadLossBlockFromObj_StrategicLevel(m[1].str(), out);
        };

    extractFlatBlock("all_alliance",   m_lossStats.alliance_all);
    extractFlatBlock("all_enemy",      m_lossStats.enemy_all);
    extractFlatBlock("level_alliance", m_lossStats.alliance_level);
    extractFlatBlock("level_enemy",    m_lossStats.enemy_level);

    // Also load mission stats counters if present
    ParseJsonIntField(data, "missions_completed",    m_stats.missions_completed);
    ParseJsonIntField(data, "missions_failed",       m_stats.missions_failed);
    ParseJsonIntField(data, "territories_conquered", m_stats.territories_conquered);
    ParseJsonIntField(data, "territories_lost",      m_stats.territories_lost);
    ParseJsonIntField(data, "turns_total",           m_stats.turns_total);
}

// ---------------- Rank helpers ----------------

void StrategicLevelFrame::RecomputePlayerRank()
{
    if (m_ranks.empty())
        LoadRanksTable();

    // HODNOSTI.DEF has two independent progression columns:
    //   actions_required = battles needed by a recruited subordinate commander
    //   exp_required     = strategic XP needed by the player/John Alexander
    // The old implementation incorrectly required BOTH values for John, which
    // left a fresh campaign at rank 0.  In the original data ranks 0..2 all
    // have player XP threshold 0, so John enters the strategic game as Captain
    // (rank 2) and immediately has two commander slots.
    int best = 0;
    for (const auto& r : m_ranks)
    {
        if (m_player.experience >= r.exp_required)
            best = std::max(best, r.rank);
    }
    m_player.rank = best;
}

void StrategicLevelFrame::ApplyCommanderRankPromotions()
{
    if (m_ranks.empty())
        LoadRanksTable();

    std::vector<std::string> promotedSlots;
    bool anyPromotion = false;
    for (auto& commander : m_playerCommanders)
    {
        // Original BIG_MAP.SAV samples show the TOTAL battle thresholds and
        // never let a subordinate reach John's current rank.
        const int promotedRank = spellcross_strategy::CommanderRankForBattles(
            commander.rank, commander.battles_fought, m_player.rank, m_ranks);
        if (promotedRank == commander.rank)
            continue;

        commander.rank = promotedRank;
        anyPromotion = true;
        m_commanderRankByUid[commander.uid] = promotedRank;
        for (auto& slot : m_hierarchySlots)
        {
            if (slot.type == "commander" && slot.commander_uid == commander.uid)
            {
                slot.rank = promotedRank;
                promotedSlots.push_back(slot.id);
            }
        }
    }

    for (const auto& slotId : promotedSlots)
        UpdateCommanderHierarchyLabel(slotId);
    if (anyPromotion)
        m_originalStrategicDirty = true;
}

const StrategicLevelFrame::CommanderRankRec* StrategicLevelFrame::FindRankRec(int rank) const
{
    for (const auto& r : m_ranks)
        if (r.rank == rank)
            return &r;
    return nullptr;
}

int StrategicLevelFrame::FindNextRankExp(int current_rank) const
{
    int nextExp = 0;
    bool found = false;
    for (const auto& r : m_ranks)
    {
        if (r.rank == current_rank) { found = true; continue; }
        if (found && r.rank > current_rank) { nextExp = r.exp_required; break; }
    }
    if (nextExp <= 0)
    {
        for (const auto& r : m_ranks)
            nextExp = std::max(nextExp, r.exp_required);
    }
    return nextExp;
}

wxString StrategicLevelFrame::GetRankNameCz(int rank) const
{
    switch (rank)
    {
    case 0: return "Lieutenant";
    case 1: return "First Lieutenant";
    case 2: return "Captain";
    case 3: return "Major";
    case 4: return "Lieutenant Colonel";
    case 5: return "Colonel";
    case 6: return "Major General";
    case 7: return "Lieutenant General";
    case 8: return "General of the Army";
    default: return wxString::Format("Rank %d", rank);
    }
}

void StrategicLevelFrame::RecordStandaloneMissionStatistics(const LossBlock& allianceLosses,
    const LossBlock& enemyLosses, bool success)
{
    auto add = [](LossBlock& dst, const LossBlock& src)
    {
        dst.light += src.light;
        dst.heavy += src.heavy;
        dst.air += src.air;
        dst.commanders += src.commanders;
    };
    add(m_lossStats.alliance_all, allianceLosses);
    add(m_lossStats.enemy_all, enemyLosses);
    add(m_lossStats.alliance_level, allianceLosses);
    add(m_lossStats.enemy_level, enemyLosses);
    if (success) ++m_stats.missions_completed;
    else ++m_stats.missions_failed;
    SaveMissionStats();
    SaveStrategicState();
}

void StrategicLevelFrame::SaveMissionStats() const
{
    wxString p = FindStrategicStatsPath();
    if (p.empty())
        return;

    std::ofstream f(p.ToStdString());
    if (!f)
        return;

    auto writeLossBlock = [&](const char* prefix, const LossBlock& b)
    {
        f << "  \"" << prefix << "\": "
          << "{\"light\": " << b.light
          << ", \"heavy\": " << b.heavy
          << ", \"air\": " << b.air
          << ", \"commanders\": " << b.commanders << "}";
    };

    f << "{\n";
    writeLossBlock("all_alliance", m_lossStats.alliance_all);     f << ",\n";
    writeLossBlock("all_enemy",    m_lossStats.enemy_all);        f << ",\n";
    writeLossBlock("level_alliance", m_lossStats.alliance_level); f << ",\n";
    writeLossBlock("level_enemy",    m_lossStats.enemy_level);    f << ",\n";
    f << "  \"missions_completed\": " << m_stats.missions_completed << ",\n";
    f << "  \"missions_failed\": " << m_stats.missions_failed << ",\n";
    f << "  \"territories_conquered\": " << m_stats.territories_conquered << ",\n";
    f << "  \"territories_lost\": " << m_stats.territories_lost << ",\n";
    f << "  \"turns_total\": " << m_stats.turns_total << "\n";
    f << "}\n";
}
