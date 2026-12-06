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

#include "../source/strategic_campaign_unlock_rules.h"
#include <cassert>
#include <set>
using namespace spellcross_strategy;

int main()
{
    // Scripted campaign flags are derived from every LEVEL_XX.DEF, not from
    // the current chapter or from a hardcoded list of base-unit IDs.
    const std::set<int> scripted = {0, 1, 2, 3, 5, 10, 11, 12, 18, 19, 20, 21};

    // The same script parser is used for the current chapter and all ten
    // chapters. Commented-out unlocks cannot suppress base unit availability.
    const auto extracted = ParseCampaignUnlockFlags(
        ";SetResearchFlag(29)\n"
        "SetResearchFlag(0) ; SetResearchFlag(25)\n"
        " SetResearchFlag ( 18 )\n");
    assert(extracted == std::set<int>({0, 18}));

    // Both truly unscripted base units are available without research.
    for (const int id : {25, 29})
        assert(IsUnscriptedBaseUnit(false, 0, false, true, scripted.count(id) != 0));

    // Equally Time(0)/Level(0) units introduced in a later chapter are not.
    for (const int id : {0, 1, 2, 3, 5, 10, 18, 21})
        assert(!IsUnscriptedBaseUnit(false, 0, false, true, scripted.count(id) != 0));

    // A NewUnit research dependency, nonzero research duration/level or an
    // incomplete set of campaign scripts must never grant default access.
    assert(!IsUnscriptedBaseUnit(false, 0, true, true, false));
    assert(!IsUnscriptedBaseUnit(true, 0, false, true, false));
    assert(!IsUnscriptedBaseUnit(false, 5, false, true, false));
    assert(!IsUnscriptedBaseUnit(false, 0, false, false, false));
    return 0;
}
