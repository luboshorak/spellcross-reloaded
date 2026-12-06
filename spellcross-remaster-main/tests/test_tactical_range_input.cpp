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

#include "../source/tactical_range_input.h"
#include <cassert>
int main()
{
    using namespace spellcross_tactical;
    using R = TemporaryRangeMode;
    static_assert(NextPersistentRangeMode(0) == 1, "Normal to move");
    static_assert(NextPersistentRangeMode(1) == 2, "Move to attack");
    static_assert(NextPersistentRangeMode(2) == 0, "Attack to normal");
    static_assert(NextPersistentRangeMode(NextPersistentRangeMode(
        NextPersistentRangeMode(0))) == 0, "Full cycle");
    assert(RequestedRangeMode(false, false, false, false) == R::None);
    assert(RequestedRangeMode(true, false, false, false) == R::Move);
    assert(RequestedRangeMode(false, true, false, false) == R::Move);
    assert(RequestedRangeMode(false, false, true, false) == R::Attack);
    assert(RequestedRangeMode(false, true, true, false) == R::Attack);
    assert(RequestedRangeMode(true, false, true, false) == R::Move);
    assert(RequestedRangeMode(true, true, true, false) == R::Move);
    assert(RequestedRangeMode(false, false, true, false) == R::Attack);
    assert(RequestedRangeMode(false, false, false, false) == R::None);
    assert(RequestedRangeMode(true, true, true, true) == R::None);
    return 0;
}
