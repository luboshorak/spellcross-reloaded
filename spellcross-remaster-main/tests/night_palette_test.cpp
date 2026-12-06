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

#include "../source/night_palette.h"
#include <cstdlib>
#include <cstring>
#include <iostream>

static void check(bool condition)
{
    if (!condition) std::abort();
}

int main()
{
    using namespace spellcross_night;
    Palette source{}, original{}, night{};
    for (int r = 0; r < 256; ++r)
        for (int g = 0; g < 256; ++g)
        {
            for (int b = 0; b < 256; ++b)
            {
                source[b][0] = r;
                source[b][1] = g;
                source[b][2] = b;
            }
            std::memcpy(original, source, sizeof(source));
            check(SelectPalette(source, night, false) == source);
            check(SelectPalette(source, night, true) == night);
            for (int b = 0; b < 256; ++b)
            {
                int expected = r > g ? r : g;
                if (b > expected) expected = b;
                check(night[b][0] == 0 && night[b][1] == expected && night[b][2] == 0);
            }
            check(std::memcmp(source, original, sizeof(source)) == 0);
            check(SelectPalette(source, night, false) == source);
        }
    std::cout << "Night palette: PASS (all 16777216 RGB combinations; day/night/day)\n";
}
