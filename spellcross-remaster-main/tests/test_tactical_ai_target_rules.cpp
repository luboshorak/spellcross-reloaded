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

#include "../source/tactical_ai_target_rules.h"
#include <cassert>
#include <cmath>
using namespace spellcross_tactical::retail_target;
int main()
{
    EffectInput e;
    assert(WeaponEffect(e) == -100);
    e.attack = 10; e.defence = 10;
    assert(WeaponEffect(e) == 16);
    e.difficulty_adjustment = -5; assert(WeaponEffect(e) == 11);
    e.fire_bonus = true; assert(WeaponEffect(e) == 21);
    e.difficulty_adjustment = 5; assert(WeaponEffect(e) == 31);
    e.attack = 1; e.defence = 30; e.fire_bonus = false;
    e.difficulty_adjustment = 5; assert(WeaponEffect(e) == 6); // before clamp
    e.difficulty_adjustment = 0; assert(WeaponEffect(e) == 4);
    e.attack = 30; assert(WeaponEffect(e) == 16);
    e.disabled = true; assert(WeaponEffect(e) == 0);
    e.disabled = false; e.ap_draining = true;
    e.target_next_ap = 20; e.target_ap_per_shot = 21; assert(WeaponEffect(e) == -100);
    e.target_ap_per_shot = 20; assert(WeaponEffect(e) == 10);
    assert(HealthFactor(10, 5, 0, 0) == 0.5f);
    assert(HealthFactor(10, 6, 0, 0) == 1.0f);
    assert(HealthFactor(10, 2, 1, 0) == 0.2f); // 60% of 1 truncates to zero
    assert(HealthFactor(10, 2, 5, 0) == 0.5f);
    assert(HealthFactor(10, 1, 0, 0) == 0.2f);
    for (int d = 0; d < 1000; ++d) assert(HealthFactor(1, 1, 0, d) == 1.0f);
    TargetInput t;
    t.type = 10; t.counterattack = 10; t.defence = 10;
    assert(TargetScore(16, t) == 16);
    t.healing = true; assert(TargetScore(16, t) == 32);
    t.special_slot = true; t.commander = true; assert(TargetScore(16, t) == 128);
    t.type = 30; assert(TargetScore(16, t) == 128); // both other flags ignored
    t.nominal = 10; t.active = 2; t.wounded = 0;
    assert(TargetScore(16, t) == 128); // Radar ignores strength
    t.type = 31; assert(TargetScore(16, t) == 128);
    t.type = 71; assert(TargetScore(16, t) == 25); // 25.6 -> 25, not 26
    t.type = 10; t.special_slot = false; t.commander = false;
    assert(TargetScore(16, t) == 6); // 16 * .2 * 2
    t.counterattack = 0; assert(TargetScore(16, t) == 1); // no return fire
    assert(TargetScore(-100, t) == 0);
    assert(TargetScore(0, t) == 0);
    // Regression: a badly weakened, healing company which cannot threaten
    // this shooter must not automatically beat a healthy fighting company.
    TargetInput weak; weak.type = 3; weak.nominal = 17; weak.active = 2;
    weak.wounded = 3; weak.defence = 6; weak.healing = true;
    TargetInput strong; strong.type = 11; strong.counterattack = 18; strong.defence = 16;
    assert(TargetScore(40, weak) == 3);
    assert(TargetScore(16, strong) == 32);
    assert(BetterCandidate(TargetScore(16, strong), 2, TargetScore(40, weak), 1));
    assert(!BetterCandidate(0, 0, 0, 1));
    assert(BetterCandidate(20, 1, 20, 2));
    assert(!BetterCandidate(20, 2, 20, 1));
    // Degenerate custom data is finite and nonnegative; all retail types
    // have strictly positive defence in the EN JEDNOTKY.DEF table.
    t.defence = 0; t.counterattack = 10;
    assert(TargetScore(16, t) > 0);
}
