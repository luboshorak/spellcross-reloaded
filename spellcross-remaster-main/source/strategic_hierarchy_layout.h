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

namespace spellcross_strategy
{
    struct HierarchyPageIds
    {
        int first_battalion;
        int first_regiment;
        int brigade;
    };

    constexpr HierarchyPageIds HierarchyPage(int page)
    {
        return page <= 1 ? HierarchyPageIds{1, 1, 1}
                         : HierarchyPageIds{5, 3, 2};
    }

    constexpr int HierarchyPoolMaxScroll(int unit_rows,
                                         int commander_rows,
                                         int visible_rows)
    {
        const int overflow = unit_rows + commander_rows + 2 - visible_rows;
        return overflow > 0 ? overflow : 0;
    }

    struct HierarchyOverlayGeometry
    {
        int width;
        int height;
        int x;
        int y;
    };

    // BRG_ACT contains one 138 px-wide brigade frame and the long connectors
    // from both regiment rows. Its 23,598 decoded pixels are 138x171, not
    // 207x114 (the same product with a corrupt row stride).
    inline constexpr HierarchyOverlayGeometry kBrigadeActiveOverlay{
        138, 171, 258, 136
    };

    inline constexpr int kBrigadeCommanderSlotX = 261;
    inline constexpr int kBrigadeCommanderSlotY = 207;
    inline constexpr int kBrigadeSlotWidth = 132;
    inline constexpr int kBrigadeOverlayFrameY = 68;

    static_assert(kBrigadeActiveOverlay.width * kBrigadeActiveOverlay.height == 23598,
        "BRG_ACT decoded size changed");
    static_assert(kBrigadeActiveOverlay.x + 3 == kBrigadeCommanderSlotX,
        "BRG_ACT frame must surround the brigade slot horizontally");
    static_assert(kBrigadeActiveOverlay.y + kBrigadeOverlayFrameY + 3 ==
        kBrigadeCommanderSlotY,
        "BRG_ACT frame must surround the brigade slot vertically");
    static_assert(kBrigadeActiveOverlay.width == kBrigadeSlotWidth + 6,
        "BRG_ACT frame must keep the native three-pixel slot inset");
}
