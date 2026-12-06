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

#pragma once

namespace spellcross_tactical::movement
{
enum class Mode : int { Normal = 0, Fast = 1, Jump = 2 };
constexpr Mode FromConfig(long value)
{
    return value == 0 ? Mode::Normal : value == 1 ? Mode::Fast : Mode::Jump;
}

// EN SPELCROS.EXE 0x9DD4D..0x9DD64: normal step 2, fast step 4.
// Normalize the retail sub-tile coordinate to 16 phase units. The SR
// 30 ms animation clock is not a calibrated DOS wall-clock measurement.
inline constexpr int TilePhase = 16;
constexpr int Advance(int phase, Mode mode)
{
    const int increment = mode == Mode::Normal ? 2 : mode == Mode::Fast ? 4 : TilePhase;
    const int next = phase + increment;
    return next >= TilePhase ? TilePhase : next;
}
constexpr bool ShouldInterpolate(Mode mode, bool tactical, bool source_visible,
                                 bool destination_visible)
{
    return tactical && mode != Mode::Jump && source_visible && destination_visible;
}
constexpr int Offset(int displacement, int phase)
{
    return displacement * phase / TilePhase;
}

// Native FormMapOptions panel coordinates, shared by paint and hit tests.
inline constexpr int OptionWidth = 82;
constexpr int OptionColumnX(bool enemy) { return enemy ? 102 : 16; }
constexpr int OptionRowY(int row) { return 53 + row * 16; }
struct OptionHit { bool valid; bool enemy; Mode mode; };
constexpr OptionHit OptionAt(int x, int y)
{
    for (int side = 0; side < 2; ++side)
        for (int row = 0; row < 3; ++row)
            if (x >= OptionColumnX(side != 0) && x < OptionColumnX(side != 0) + OptionWidth &&
                y >= OptionRowY(row) && y < OptionRowY(row) + 16)
                return {true, side != 0, FromConfig(row)};
    return {false, false, Mode::Jump};
}

struct Preferences { Mode alliance = Mode::Jump; Mode other_side = Mode::Jump; };
inline Preferences& MutablePreferences()
{
    static Preferences value;
    return value;
}
inline Mode Current(bool enemy)
{
    return enemy ? MutablePreferences().other_side : MutablePreferences().alliance;
}
inline void Set(bool enemy, Mode mode)
{
    (enemy ? MutablePreferences().other_side : MutablePreferences().alliance) = mode;
}
}
