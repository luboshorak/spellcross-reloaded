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

#include "../source/strategic_unit_timer_rules.h"
#include <cassert>
using namespace spellcross_strategy;

int main()
{
    int pending[3] = {-1, -1, -1};
    assert(CanStartExclusiveUnitOperation(0, 0, pending));

    // Newly purchased unit: two end-turns, never one.
    int remaining = 2;
    assert(!CanStartExclusiveUnitOperation(remaining, 0, pending));
    assert(!CanQueueTechUpgrade(remaining, 0, pending, 0));
    remaining = AdvanceUnitCooldown(remaining);
    assert(remaining == 1);
    remaining = AdvanceUnitCooldown(remaining);
    assert(remaining == 0);

    // Independent upgrade categories may be queued during an upgrade lockout.
    pending[0] = 10; // Engine, two turns.
    remaining = ExtendUnitCooldown(0, 2);
    assert(CanQueueTechUpgrade(remaining, 0, pending, 1));
    assert(CanQueueTechUpgrade(remaining, 0, pending, 2));
    assert(!CanQueueTechUpgrade(remaining, 0, pending, 0));
    pending[1] = 11; // Weapon, four turns.
    remaining = ExtendUnitCooldown(remaining, 4);
    assert(remaining == 4);
    assert(!CanStartExclusiveUnitOperation(remaining, 0, pending));

    // Both installed upgrades finish at the one shared deadline.
    for (int n = 3; n >= 0; --n)
    {
        remaining = AdvanceUnitCooldown(remaining);
        assert(remaining == n);
    }
    pending[0] = pending[1] = -1;
    assert(CanStartExclusiveUnitOperation(remaining, 0, pending));

    // A rearm/recruit order excludes all additional upgrades.
    assert(!CanQueueTechUpgrade(2, 1, pending, 2));
    assert(!CanQueueTechUpgrade(2, 3, pending, 2));
    assert(CanQueueTechUpgrade(0, 0, pending, 2));
    return 0;
}
