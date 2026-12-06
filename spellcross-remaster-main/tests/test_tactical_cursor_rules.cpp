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

#include "../source/tactical_cursor_rules.h"
using namespace spellcross_tactical;
static_assert(ChooseTacticalCursor({0,0,0,0,0,0,0}) == TacticalCursor::Pointer);
static_assert(ChooseTacticalCursor({1,0,0,0,0,0,0}) == TacticalCursor::Move);
static_assert(ChooseTacticalCursor({0,1,0,0,0,0,0}) == TacticalCursor::Select);
static_assert(ChooseTacticalCursor({0,0,1,0,0,0,0}) == TacticalCursor::Attack);
static_assert(ChooseTacticalCursor({0,0,0,1,0,0,0}) == TacticalCursor::Attack);
static_assert(ChooseTacticalCursor({0,0,0,0,1,0,0}) == TacticalCursor::Attack);
static_assert(ChooseTacticalCursor({0,0,1,0,0,0,1}) == TacticalCursor::AttackGround);
static_assert(ChooseTacticalCursor({0,0,0,1,0,0,1}) == TacticalCursor::AttackAir);
static_assert(ChooseTacticalCursor({0,0,1,1,0,0,1}) == TacticalCursor::ChooseAttack);
static_assert(ChooseTacticalCursor({1,0,1,0,0,0,0}) == TacticalCursor::ChooseAction);
static_assert(ChooseTacticalCursor({0,1,0,1,0,0,1}) == TacticalCursor::ChooseAction);
static_assert(ChooseTacticalCursor({0,0,0,0,0,1,1}) == TacticalCursor::ChooseAction);
static_assert(ChooseTacticalCursor({1,0,1,1,0,0,1}) == TacticalCursor::ChooseAction);
// A normal player attack and a special kamikaze attack independently
// require WAIT; an idle shooter after its last shot must not get stuck.
static_assert(!TacticalCursorWaiting(false, false, false));
static_assert(TacticalCursorWaiting(true, false, false));
static_assert(TacticalCursorWaiting(false, true, false));
static_assert(TacticalCursorWaiting(false, false, true));
static_assert(TacticalCursorWaiting(true, true, false));
static_assert(!TacticalCursorWaiting(false, false, false)); // attack completed
int main() { return 0; }
