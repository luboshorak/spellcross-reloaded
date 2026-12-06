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

namespace spellcross_strategy
{
// Engine, weapon and armour may be ordered together, but share one unit
// availability timer: the longest scheduled operation wins.
inline bool HasPendingTechUpgrade(const int (&pendingIds)[3])
{
    return pendingIds[0] >= 0 || pendingIds[1] >= 0 || pendingIds[2] >= 0;
}

inline bool CanStartExclusiveUnitOperation(int cooldown, int pendingKind,
    const int (&pendingIds)[3])
{
    return cooldown <= 0 && pendingKind == 0 && !HasPendingTechUpgrade(pendingIds);
}

inline bool CanQueueTechUpgrade(int cooldown, int pendingKind,
    const int (&pendingIds)[3], int slot)
{
    return pendingKind == 0 && slot >= 0 && slot < 3 && pendingIds[slot] < 0 &&
        (cooldown <= 0 || HasPendingTechUpgrade(pendingIds));
}

inline int ExtendUnitCooldown(int remaining, int operationTurns)
{
    return std::max(remaining, operationTurns);
}

inline int AdvanceUnitCooldown(int remaining)
{
    return remaining > 0 ? remaining - 1 : 0;
}
} // namespace spellcross_strategy
