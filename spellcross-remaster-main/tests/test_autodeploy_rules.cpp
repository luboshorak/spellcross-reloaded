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

// Pure algorithm regression: no retail media or wxWidgets required.
#include "../source/game_autodeploy.h"
#include <cassert>
#include <vector>

int main()
{
    using spellcross_autodeploy::UnitSlots;
    using spellcross_autodeploy::Assign;
    using spellcross_autodeploy::Enabled;
    using spellcross_autodeploy::SetEnabled;
    assert(!Enabled()); // absent config defaults to classic manual placement
    SetEnabled(true);
    assert(Enabled());
    SetEnabled(false);

    std::vector<int> assignment;
    assert(Assign({{false, {0, 1}}, {false, {0}}}, 2, assignment));
    assert(assignment.size() == 2);
    assert(assignment[0] == 1 && assignment[1] == 0);

    // Air and ground may share one square; two ground troops may not.
    assert(Assign({{false, {0}}, {true, {0}}}, 1, assignment));
    assert(assignment[0] == 0 && assignment[1] == 0);
    assert(!Assign({{false, {0}}, {false, {0}}}, 1, assignment));

    // Failed planning must leave the previous result intact.
    assert(assignment.size() == 2 && assignment[0] == 0);
    assert(!Assign({{false, {}}}, 1, assignment));
    assert(!Assign({{true, {4}}}, 1, assignment));
    assert(!Assign({{false, {0}}}, 0, assignment));

    assert(Assign({}, 0, assignment) && assignment.empty());
    assert(Assign({{true, {2}}, {true, {1, 2}}, {false, {2}}},
                  3, assignment));
    assert(assignment[0] == 2);
    assert(assignment[1] == 1);
    assert(assignment[2] == 2);
}
