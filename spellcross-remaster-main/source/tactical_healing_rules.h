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

namespace spellcross_tactical::healing
{
struct Result { int active, wounded, damage, healed; };

// EN retail SPELCROS.EXE file offsets 0x5AE45..0x5AEE4.
// Preserve present strength and never revive a dead company.
constexpr Result Apply(int active, int wounded, int damage, int maximum)
{
    if (maximum <= 0 || active <= 0) return {active, wounded, damage, 0};
    if (maximum == 1)
    {
        const int recovered = (std::min)((std::max)(0, damage), 300);
        return {active, wounded, damage - recovered, recovered};
    }
    const int recovered = (std::min)({active, (std::max)(0, wounded),
        (std::max)(0, maximum - active)});
    return {active + recovered, wounded - recovered,
        recovered > 0 ? 0 : damage, recovered};
}

// EN retail 0xAB4F1 and 0xAB519. Apply before difficulty and final clamp.
constexpr int HitModifier(bool attacker_healing, bool target_healing)
{
    return (target_healing ? 30 : 0) - (attacker_healing ? 20 : 0);
}

}
