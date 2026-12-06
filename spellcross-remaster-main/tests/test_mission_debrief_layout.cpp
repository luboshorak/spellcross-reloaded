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

#include "../source/mission_debrief_layout.h"
#include <stdexcept>
#include <iostream>

using namespace spellcross_mission_debrief;

static void Check(bool value, const char* reason)
{
    if (!value) throw std::runtime_error(reason);
}

int main()
{
    // LEVEL_09 long narration used to grow below 480 and cover the HUD.
    for (int fontHeight : {9, 13, 17, 22})
    {
        const auto longText = Compute(fontHeight + 1, 80);
        Check(longText.panel_x >= 0 &&
            longText.panel_x + longText.panel_width <= CanvasWidth,
            "mission result exceeds canvas width");
        Check(longText.panel_y >= 80, "frame overlaps original mission banner");
        Check(longText.panel_y + longText.panel_height <= PanelBottom &&
            PanelBottom < CanvasHeight, "frame overlaps bottom tactical HUD");
        Check(longText.visible_lines > 0 && longText.visible_lines < 80,
            "long story is not paginated");
        Check(longText.max_scroll_line == 80 - longText.visible_lines,
            "last debrief page is unreachable");
        Check(TextY + longText.visible_lines * (fontHeight + 1) <=
            longText.panel_height - FooterHeight,
            "visible text reaches the frame footer");
        Check(ClampScroll(-100, longText) == 0 &&
            ClampScroll(1000, longText) == longText.max_scroll_line,
            "debrief scroll escapes text bounds");
        Check(ScrollFromTrack(0, longText) == 0 &&
            ScrollFromTrack(longText.ScrollbarHeight(), longText) ==
                longText.max_scroll_line,
            "scrollbar cannot reach both beginning and ending");
        Check(PageStep(longText) > 0, "page navigation did not advance");
    }

    // Short missions retain a compact frame and never gain a fake scrollbar.
    const auto shortText = Compute(14, 2);
    Check(shortText.max_scroll_line == 0 && shortText.visible_lines == 2,
        "short result acquired unnecessary scrolling");
    Check(shortText.panel_height >= MinPanelHeight &&
        shortText.panel_y + shortText.panel_height < PanelBottom,
        "short result stopped being compact");

    // Exactly a page and exactly one line more than a page.
    const auto bound = Compute(14, 999);
    const auto exact = Compute(14, bound.visible_lines);
    const auto next = Compute(14, bound.visible_lines + 1);
    Check(exact.max_scroll_line == 0 && next.max_scroll_line == 1,
        "pagination boundary dropped or duplicated final text line");

    std::cout << "PASS: bounded tactical mission-result frame, complete pages, "
                 "short messages, wheel/track clamping\n";
    return 0;
}
