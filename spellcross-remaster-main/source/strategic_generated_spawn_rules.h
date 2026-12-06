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

// Original strategic DTA-only recapture positioning.
// L5 explicitly marks Other Side counter-attack posts; fixed north/south
// heuristics are wrong on maps whose Alliance L6 deployment is in the north.
#pragma once
#include <vector>

namespace spellcross_strategy
{
    template<class Point, class Valid>
    std::vector<Point> ChooseGeneratedEnemySeeds(
        const std::vector<Point>& authoredEnemyPosts,
        const std::vector<Point>& heuristicFallback,
        Valid isValidPosition)
    {
        std::vector<Point> result;
        // Keep authoring order, since multiple posts describe distinct
        // enemy sectors; do not spread the first set across an arbitrary band.
        for (const Point& post : authoredEnemyPosts)
            if (isValidPosition(post))
                result.push_back(post);
        if (!result.empty())
            return result;

        // Custom or incomplete maps may omit L5; only then allow a fallback.
        for (const Point& post : heuristicFallback)
            if (isValidPosition(post))
                result.push_back(post);
        return result;
    }
}
