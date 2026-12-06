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

#include "../source/tactical_zoom.h"
#include <cassert>
#include <climits>

int main()
{
    using namespace spellcross_tactical;
    Zoom zoom;
    assert(zoom.Percent() == 100);
    assert(!zoom.Wheel(60, 120));
    assert(zoom.Wheel(60, 120) && zoom.Percent() == 125);
    assert(zoom.Wheel(-120, 120) && zoom.Percent() == 100);
    assert(!zoom.Wheel(0, 0));

    assert(zoom.Wheel(INT_MAX, 120) && zoom.Percent() == 300);
    assert(!zoom.Wheel(120, 120));
    assert(zoom.Wheel(INT_MIN, 120) && zoom.Percent() == 50);
    assert(!zoom.Wheel(-120, 120));

    // Render sampling and hit testing must resolve the same source pixel.
    assert(MapPixel(0, 150) == 0);
    assert(MapPixel(1, 150) == 0);
    assert(MapPixel(2, 150) == 1);
    assert(MapPixel(639, 50) == 1278);
    assert(MapPixel(-1, 150) == -1);
    assert(MapExtent(641, 150) == 428);
    assert(MapExtent(1920, 50) == 3840);
    assert(MapExtent(0, 300) == 0);
    // A point under the mouse stays on the same world pixel after zooming.
    assert(AnchoredScroll(400, 300, 100, 150) == 500);
    assert(AnchoredScroll(500, 300, 150, 100) == 400);

    const unsigned char source[] = {10, 20, 30, 40};
    const unsigned char doubled[] = {10, 10, 20, 20, 30, 30, 40, 40};
    for (int x = 0; x < 8; ++x)
        assert(source[MapPixel(x, 200)] == doubled[x]);

    // The ceil-sized source viewport covers the last output pixel, including
    // odd canvas sizes and all supported percentages.
    for (int percent : {50, 75, 100, 125, 150, 175, 200, 250, 300})
        for (int width : {1, 639, 641, 1920, 3841})
            assert(MapPixel(width - 1, percent) < MapExtent(width, percent));
}
