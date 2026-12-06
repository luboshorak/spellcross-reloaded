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

#include "../source/strategic_generated_spawn_rules.h"
#include <cassert>
#include <vector>

struct Pos { int x; int y; };
int main()
{
    auto valid = [](const Pos& p) { return p.x >= 0 && p.y >= 0; };
    const std::vector<Pos> enemy{{3,29},{3,39},{5,45},{3,51}};
    const std::vector<Pos> north{{10,9},{20,8}};
    // M08_04 has player deployment on the right/bottom; enemies are L5 left.
    auto chosen = spellcross_strategy::ChooseGeneratedEnemySeeds(enemy,north,valid);
    assert(chosen.size() == enemy.size());
    assert(chosen[0].x == 3 && chosen[0].y == 29);
    auto fall = spellcross_strategy::ChooseGeneratedEnemySeeds(
        std::vector<Pos>{{-1,-1}},north,valid);
    assert(fall.size() == north.size());
    auto none = spellcross_strategy::ChooseGeneratedEnemySeeds(
        std::vector<Pos>{}, std::vector<Pos>{}, valid);
    assert(none.empty());
    return 0;
}
