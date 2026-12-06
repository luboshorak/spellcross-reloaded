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

#include "../source/strategic_commander_uid_rules.h"
#include <cassert>
#include <cstdint>
#include <set>
#include <vector>

struct Commander { std::uint32_t uid; int rank; };
int main()
{
    std::vector<Commander> owned{{9,1},{9,7},{0,0},{2,3}};
    std::vector<Commander> available{{9,0},{4,2},{0,1}};
    std::uint32_t next = 1;
    const auto repaired =
        spellcross_strategy::EnsureUniqueCommanderUids(owned,available,next);
    assert(repaired == 4);
    // The first UID remains stable for existing hierarchy records.
    assert(owned[0].uid == 9 && owned[1].uid != owned[0].uid);
    std::set<std::uint32_t> all;
    for (auto c:owned) assert(c.uid && all.insert(c.uid).second);
    for (auto c:available) assert(c.uid && all.insert(c.uid).second);
    assert(next > 0 && all.count(next)==0);
    const auto second =
        spellcross_strategy::EnsureUniqueCommanderUids(owned,available,next);
    assert(second == 0);
    assert(owned[1].rank == 7);

    // ID wraparound from edited saves must not create zero IDs.
    std::vector<Commander> maxOwned{{UINT32_MAX,8},{UINT32_MAX,8}};
    std::vector<Commander> noOffers;
    next = UINT32_MAX;
    assert(spellcross_strategy::EnsureUniqueCommanderUids(maxOwned,noOffers,next) == 1);
    assert(maxOwned[1].uid != 0 && maxOwned[1].uid != UINT32_MAX);
    return 0;
}
