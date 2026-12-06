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

#include "../source/tactical_movement_presentation.h"
#include <cassert>
#include <initializer_list>
using namespace spellcross_tactical::movement;
int main()
{
    assert(Current(false) == Mode::Jump && Current(true) == Mode::Jump);
    Set(false, Mode::Normal); Set(true, Mode::Fast);
    assert(Current(false) == Mode::Normal && Current(true) == Mode::Fast);
    for (bool enemy : {false, true})
        for (int row = 0; row < 3; ++row)
        {
            const auto hit = OptionAt(OptionColumnX(enemy) + 41, OptionRowY(row) + 8);
            assert(hit.valid && hit.enemy == enemy && hit.mode == FromConfig(row));
        }
    assert(!OptionAt(99, 60).valid);
    assert(!OptionAt(10, 60).valid);
    assert(!OptionAt(16, 52).valid);
    assert(!OptionAt(16, 101).valid);
    assert(!OptionAt(200, 80).valid);
    assert(FromConfig(-1) == Mode::Jump && FromConfig(999) == Mode::Jump);
    assert(FromConfig(0) == Mode::Normal && FromConfig(1) == Mode::Fast && FromConfig(2) == Mode::Jump);
    for (auto mode : {Mode::Normal, Mode::Fast, Mode::Jump})
    {
        int phase = 0, ticks = 0;
        while (phase < TilePhase)
        {
            phase = Advance(phase, mode); ++ticks;
            assert(phase <= TilePhase);
            assert(Offset(80, phase) == -Offset(-80, phase));
        }
        assert(ticks == (mode == Mode::Normal ? 8 : mode == Mode::Fast ? 4 : 1));
        assert(Offset(80, phase) == 80 && Offset(-42, phase) == -42);
    }
    assert(ShouldInterpolate(Mode::Normal, true, true, true));
    assert(ShouldInterpolate(Mode::Fast, true, true, true));
    assert(!ShouldInterpolate(Mode::Jump, true, true, true));
    assert(!ShouldInterpolate(Mode::Normal, true, false, true));
    assert(!ShouldInterpolate(Mode::Normal, true, true, false));
    assert(!ShouldInterpolate(Mode::Normal, false, true, true));
}
