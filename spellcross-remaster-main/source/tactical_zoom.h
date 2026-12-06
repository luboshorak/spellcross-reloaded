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
#include <array>
#include <cstdint>

namespace spellcross_tactical
{
    // Integer percentages keep render sampling and mouse picking identical.
    inline int MapPixel(int screenPixel, int percent)
    {
        const std::int64_t value = static_cast<std::int64_t>(screenPixel) * 100;
        return static_cast<int>(value >= 0 ? value / percent : -((-value + percent - 1) / percent));
    }

    inline int MapExtent(int screenExtent, int percent)
    {
        return static_cast<int>((static_cast<std::int64_t>(screenExtent) * 100 + percent - 1) / percent);
    }

    inline int AnchoredScroll(int scroll, int screenPixel, int oldPercent, int newPercent)
    {
        return scroll + MapPixel(screenPixel, oldPercent) - MapPixel(screenPixel, newPercent);
    }

    class Zoom
    {
        inline static constexpr std::array<int, 9> Levels{50, 75, 100, 125, 150, 175, 200, 250, 300};
        int m_level = 2;
        std::int64_t m_remainder = 0;

    public:
        int Percent() const { return Levels[m_level]; }

        bool Wheel(int rotation, int delta)
        {
            if (delta <= 0)
                return false;
            m_remainder += rotation;
            const auto steps = m_remainder / delta;
            m_remainder %= delta;
            const int next = static_cast<int>(std::clamp<std::int64_t>(
                m_level + steps, 0, Levels.size() - 1));
            if (next == m_level)
                return false;
            m_level = next;
            return true;
        }
    };
}
