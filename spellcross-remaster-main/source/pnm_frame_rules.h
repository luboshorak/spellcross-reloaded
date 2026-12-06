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

#include <cstddef>
#include <limits>
#include <vector>

// DTA animation metadata can disagree with the actual PNM frame count.
namespace pnm_frame_rules
{
    inline int limit(int declared, std::size_t available)
    {
        const auto max_int = static_cast<std::size_t>((std::numeric_limits<int>::max)());
        const int count = static_cast<int>(available > max_int ? max_int : available);
        // A zero limit previously held the animation on frame zero.
        if (count == 0)
            return 0;
        if (declared < 0 || declared > count)
            return count;
        return declared == 0 ? 1 : declared;
    }

    inline int normalize(int index, int count)
    {
        return index >= 0 && index < count ? index : 0;
    }

    inline int advance(int index, int count)
    {
        return index >= 0 && count > 0 && index < count - 1 ? index + 1 : 0;
    }

    template<class T>
    T* get(const std::vector<T*>& frames, int index)
    {
        return index >= 0 && static_cast<std::size_t>(index) < frames.size()
            ? frames[static_cast<std::size_t>(index)] : nullptr;
    }
}
