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

#include "../source/pnm_frame_rules.h"
#include <cstdlib>
#include <iostream>

static void check(bool condition)
{
    if (!condition) std::abort();
}

int main()
{
    using namespace pnm_frame_rules;
    int sprite = 42;
    std::vector<int*> frames(5, &sprite);
    check(limit(8, frames.size()) == 5);
    check(limit(-1, frames.size()) == 5);
    check(limit(3, frames.size()) == 3);
    check(limit(0, frames.size()) == 1);
    check(limit(8, 0) == 0);
    check(normalize(-1, 5) == 0);
    check(normalize(5, 5) == 0);
    check(normalize(2, 5) == 2);
    check(advance(4, 5) == 0);
    check(advance(1, 5) == 2);
    check(advance(5, 5) == 0);
    check(advance(-1, 5) == 0);
    check(advance(0, 0) == 0);
    check(advance(0, 1) == 0);
    check(get(frames, -1) == nullptr);
    check(get(frames, 5) == nullptr);
    check(get(frames, 4) == &sprite);
    check(get(std::vector<int*>{}, 0) == nullptr);
    frames[2] = nullptr;
    check(get(frames, 2) == nullptr);
    frames[2] = &sprite;
    for (int declared = -1; declared <= 255; ++declared)
    {
        const int count = limit(declared, frames.size());
        for (int start = -1; start <= 255; ++start)
        {
            int index = normalize(start, count);
            for (int tick = 0; tick < 20; ++tick)
            {
                check(index >= 0 && index < count);
                check(get(frames, index) == &sprite);
                index = advance(index, count);
            }
        }
    }
    std::cout << "PNM frame regression: PASS\n";
}
