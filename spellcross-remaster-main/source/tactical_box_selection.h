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

#include <algorithm>
#include <cstdlib>

namespace spellcross_tactical
{
	inline constexpr bool BOX_SELECTION_ENABLED_BY_DEFAULT = true;

    struct SelectionRect
    {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;

        bool Contains(int x, int y) const
        {
            return x >= left && x <= right && y >= top && y <= bottom;
        }
    };

    inline SelectionRect NormalizeSelectionRect(int x1, int y1, int x2, int y2)
    {
        return {
            (std::min)(x1, x2),
            (std::min)(y1, y2),
            (std::max)(x1, x2),
            (std::max)(y1, y2)
        };
    }

    inline bool IsSelectionDrag(int x1, int y1, int x2, int y2, int threshold)
    {
        threshold = (std::max)(0, threshold);
        return std::abs(x2 - x1) >= threshold || std::abs(y2 - y1) >= threshold;
    }

    // A missing mouse-up event can leave a fullscreen drag or selection
    // latched even though the physical mouse button is no longer pressed.
    inline bool HasOrphanedPointerGesture(bool box_pending, bool right_press_active,
        bool left_button_down, bool right_button_down)
    {
        return (box_pending && !left_button_down) ||
            (right_press_active && !right_button_down);
    }
}
