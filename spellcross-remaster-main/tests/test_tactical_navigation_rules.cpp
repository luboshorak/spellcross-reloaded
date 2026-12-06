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

#include "../source/tactical_navigation_rules.h"
#include <cassert>
int main()
{
    using namespace spellcross_tactical;
    // Normal unit targeting requires BOTH current side-wide contact
    // and current unit visibility, including for previously seen enemies.
    assert(CanTargetVisibleOpponent(false, false, 2, 2));
    assert(!CanTargetVisibleOpponent(false, false, 0, 0));
    assert(!CanTargetVisibleOpponent(false, false, 1, 1));
    assert(CanTargetVisibleOpponent(false, false, 2, 1));
    // Stationary contacts remain targetable on dark explored terrain.
    // Reconciliation expires them without erasing research history.
    assert(ReconciledEnemyContact(true, false) == 1);
    assert(ReconciledEnemyContact(false, false) == 0);
    assert(ReconciledEnemyContact(false, true) == 2);
    assert(!IsNewEnemyContact(2));
    assert(IsNewEnemyContact(1));
    assert(IsNewEnemyContact(0));
    assert(InterruptPlayerMovementOnContact(true, false, false, true));
    assert(!InterruptPlayerMovementOnContact(true, false, false, false));
    assert(!InterruptPlayerMovementOnContact(true, true, false, true));
    assert(!InterruptPlayerMovementOnContact(true, false, true, true));
    assert(!InterruptPlayerMovementOnContact(false, false, false, true));
    assert(!CanTargetVisibleOpponent(false, false, 2, 0));
    assert(!CanTargetVisibleOpponent(false, false, 1, 2));
    assert(!CanTargetVisibleOpponent(false, false, 0, 2));
    assert(!CanTargetVisibleOpponent(false, true, 2, 2));
    assert(CanTargetVisibleOpponent(true, false, 0, 0));
    assert(!CanTargetVisibleOpponent(true, true, 2, 2));

    // Original identity must not depend on percentage of grey PLA00 tiles.
    assert(IsOriginalMissionMapStem("M06_06"));
    assert(IsOriginalMissionMapStem("M06_12"));
    assert(IsOriginalMissionMapStem("M06_13"));
    assert(IsOriginalMissionMapStem("M09_13"));
    assert(IsOriginalMissionMapStem("M10_03X"));
    assert(IsOriginalMissionMapStem("m04_03"));
    assert(!IsOriginalMissionMapStem("SNOW"));
    assert(!IsOriginalMissionMapStem("M00_00"));
    assert(!IsOriginalMissionMapStem("MY_CUSTOM"));
    // Confirmed original LE traversal mask at 0x74852, repeated by class.
    assert(!IsWithinRetailNavigationEnvelope(1,78,56,104,true));
    assert(IsWithinRetailNavigationEnvelope(2,78,56,104,true));
    assert(IsWithinRetailNavigationEnvelope(52,85,56,104,true));
    assert(!IsWithinRetailNavigationEnvelope(53,78,56,104,true));
    assert(!IsWithinRetailNavigationEnvelope(0,78,56,104,true));
    // Original tile flags mark first 8 and last 14 rows as forbidden.
    assert(!IsWithinRetailNavigationEnvelope(20,0,56,104,true));
    assert(!IsWithinRetailNavigationEnvelope(20,7,56,104,true));
    assert(IsWithinRetailNavigationEnvelope(20,8,56,104,true));
    assert(IsWithinRetailNavigationEnvelope(20,89,56,104,true));
    assert(!IsWithinRetailNavigationEnvelope(20,90,56,104,true));
    assert(!IsWithinRetailNavigationEnvelope(20,103,56,104,true));
    assert(!IsWithinRetailNavigationEnvelope(20,104,56,104,true));
    // Authored START/ESCAPE sites on x=1 or near right edge are handled
    // by SpellMap's explicit scenario overrides; new maps are unrestricted.
    assert(!IsWithinRetailNavigationEnvelope(97,25,100,84,true));
    assert(IsWithinRetailNavigationEnvelope(96,25,100,84,true));
    assert(IsWithinRetailNavigationEnvelope(0,0,56,104,false));

    // Original 0x7c9b8 zero-random hit-projection curve.
    assert(OriginalEstimatedHitChance(0,9) == 0);
    assert(OriginalEstimatedHitChance(10,10) == 16);
    assert(OriginalEstimatedHitChance(11,10) == 16);
    assert(OriginalEstimatedHitChance(24,10) == 100);
    assert(OriginalEstimatedHitChance(25,10) == 100);
    assert(OriginalEstimatedHitChance(9,10) == 16);
    assert(OriginalEstimatedHitChance(0,25) == 0);
    assert(OriginalEstimatedHitChance(1,12) == 1);
    assert(OriginalEstimatedHitChance(1,11) == 0);

    // 0x9c867: air-vs-ground ratios, zero-denominator 1e6 sentinel,
    // and strict > tie-break to preference 2.
    TacticalGroupFormEffect e{};
    assert(OriginalFormPreference(e) == 2);
    e.airUnits = 1;
    assert(OriginalFormPreference(e) == 1);
    e.groundUnits = 1;
    assert(OriginalFormPreference(e) == 2);
    e.airAttack = 70; e.airRetaliation = 20;
    e.groundAttack = 90; e.groundRetaliation = 50;
    assert(OriginalFormPreference(e) == 1); // 3.5 > 1.8
    e.airAttack = 20;
    assert(OriginalFormPreference(e) == 2); // 1.0 < 1.8
    e.airAttack = 0; e.airRetaliation = 0; e.groundAttack = 0;
    e.groundRetaliation = 0;
    assert(OriginalFormPreference(e) == 2);
    assert(OriginalMagotarAction(47,1) == MagotarDecision::TakeOff);
    assert(OriginalMagotarAction(47,2) == MagotarDecision::None);
    assert(OriginalMagotarAction(48,2) == MagotarDecision::Land);
    assert(OriginalMagotarAction(48,1) == MagotarDecision::None);
    assert(OriginalMagotarAction(7,1) == MagotarDecision::None);
    assert(OriginalMagotarAction(8,2) == MagotarDecision::None);
    // Veto a morph if its projected combat score would reverse the decision.
    assert(NonOscillatingMagotarAction(48,2,2) == MagotarDecision::Land);
    assert(NonOscillatingMagotarAction(47,1,1) == MagotarDecision::TakeOff);
    assert(NonOscillatingMagotarAction(48,2,1) == MagotarDecision::None);
    assert(NonOscillatingMagotarAction(47,1,2) == MagotarDecision::None);
    assert(NonOscillatingMagotarAction(48,1,2) == MagotarDecision::None);
    assert(NonOscillatingMagotarAction(47,2,1) == MagotarDecision::None);
    assert(NonOscillatingMagotarAction(8,2,2) == MagotarDecision::None);

    // RETREAT/JOIN and pure movement cannot land even with an excellent
    // ground combat recommendation. Takeoff needs no visible opponent.
    for (unsigned order : {6u, 7u, 8u})
    {
        for (bool contact : {false, true})
        {
            const auto travel = AIFlightPolicyForOrder(order, contact);
            assert(travel == AIFlightPolicy::Travel);
            assert(AIFlightAction(7, travel, 2, 1) == MagotarDecision::TakeOff);
            assert(AIFlightAction(8, travel, 2, 2) == MagotarDecision::None);
            assert(AIAllowOffensiveSpecial(order) == (order == 6));
        }
    }
    for (unsigned order : {1u, 10u, 11u, 14u})
    {
        assert(AIFlightPolicyForOrder(order, false) == AIFlightPolicy::Travel);
        assert(AIFlightPolicyForOrder(order, true) == AIFlightPolicy::Combat);
        assert(AIFlightAction(8, AIFlightPolicyForOrder(order, true), 2, 2) == MagotarDecision::Land);
        assert(AIAllowOffensiveSpecial(order));
    }
    for (unsigned order : {0u, 2u, 3u, 4u, 5u, 9u, 12u})
    {
        assert(AIFlightPolicyForOrder(order, true) == AIFlightPolicy::Combat);
        assert(AIAllowOffensiveSpecial(order));
    }
    assert(AIFlightAction(8, AIFlightPolicy::Combat, 2, 1) == MagotarDecision::None);
    assert(AIFlightAction(7, AIFlightPolicy::Combat, 1, 1) == MagotarDecision::TakeOff);
    assert(AIFlightAction(8, AIFlightPolicy::Disabled, 2, 2) == MagotarDecision::None);
    assert(AIFlightPolicyForOrder(13, true) == AIFlightPolicy::Disabled);
    assert(!AIAllowOffensiveSpecial(13));
    // Other actions cannot accidentally be treated as aircraft morphs.
    for (unsigned action : {1u, 2u, 3u, 4u, 5u, 6u, 9u, 11u, 12u, 13u, 14u, 15u, 16u, 17u})
    {
        assert(AIFlightAction(action, AIFlightPolicy::Travel) == MagotarDecision::None);
        assert(AIFlightAction(action, AIFlightPolicy::Combat, 2, 2) == MagotarDecision::None);
    }
}
