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

namespace spellcross_tactical
{
enum class TacticalCursor { Pointer, Move, Select, Attack, AttackGround, AttackAir, ChooseAttack, ChooseAction };

// A regular attack occupies its shooter until the engine finishes all
// attack states, even if the remaining AP already permits another shot.
// Kamikaze uses a special-action state instead of the regular attack state.
// Zero remaining shots on an idle unit is NOT a transient wait condition.
constexpr bool TacticalCursorWaiting(bool global_input_blocked,
    bool selected_attack_running, bool selected_kamikaze_running)
{
    return global_input_blocked || selected_attack_running || selected_kamikaze_running;
}

struct CursorChoices
{
    bool move, select, ground, air, attack, layered_select, stacked;
};

// Separate two valid fire layers from a genuine choice between different
// actions. An unambiguous single target uses the plain retail crosshair;
// layer-specific arrows identify which occupant can be fired upon.
constexpr TacticalCursor ChooseTacticalCursor(CursorChoices c)
{
    const bool fire = c.ground || c.air || c.attack;
    const int types = int(c.move) + int(c.select || c.layered_select) + int(fire);
    if (types > 1 || c.layered_select) return TacticalCursor::ChooseAction;
    if (c.ground && c.air) return TacticalCursor::ChooseAttack;
    if (fire)
    {
        if (c.stacked && c.ground) return TacticalCursor::AttackGround;
        if (c.stacked && c.air) return TacticalCursor::AttackAir;
        return TacticalCursor::Attack;
    }
    if (c.select) return TacticalCursor::Select;
    if (c.move) return TacticalCursor::Move;
    return TacticalCursor::Pointer;
}
}
