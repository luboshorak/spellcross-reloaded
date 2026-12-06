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

#include "../source/tactical_box_selection.h"

#include <cassert>

int main()
{
    using namespace spellcross_tactical;

	static_assert(BOX_SELECTION_ENABLED_BY_DEFAULT);

    const auto forward = NormalizeSelectionRect(10, 20, 40, 70);
    assert(forward.left == 10 && forward.top == 20);
    assert(forward.right == 40 && forward.bottom == 70);
    assert(forward.Contains(10, 20));
    assert(forward.Contains(40, 70));
    assert(!forward.Contains(41, 70));

    const auto reverse = NormalizeSelectionRect(40, 70, 10, 20);
    assert(reverse.left == forward.left && reverse.top == forward.top);
    assert(reverse.right == forward.right && reverse.bottom == forward.bottom);

    assert(!IsSelectionDrag(100, 100, 105, 105, 6));
    assert(IsSelectionDrag(100, 100, 106, 100, 6));
    assert(IsSelectionDrag(100, 100, 100, 94, 6));
    assert(IsSelectionDrag(100, 100, 100, 100, 0));

    // Windows fullscreen/focus transitions can discard button-up. A stale
    // capture or RMB camera drag must not block subsequent tactical input.
    assert(!HasOrphanedPointerGesture(false, false, false, false));
    assert(!HasOrphanedPointerGesture(true, false, true, false));
    assert(!HasOrphanedPointerGesture(false, true, false, true));
    assert(!HasOrphanedPointerGesture(true, true, true, true));
    assert(HasOrphanedPointerGesture(true, false, false, false));
    assert(HasOrphanedPointerGesture(false, true, false, false));
    assert(HasOrphanedPointerGesture(true, true, false, true));
    assert(HasOrphanedPointerGesture(true, true, true, false));
}
