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

// Enhanced opportunity-fire: each defender receives at most one real
// initiative contest per moving enemy per faction phase, regardless of
// which unit spotted the enemy first. No wxWidgets required.
#include "../source/tactical_reaction_fire_mode.h"
#include "../source/tactical_reaction_fire_rules.h"
#include <cassert>

int main()
{
    using namespace spellcross_tactical;
    assert(static_cast<int>(ReactionFireMode::Original) == 0);
    assert(static_cast<int>(ReactionFireMode::Enhanced) == 1);
    assert(EntersSideSight(true, false)); // untouched Original rule
    assert(!EntersSideSight(true, true));

    EnhancedReactionAttempts attempts;
    constexpr int wolf = 50, commando = 68, howitzer = 69;
    // Hummer spots the wolf too early: no eligible Commando shot yet,
    // so no initiative draw is recorded.
    assert(!attempts.Has(wolf, commando));

    // Wolf enters Commando's weapon area while still continuously spotted.
    assert(attempts.Mark(wolf, commando));
    assert(attempts.Has(wolf, commando));
    assert(!attempts.Mark(wolf, commando)); // even if first roll lost

    // Independent shooter can still react to the same wolf.
    assert(attempts.Mark(wolf, howitzer));
    assert(attempts.Mark(wolf + 1, commando));

    // New faction phase renews opportunity once.
    attempts.Clear();
    assert(!attempts.Has(wolf, commando));
    assert(attempts.Mark(wolf, commando));

    // High/negative IDs should not accidentally collide.
    assert(EnhancedReactionAttempts::Key(-1, 1) != EnhancedReactionAttempts::Key(1, -1));
}
