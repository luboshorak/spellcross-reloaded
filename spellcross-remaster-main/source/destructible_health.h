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
#include <cstdint>

namespace spellcross_tactical
{
    // A positive HP value must never be presented as 0% (integer truncation
    // previously made 1/140 HP or 1/240 HP appear destroyed).
    inline int DestructibleHealthPercent(int currentHp, int maximumHp)
    {
        if (currentHp <= 0 || maximumHp <= 0)
            return 0;
        const std::int64_t percent = 100LL * currentHp / maximumHp;
        return static_cast<int>((std::clamp)(percent, std::int64_t{1}, std::int64_t{100}));
    }

    inline bool DestructibleIsDead(int hp)
    {
        return hp <= 0;
    }

    // A one-stage destroyed sprite has an alternate pointer back to the
    // *intact* sprite. Reapplying destruction must not resurrect a gate or
    // bridge when two shots finish their HIT/UPDATE animations out of order.
    // Two-stage walls are different: their damaged sprite must still be
    // removed completely on reaching zero HP.
    inline bool ShouldFinishDestruction(int hp, bool twoStage, bool alreadyDestroyed)
    {
        return DestructibleIsDead(hp) && (twoStage || !alreadyDestroyed);
    }

    inline int ApplyDestructibleDamage(int hp, int hit)
    {
        if (hp <= 0)
            return 0;
        if (hit <= 0)
            return hp;
        return hit >= hp ? 0 : hp - hit;
    }
}
