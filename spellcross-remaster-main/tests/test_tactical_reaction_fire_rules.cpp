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

// Independent regression for shared-side reaction contact (no wxWidgets).
#include "../source/tactical_reaction_fire_rules.h"
#include <cassert>
#include <vector>

struct Observer
{
    int is_enemy = 0;
    bool dead = false;
    int unit_present = 1;
    int* unit = &unit_present;
    bool old_sight = false;
    bool new_sight = false;
    bool isDead() const { return dead; }
};

int main()
{
    using spellcross_tactical::SideHasSight;
    using spellcross_tactical::EntersSideSight;

    Observer artillery; // Eligible shooter, no own direct sight.
    Observer scout;
    scout.new_sight = true; // An allied forward observer spots the mover.
    Observer enemy;
    enemy.is_enemy = 1;
    enemy.old_sight = true;
    enemy.new_sight = true;
    std::vector<Observer*> observers{&artillery, &scout, &enemy};
    auto new_sight = [](Observer* o) { return o->new_sight; };
    auto old_sight = [](Observer* o) { return o->old_sight; };

    assert(!artillery.new_sight);
    assert(SideHasSight(observers, false, new_sight));
    assert(!SideHasSight(observers, false, old_sight));
    assert(EntersSideSight(
        SideHasSight(observers, false, new_sight),
        SideHasSight(observers, false, old_sight)));

    // Sight of a unit on the wrong side must not enable a reaction.
    scout.new_sight = false;
    assert(!SideHasSight(observers, false, new_sight));
    assert(SideHasSight(observers, true, new_sight));

    // Preserve exact integer-side comparison even for a noncanonical ID.
    enemy.is_enemy = 2;
    assert(!SideHasSight(observers, true, new_sight));
    assert(!SideHasSight(observers, false, new_sight));
    enemy.is_enemy = 1;

    // A mover already visible to the defending side is not a new contact,
    // even when an additional member first gains direct sight on this step.
    scout.new_sight = true;
    artillery.old_sight = true;
    assert(!EntersSideSight(
        SideHasSight(observers, false, new_sight),
        SideHasSight(observers, false, old_sight)));

    // Dead or invalid observers cannot supply team sight.
    artillery.old_sight = false;
    scout.dead = true;
    assert(!SideHasSight(observers, false, new_sight));
    scout.dead = false;
    scout.unit = nullptr;
    assert(!SideHasSight(observers, false, new_sight));

    // Existing teleport contract: unknown previous tile means no old sight.
    scout.unit = &scout.unit_present;
    assert(EntersSideSight(SideHasSight(observers, false, new_sight), false));
    assert(!EntersSideSight(false, false));
    return 0;
}
