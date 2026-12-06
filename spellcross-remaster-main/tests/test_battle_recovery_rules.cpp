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

#include "../source/strategic_battle_recovery_rules.h"
#include <cassert>

int main()
{
    using spellcross_strategy::RecoveredStrategicHealth;
    // #155: wounded survivors recover; the dead still require recruits.
    assert(RecoveredStrategicHealth(60, 40, 100, 0, false, true) == 100);
    assert(RecoveredStrategicHealth(60, 20, 100, 0, false, true) == 80);
    assert(RecoveredStrategicHealth(60, 20, 100, 0, false, false) == 60);
    assert(RecoveredStrategicHealth(9, 1, 10, 0, false, true) == 100);
    assert(RecoveredStrategicHealth(0, 100, 100, 0, false, true) == 100);
    assert(RecoveredStrategicHealth(1, 0, 1, 250, true, true) == 75);
    assert(RecoveredStrategicHealth(1, 0, 1, 250, true, false) == 75);
    return 0;
}
