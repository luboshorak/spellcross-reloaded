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

#include <cstdint>
#include <unordered_set>

namespace spellcross_tactical
{
    enum class ReactionFireMode : int
    {
        Original = 0,
        Enhanced = 1
    };

    // Enhanced mode gives each defending company one initiative attempt
    // against each advancing enemy company per faction phase, at the FIRST
    // legal firing opportunity. Shared spotters continue supplying sight;
    // an early contact outside weapon range does not waste an attempt.
    // This is tactical phase state, not a per-save or global unit-type rule.
    class EnhancedReactionAttempts
    {
    public:
        static std::uint64_t Key(int mover_id, int shooter_id)
        {
            return (static_cast<std::uint64_t>(
                static_cast<std::uint32_t>(mover_id)) << 32) |
                static_cast<std::uint32_t>(shooter_id);
        }

        bool Has(int mover_id, int shooter_id) const
        {
            return m_attempted.count(Key(mover_id, shooter_id)) != 0;
        }

        bool Mark(int mover_id, int shooter_id)
        {
            return m_attempted.insert(Key(mover_id, shooter_id)).second;
        }

        void Clear() { m_attempted.clear(); }

    private:
        std::unordered_set<std::uint64_t> m_attempted;
    };
}
