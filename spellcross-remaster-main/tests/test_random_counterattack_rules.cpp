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

// Retail random Other Side counterattack rule regression (no wxWidgets).
#include "../source/strategic_random_attack_rules.h"
#include <cassert>
#include <climits>
#include <cstdint>
#include <set>
#include <vector>

using namespace spellcross_strategy;

int main()
{
    // LEVEL_06 frequency (20,6): increasing conditional probability.
    const std::vector<int> chance = {0,0,0,0,0,0,0,0,20,40,60,80,100};
    for (int elapsed = 0; elapsed < static_cast<int>(chance.size()); ++elapsed)
        assert(RandomCounterAttackChance(1 + elapsed, 1, 20, 6) == chance[elapsed]);
    assert(!RandomCounterAttackRoll(9, 1, 20, 6, 20));
    assert(RandomCounterAttackRoll(9, 1, 20, 6, 19));
    assert(!RandomCounterAttackRoll(9, 1, 20, 6, -1));
    assert(!RandomCounterAttackRoll(9, 1, 20, 6, 100));
    assert(RandomCounterAttackChance(INT_MAX, 0, 20, 6) == 100);
    assert(RandomCounterAttackChance(10, 1, 0, 6) == 0);
    assert(RandomCounterAttackChance(10, 1, 20, -1) == 0);
    assert(RandomCounterAttackChance(5, 20, 20, 6) == 0);

    // Two owned sectors (1 and 3) touch enemy sector 2 in the same
    // retail CLK; both qualify, including the initial command foothold.
    const std::vector<uint8_t> clk = {
          1,   1, 130,
          1,   3,   2,
          0,   3,   2
    };
    const auto front = FindCounterAttackFrontier(clk, 3, 3, {1, 3});
    assert((front.player_targets == std::vector<int>{1, 3}));
    assert((front.enemy_sources == std::vector<int>{2}));
    assert((front.borders == std::vector<std::pair<int,int>>{{1,2}, {3,2}}));
    const auto lost = FindCounterAttackFrontier(clk, 3, 3, {1});
    assert((lost.player_targets == std::vector<int>{1}));
    assert((lost.enemy_sources == std::vector<int>{2, 3}));
    assert(FindCounterAttackFrontier(clk, 2, 3, {1, 3}).borders.empty());
    assert(FindCounterAttackFrontier(clk, 3, 3, {}).borders.empty());

    // Randomised force stays inside AttackFlags[0..1], picks valid
    // AttackUnits and at most one AttackSpecialUnits.
    auto zero = [](int) { return 0; };
    auto high = [](int bound) { return bound - 1; };
    const std::vector<int> units{39, 40, 47};
    const std::vector<int> special{59, 68};
    const std::vector<int> flags{18, 24, 6, 10, 20, 6};
    const auto lowForce = BuildRandomCounterAttackForce(units, special, flags, zero);
    const auto highForce = BuildRandomCounterAttackForce(units, special, flags, high);
    assert(lowForce.size() == 18);
    assert(highForce.size() == 24);
    assert(lowForce[0] == 59);
    assert(std::set<int>(highForce.begin(), highForce.end()) == std::set<int>{47});
    assert(BuildRandomCounterAttackForce({}, special, flags, zero).empty());
    assert(BuildRandomCounterAttackForce(units, special, {}, zero).empty());
    return 0;
}
