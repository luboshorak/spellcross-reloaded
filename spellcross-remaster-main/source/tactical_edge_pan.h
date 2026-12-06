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

// Standalone tactical edge-pan math. No wxWidgets dependency: camera motion
// must depend on elapsed time, never on the number of mouse-move messages.
#include <algorithm>
#include <cmath>
#include <utility>

namespace spellcross_tactical
{
    struct EdgePanDirection
    {
        double x = 0.0;
        double y = 0.0;
    };

    // Query physical arrow-key state once per timer tick. This is independent
    // of OS key-repeat speed and works even after a HUD button takes focus.
    // Opposing arrows cancel on their own axis.
    inline EdgePanDirection KeyboardPanDirection(bool left, bool right, bool up, bool down)
    {
        return { static_cast<double>(static_cast<int>(right) - static_cast<int>(left)),
            static_cast<double>(static_cast<int>(down) - static_cast<int>(up)) };
    }

    // The far edge is exclusive. Constrain the hot zone on small viewports
    // so opposing edges never overlap and the centre always stays neutral.
    inline double EdgePanAxis(int position, int begin, int end, int zone)
    {
        if (position < begin || position >= end || zone <= 0 || end <= begin + 2)
            return 0.0;
        const int active = (std::min)(zone, (end - begin) / 3);
        if (active <= 0)
            return 0.0;

        const int fromNear = position - begin;
        if (fromNear < active)
        {
            const double t = static_cast<double>(active - fromNear) / active;
            return -t * (2.0 - t);
        }
        const int fromFar = end - position - 1;
        if (fromFar < active)
        {
            const double t = static_cast<double>(active - fromFar) / active;
            return t * (2.0 - t);
        }
        return 0.0;
    }

    // Edge detection uses the *whole native window*, not the map canvas.
    // This deliberately includes the top menu/title area and the HUD below
    // the battlefield. Actual menu interactions are gated by the caller.
    inline EdgePanDirection EdgePanAt(int x, int y, int width, int height, int zone)
    {
        if (x < 0 || x >= width || y < 0 || y >= height)
            return {};
        return { EdgePanAxis(x, 0, width, zone),
            EdgePanAxis(y, 0, height, zone) };
    }

    // Accept global screen coordinates, including monitors left/up from (0,0).
    // The cursor and frame bounds must use the same coordinate system.
    inline EdgePanDirection EdgePanAtScreen(int mouseX, int mouseY,
        int windowLeft, int windowTop, int windowWidth, int windowHeight, int zone)
    {
        return EdgePanAt(mouseX - windowLeft, mouseY - windowTop,
            windowWidth, windowHeight, zone);
    }

    class EdgePanAccumulator
    {
        double m_xFraction = 0.0;
        double m_yFraction = 0.0;

        static int Integrate(double direction, double& fraction,
            double seconds, double logicalPixelsPerScreenPixel, double screenPixelsPerSecond)
        {
            if (direction == 0.0)
            {
                fraction = 0.0;
                return 0;
            }
            // A direction reversal must not inherit the opposite direction's
            // fractional remainder, which otherwise feels like sticky edges.
            if (fraction * direction < 0.0)
                fraction = 0.0;
            const double distance = fraction + direction * seconds *
                logicalPixelsPerScreenPixel * screenPixelsPerSecond;
            // Avoid a lost pixel at exact integer boundaries caused by
            // binary floating-point rounding (e.g. 0.48 * 100).
            const double rounding = distance >= 0.0 ? 1e-9 : -1e-9;
            const int whole = static_cast<int>(std::trunc(distance + rounding));
            fraction = distance - whole;
            return whole;
        }

    public:
        void Reset() { m_xFraction = m_yFraction = 0.0; }

        std::pair<int, int> Advance(EdgePanDirection direction, double elapsedSeconds,
            double logicalPixelsPerScreenPixel, double maxScreenPixelsPerSecond = 1600.0)
        {
            // Do not catch up several seconds after a breakpoint, modal dialog,
            // window drag, or unexpectedly slow paint.
            const double seconds = (std::clamp)(elapsedSeconds, 0.0, 0.05);
            return {
                Integrate(direction.x, m_xFraction, seconds,
                    logicalPixelsPerScreenPixel, maxScreenPixelsPerSecond),
                Integrate(direction.y, m_yFraction, seconds,
                    logicalPixelsPerScreenPixel, maxScreenPixelsPerSecond)
            };
        }
    };
}
