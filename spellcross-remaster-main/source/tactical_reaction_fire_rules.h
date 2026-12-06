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

namespace spellcross_tactical
{
    // Determine contact from the combined sight of the defending side, not
    // from the reacting shooter's individual sight. The weapon's legal attack
    // area is checked separately by the tactical engine.
    template<typename Units, typename SeesTile>
    bool SideHasSight(const Units& units, bool observer_is_enemy, SeesTile sees_tile)
    {
        for (auto* observer : units)
        {
            if (!observer || !observer->unit || observer->isDead())
                continue;
            // Compare the stored integer side ID exactly, as before.
            if (observer->is_enemy != static_cast<int>(observer_is_enemy))
                continue;
            if (sees_tile(observer))
                return true;
        }
        return false;
    }

    // A move triggers opportunity fire only on entry into the defending
    // side's sight. An absent previous position (teleport) counts as unseen.
    inline bool EntersSideSight(bool seen_now, bool seen_before)
    {
        return seen_now && !seen_before;
    }
}
