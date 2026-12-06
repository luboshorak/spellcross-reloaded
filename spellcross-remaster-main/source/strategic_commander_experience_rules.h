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
#include <cstddef>
#include <cstdint>
#include <vector>
#include <unordered_set>

namespace spellcross_strategy
{
// HODNOSTI.DEF's actions_required is the TOTAL number of battles for a rank,
// not the number of additional battles required while holding the previous rank.
// Retail recruits start as First Lieutenant with this rank's existing battle
// count (six in the unmodified original), not with zero.
template<typename RankRecords>
inline int InitialCommanderBattles(int initialRank, const RankRecords& ranks)
{
    for (const auto& record : ranks)
        if (record.rank == initialRank)
            return std::max(0, record.actions_required);
    return 0;
}

// Some older Reloaded JSON saves stored officers at rank 1 with a zero
// counter. Retail First Lieutenants start at six battles, so restore only
// the minimum inherent in their EXISTING rank. Do not infer extra deployments
// from total campaign missions, which may predate an officer's recruitment.
template<typename RankRecords>
inline int RestoreMinimumCommanderBattles(int rank, int persistedBattles,
    const RankRecords& ranks)
{
    return std::max(std::max(0, persistedBattles),
        InitialCommanderBattles(rank, ranks));
}

// The tactical save fallback can successfully associate a UID-less survivor
// with a specific deployed strategic roster entry. Give the commander the
// SAME survivor association used for unit XP/health recovery instead of
// silently ignoring this battle because tactical UID metadata was absent.
// Never credit a survivor bearing somebody else's nonzero UID.
inline void RecordReturnedStrategicUnit(
    std::unordered_set<std::uint32_t>& returned,
    std::uint32_t rosterUid, std::uint32_t tacticalUid)
{
    if (rosterUid != 0 && (tacticalUid == 0 || tacticalUid == rosterUid))
        returned.insert(rosterUid);
}

// An officer may only advance below the current rank of John Alexander.
// Do not demote existing imported or legacy officers if a saved rank exceeds
// that limit: only apply the rank ceiling to FUTURE promotions.
template<typename RankRecords>
inline int CommanderRankForBattles(int currentRank, int battlesFought,
    int playerRank, const RankRecords& ranks)
{
    const int maximumNewRank = playerRank - 1;
    int result = currentRank;
    for (const auto& record : ranks)
    {
        if (record.rank > result && record.rank <= maximumNewRank &&
            record.actions_required > 0 && battlesFought >= record.actions_required)
            result = record.rank;
    }
    return result;
}

// Decompressed retail BIG_MAP.SAV stores a commander's battle counter as
// little-endian uint16 at offset +36 in each 44-byte commander record.
inline int ReadOriginalCommanderBattles(
    const std::vector<std::uint8_t>& data, std::size_t recordOffset)
{
    if (recordOffset > data.size() || data.size() - recordOffset < 38)
        return 0;
    return static_cast<int>(data[recordOffset + 36]) |
        (static_cast<int>(data[recordOffset + 37]) << 8);
}
} // namespace spellcross_strategy
