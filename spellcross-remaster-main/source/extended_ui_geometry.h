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
// Storage registration and presentation geometry are deliberately separate.
// The PNG master stores the native anchor in the central half of the width
// and two thirds of the height. Those storage margins were expanded during
// asset preparation; using their raw aspect ratio exaggerates the top/bottom
// strips. Restore the approved 1920x1080 composition with a 1280x960 anchor.
// That compact presentation is for strategic pages. The main menu uses
// the complete, wider 16:9 master. Both scale with the native UI and crop.
namespace spellcross_extended_ui
{
    struct ArtworkAxis
    {
        int before, center, after;
        constexpr int Extent() const { return before+center+after; }
        constexpr int Origin(int anchorPosition) const { return anchorPosition-before; }
    };

    constexpr ArtworkAxis HorizontalArtworkAxis(int anchorWidth, bool mainMenu = false)
    {
        if (mainMenu)
        {
            const int before=anchorWidth/2;
            return {before,anchorWidth,anchorWidth-before};
        }
        const int before=(anchorWidth+2)/4;
        return {before,anchorWidth,(anchorWidth+1)/2-before};
    }

    constexpr ArtworkAxis VerticalArtworkAxis(int anchorHeight, bool mainMenu = false)
    {
        if (mainMenu)
        {
            const int before=(anchorHeight+2)/4;
            return {before,anchorHeight,(anchorHeight+1)/2-before};
        }
        const int before=(anchorHeight+8)/16;
        return {before,anchorHeight,(anchorHeight+4)/8-before};
    }
}
