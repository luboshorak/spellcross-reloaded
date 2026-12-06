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

#pragma once

#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace spellcross_strategy
{
// Read SetResearchFlag(N) commands, ignoring comments in LEVEL_XX.DEF.
// A commented-out unlock must not count as an actual campaign unlock.
inline std::set<int> ParseCampaignUnlockFlags(const std::string& script)
{
    static const std::regex re(R"(SetResearchFlag\s*\(\s*(\d+)\s*\))");
    std::set<int> flags;
    std::istringstream input(script);
    std::string line;
    while (std::getline(input, line))
    {
        const size_t comment = line.find(';');
        if (comment != std::string::npos) line.erase(comment);
        for (auto it = std::sregex_iterator(line.begin(), line.end(), re);
            it != std::sregex_iterator(); ++it)
            flags.insert(std::stoi((*it)[1].str()));
    }
    return flags;
}

// A retail RESEARCH.DEF UnitType record with Time(0), Level(0) and no
// prerequisites is a starting unit ONLY when no retail campaign chapter
// introduces that type later with SetResearchFlag(type).
//
// Requiring the complete chapter inventory is important: missing script
// files must not accidentally make advanced equipment available early.
inline bool IsUnscriptedBaseUnit(
    bool researchable,
    int researchLevel,
    bool hasPrerequisites,
    bool campaignScriptsComplete,
    bool hasScriptedUnlock)
{
    return campaignScriptsComplete
        && !researchable
        && researchLevel == 0
        && !hasPrerequisites
        && !hasScriptedUnlock;
}
} // namespace spellcross_strategy
