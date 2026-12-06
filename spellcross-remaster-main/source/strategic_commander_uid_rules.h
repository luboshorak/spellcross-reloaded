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

// Stable strategic commander identities, including imported/hand-edited saves.
// A rank is mutable; the UID must identify exactly one commander.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace spellcross_strategy
{
    template<typename Commander>
    std::size_t EnsureUniqueCommanderUids(std::vector<Commander>& owned,
        std::vector<Commander>& available, std::uint32_t& nextUid)
    {
        std::unordered_set<std::uint32_t> reserved;
        std::uint32_t highest = 0;
        for (const auto& officer : owned)
            if (officer.uid != 0)
            {
                reserved.insert(officer.uid);
                highest = std::max(highest, static_cast<std::uint32_t>(officer.uid));
            }
        for (const auto& officer : available)
            if (officer.uid != 0)
            {
                reserved.insert(officer.uid);
                highest = std::max(highest, static_cast<std::uint32_t>(officer.uid));
            }

        // Do not reuse an ID from the available pool after buying an officer.
        if (highest != UINT32_MAX)
            nextUid = std::max(nextUid, highest + 1u);
        if (nextUid == 0)
            nextUid = 1;

        std::unordered_set<std::uint32_t> seen;
        std::size_t repaired = 0;
        const auto normalize = [&](std::vector<Commander>& officers)
        {
            for (auto& officer : officers)
            {
                if (officer.uid != 0 && seen.insert(officer.uid).second)
                    continue;
                // Preserve the FIRST occurrence of each original UID (old
                // hierarchy references are keyed only by that value). Allocate
                // new IDs for later duplicates/legacy zero records, never an
                // existing/announced UID from either pool.
                while (nextUid == 0 || reserved.count(nextUid) != 0)
                    ++nextUid;
                officer.uid = nextUid++;
                reserved.insert(officer.uid);
                seen.insert(officer.uid);
                ++repaired;
            }
        };

        normalize(owned);
        normalize(available);
        while (nextUid == 0 || reserved.count(nextUid) != 0)
            ++nextUid;
        return repaired;
    }
}
