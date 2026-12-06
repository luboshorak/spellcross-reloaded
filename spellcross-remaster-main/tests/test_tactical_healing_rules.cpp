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

#include "../source/tactical_healing_rules.h"
#include <cassert>
using namespace spellcross_tactical::healing;
int main()
{
    auto a = Apply(2, 15, 987, 20);
    assert(a.active == 4 && a.wounded == 13 && a.damage == 0 && a.healed == 2);
    a = Apply(6, 11, 0, 20);
    assert(a.active == 12 && a.wounded == 5 && a.healed == 6);
    a = Apply(a.active, a.wounded, a.damage, 20);
    assert(a.active == 17 && a.wounded == 0 && a.healed == 5);
    for (int d = 0; d < 1000; ++d)
    {
        auto s = Apply(1, 0, d, 1);
        assert(s.active == 1 && s.wounded == 0);
        assert(s.healed == (d < 300 ? d : 300));
        assert(s.damage == d - s.healed);
    }
    assert(Apply(0, 15, 0, 20).healed == 0);
    assert(Apply(0, 0, 999, 1).healed == 0);
    assert(Apply(9, 0, 400, 20).damage == 400);
    assert(HitModifier(false, false) == 0);
    assert(HitModifier(false, true) == 30);
    assert(HitModifier(true, false) == -20);
    assert(HitModifier(true, true) == 10);
    // Exhaustive valid strength combinations: no dead men revived.
    for (int maximum = 2; maximum <= 100; ++maximum)
        for (int active = 1; active <= maximum; ++active)
            for (int wounded = 0; wounded <= maximum - active; ++wounded)
            {
                auto r = Apply(active, wounded, 999, maximum);
                assert(r.active + r.wounded == active + wounded);
                assert(r.healed == (std::min)(active, wounded));
                assert(r.damage == (wounded > 0 ? 0 : 999));
            }
}
