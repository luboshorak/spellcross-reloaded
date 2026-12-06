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

#include "../source/strategic_buy_variant_rules.h"
#include <cassert>
#include <initializer_list>

int main()
{
    using spellcross_strategy::IsStrategicPurchasableUnitType;

    // Standard retail Alliance units, including distinct upgrade/research
    // vehicles that only look similar, remain available.
    for (int id : { 0, 1, 6, 7, 10, 12, 13, 15, 16, 17, 21, 24,
                    29, 30, 31, 32, 34, 36 })
        assert(IsStrategicPurchasableUnitType(id));

    // Every alternate state in the Alliance transform pairs is hidden.
    assert(!IsStrategicPurchasableUnitType(8));  // flying mobile infantry
    assert(!IsStrategicPurchasableUnitType(35)); // folded UDES turret
    assert(!IsStrategicPurchasableUnitType(73)); // fortified Destructor

    // Enemy Magotar (47/48), Renegades, convoy and scripted bosses never
    // appear in player shop even if raw unit data has a nonzero cost.
    for (int id : { -1, 37, 47, 48, 73, 74, 75, 79, 80, 86 })
        assert(!IsStrategicPurchasableUnitType(id));

    // Exhaustively verify original JEDNOTKY.DEF: 0..36 except the
    // airborne/folded tactical forms. Higher original IDs are scenarios,
    // enemy actors or tactical alternate forms.
    for (int id = 0; id < 87; ++id)
        assert(IsStrategicPurchasableUnitType(id) ==
               (id <= 36 && id != 8 && id != 35));

    // The map editor can create new mod-specific Alliance units. These are
    // vetted through the normal research/price/category rules, not hardcoded
    // as enemies merely because their type ID exceeds the retail range.
    assert(IsStrategicPurchasableUnitType(87));
    assert(IsStrategicPurchasableUnitType(100));
    assert(IsStrategicPurchasableUnitType(256));
}
