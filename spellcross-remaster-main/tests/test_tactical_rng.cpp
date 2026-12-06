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

#include "../source/tactical_rng.h"
#include <array>
#include <cstdlib>
#include <iostream>

using spellcross_tactical::rng::Roll;
using spellcross_tactical::rng::ScopedSeed;

static void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

int main()
{
    // Exact legacy draw order and modulo, irrespective of the CRT vendor.
    std::srand(197);
    std::array<int, 64> expected{};
    for (auto& value : expected)
        value = std::rand() % 6;
    std::srand(197);
    for (auto value : expected)
        require(Roll(6) == value, "legacy sequence changed");

    // Standardized mt19937 engine output; no library-dependent distribution.
    std::array<int, 4> seeded{};
    {
        ScopedSeed scope(5489);
        for (auto& value : seeded)
            value = Roll(6);
    }
    require(seeded == std::array<int, 4>{2, 0, 2, 5}, "seeded golden sequence changed");
    {
        ScopedSeed scope(5489);
        require(Roll(6) == seeded[0], "first replay draw differs");
        {
            ScopedSeed inner(5489);
            require(Roll(6) == seeded[0], "nested scope not independent");
            require(Roll(0) == 0 && Roll(-1) == 0, "invalid bound");
            require(Roll(6) == seeded[1], "invalid bound consumed RNG");
        }
        for (std::size_t i = 1; i < seeded.size(); ++i)
            require(Roll(6) == seeded[i], "outer seeded sequence not restored");
    }

    // Test override must never perturb the production global RNG.
    std::srand(197);
    const int first = std::rand() % 6;
    const int second = std::rand() % 6;
    std::srand(197);
    require(Roll(6) == first, "legacy first draw");
    {
        ScopedSeed scope(197);
        for (int i = 0; i < 100; ++i)
            require(Roll(6) >= 0, "negative seeded roll");
    }
    require(Roll(6) == second, "seeded scope consumed legacy stream");
}
