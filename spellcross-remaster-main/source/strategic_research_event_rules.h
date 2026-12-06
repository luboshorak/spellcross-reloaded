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

// Original RESEARCH.DEF and LEVEL_XX.DEF use two different kinds of flags:
//  * ORconnections: at least ONE completed project or scripted Special flag
//  * WaitForResearch: ALL listed research projects must be completed
// Keep those semantics separate and restore flags from persisted event IDs.
#include <algorithm>
#include <set>
#include <unordered_set>
#include <vector>

namespace spellcross_strategy
{
template <typename Events, typename TriggeredEventIds>
inline std::set<int> EffectiveResearchFlags(
    const std::vector<int>& initialFlags,
    const Events& events,
    const TriggeredEventIds& triggered)
{
    std::set<int> flags(initialFlags.begin(), initialFlags.end());
    for (const auto& evt : events)
    {
        if (triggered.count(evt.id) == 0)
            continue;
        flags.insert(evt.research_flags.begin(), evt.research_flags.end());
    }
    return flags;
}

inline bool AnyResearchPrerequisiteUnlocked(
    const std::vector<int>& prerequisites,
    const std::unordered_set<int>& completed,
    const std::set<int>& flags)
{
    if (prerequisites.empty())
        return true;
    return std::any_of(prerequisites.begin(), prerequisites.end(), [&](int id) {
        return completed.count(id) != 0 || flags.count(id) != 0;
    });
}

inline bool AllResearchCompleted(
    const std::vector<int>& prerequisites,
    const std::unordered_set<int>& completed)
{
    return std::all_of(prerequisites.begin(), prerequisites.end(), [&](int id) {
        return completed.count(id) != 0;
    });
}

template <typename Events>
inline bool FinalTerritoryResearchGateSatisfied(
    const Events& events,
    const std::unordered_set<int>& completed)
{
    // Only events that open a territory after research guard access to the
    // chapter finale; unrelated research events must not lock the map.
    for (const auto& evt : events)
    {
        if (evt.set_player_territory > 0 && !evt.wait_for_research.empty() &&
            !AllResearchCompleted(evt.wait_for_research, completed))
            return false;
    }
    return true;
}
} // namespace spellcross_strategy
