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

// Original provenance and historical license notice:
//=============================================================================
// Spellcross MAP related routines: Loading, saving, rendering, editting.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================


#include "../map.h"
#include "map_range_invalidation.h"
#include "map_unit_lookup_internal.h"
#include "../tactical_reaction_fire_rules.h"
#include "../tactical_rng.h"
#include "../runtime_diagnostics.h"

#include <algorithm>
#include <vector>

using spellcross_map_detail::_ptr_in_units_list;
using spellcross_map_detail::g_attack_map_dirty_for;
using spellcross_map_detail::g_move_range_dirty_for;

bool spellcross_map_detail::_ptr_in_units_list(const std::vector<MapUnit*>& list, const MapUnit* ptr)
{
	if (!ptr) return false;
	for (auto* u : list) if (u == ptr) return true;
	return false;
}

// Does the defending SIDE currently see this tile? Original EN SPELCROS.EXE
// tests side-level tile contact at 0x1D690/0x28890, while 0x9BE32 checks the
// reacting shooter's legal FIRE range (0x62562), not its personal sight.
// Reconstruct both sides' combined sight from their living observers. The
// rendering fog-of-war map is Alliance-only and must not be used for OS sight.
static bool ReactionSideHasSight(SpellMap* map, bool observer_is_enemy, MapXY pos)
{
    if (!map || !map->unit_view || !pos.IsSelected())
        return false;
    if (pos.x < 0 || pos.y < 0 || pos.x >= map->x_size || pos.y >= map->y_size)
        return false;
    return spellcross_tactical::SideHasSight(map->units, observer_is_enemy,
        [&](MapUnit* observer) { return map->unit_view->HasDirectSight(observer, pos); });
}

// Original Spellcross initiative used for defensive fire.
// SPELCROS.EXE reads JEDNOTKY.DEF byte +0x45 (our SpellUnitRec::res3), adds the
// zero-based experience rank (0..11), then adds a random value 0..5 for each
// side before comparing them.  MapUnit stores the experience level as 1..12,
// hence the -1 conversion here.
int SpellMap::GetReactionInitiative(const MapUnit* unit) const
{
    if (!unit || !unit->unit)
        return 0;
    const int exp_rank = std::clamp(unit->experience_level - 1, 0, 11);
    return unit->unit->res3 + exp_rank;
}

// Check defensive/opportunity fire after ONE movement step.
// Original EN SPELCROS.EXE triggers on NEW SIDE-WIDE CONTACT, then selects
// eligible shooters based on weapon range/AP/initiative. A spotter may reveal
// the target for an artillery unit that cannot personally see it.
void SpellMap::CheckReactionFire(MapUnit* moving_unit, MapXY previous_pos)
{
    if (!moving_unit || moving_unit->isDead() || !moving_unit->unit)
        return;

    // Never overlap two reaction sequences. Movement is paused while the first
    // sequence is being animated and resumes after selection is restored.
    if (!reaction_fire_queue.empty() || reaction_fire_active)
        return;

    // New visibility for the defending side is the trigger, not new sight
    // for any particular gun. This is symmetric for Alliance and Other Side.
    const bool defending_is_enemy = !moving_unit->is_enemy;
    const bool seen_now = ReactionSideHasSight(this, defending_is_enemy, moving_unit->coor);
    // Record actual Alliance sightings independently of whether a defensive
    // shot is legal or available. Do not change reaction-fire eligibility.
    if (defending_is_enemy && seen_now)
        ObserveAIAllianceContact(moving_unit);
    const bool seen_before = previous_pos.IsSelected() &&
        ReactionSideHasSight(this, defending_is_enemy, previous_pos);
    const bool enhanced = reaction_fire_mode ==
        spellcross_tactical::ReactionFireMode::Enhanced;
    // Original preserves the retail side-wide first-contact gate exactly.
    // Enhanced keeps shared spotting but defers each shooter's *one* chance
    // until it first has a legal weapon shot, even after earlier visibility.
    if (enhanced ? !seen_now :
        !spellcross_tactical::EntersSideSight(seen_now, seen_before))
        return;

    struct Candidate
    {
        MapUnit* shooter = nullptr;
        int shots = 0;
        int priority = 0;
    };
    std::vector<Candidate> candidates;

    for (auto* shooter : units)
    {
        if (!shooter || shooter == moving_unit || shooter->isDead() || !shooter->unit)
            continue;
        if (shooter->is_enemy == moving_unit->is_enemy)
            continue;
        if (enhanced && enhanced_reaction_attempts.Has(moving_unit->id, shooter->id))
            continue;
        if (!shooter->isActive() || IsUnitBusy(shooter))
            continue;

        const int shots = shooter->GetFireCount();
        if (shots <= 0)
            continue;
        if (!shooter->unit->canAttack(moving_unit->unit))
            continue;

        // The side-wide contact above can come from another friendly spotter.
        // This shooter's normal attack area still controls range, direct-fire
        // line of sight, indirect minimum range, terrain/slope restrictions.
        unit_view->CalcAttackRange(shooter, true);
        const int target_mxy = ConvXY(moving_unit->coor);
        if (target_mxy < 0 || target_mxy >= (int)shooter->attack_map.size() || !shooter->attack_map[target_mxy])
            continue;

        // Record at the FIRST legal firing opportunity, irrespective of whether
        // the initiative contest is won. Otherwise a missed roll would be
        // re-tried on every subsequent movement tile.
        if (enhanced && !enhanced_reaction_attempts.Mark(moving_unit->id, shooter->id))
            continue;

        // Original surprise/initiative contest:
        //   (base initiative + experience rank + random 0..5)
        // Defender fires only on a strict win.
        const int defender_roll = GetReactionInitiative(shooter) + spellcross_tactical::rng::Roll(6);
        const int mover_roll = GetReactionInitiative(moving_unit) + spellcross_tactical::rng::Roll(6);
        if (defender_roll <= mover_roll)
            continue;

        // The DOS code keeps all successful candidates and subsequently prefers
        // the one with the strongest available attack.  This score is a close
        // equivalent using the remake's resolved attack value and remaining shots.
        const int priority = std::max(0, shooter->GetAttack(moving_unit)) * shots;
        candidates.push_back({ shooter, shots, priority });
    }

    if (candidates.empty())
        return;

    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b)
    {
        if (a.priority != b.priority)
            return a.priority < b.priority; // vector is consumed from the back
        return a.shooter->id < b.shooter->id;
    });

    // Capture the full defensive volley at the instant of contact.  Each queued
    // entry is one shot; AP is still deducted by the normal attack state machine.
    // Highest-priority defender is placed last and therefore fires first.
    for (const auto& c : candidates)
        for (int shot = 0; shot < c.shots; ++shot)
            reaction_fire_queue.push_back({ c.shooter, moving_unit, c.priority });
}

// Process one defensive-fire shot. Returns true if an attack animation started.
bool SpellMap::ProcessReactionFire()
{
    while (!reaction_fire_queue.empty())
    {
        auto entry = reaction_fire_queue.back();
        reaction_fire_queue.pop_back();

        if (!_ptr_in_units_list(units, entry.shooter) || entry.shooter->isDead())
            continue;
        if (!_ptr_in_units_list(units, entry.target) || entry.target->isDead())
            continue;
        // Contact-time eligibility can change between volley animations.
        // Never overwrite another action or fire from a deactivated unit.
        if (!entry.shooter->unit || !entry.target->unit ||
            !entry.shooter->isActive() || IsUnitBusy(entry.shooter))
            continue;
        if (entry.shooter->GetFireCount() <= 0)
            continue;
        if (!entry.shooter->unit->canAttack(entry.target->unit))
            continue;
        // The reacting shooter's personal sight is NOT required for
        // indirect fire. Retain shared visibility while the queued attack
        // starts, even when a different ally provides the spot.
        if (!ReactionSideHasSight(this, entry.shooter->is_enemy, entry.target->coor))
            continue;

        unit_view->CalcAttackRange(entry.shooter, true);
        const int target_mxy = ConvXY(entry.target->coor);
        if (target_mxy < 0 || target_mxy >= (int)entry.shooter->attack_map.size() || !entry.shooter->attack_map[target_mxy])
            continue;

        // Save the unit whose movement was interrupted only once; subsequent
        // shots must not replace it with the previous reaction shooter.
        if (!reaction_fire_active)
        {
            reaction_fire_restore_selection = unit_selection;
            reaction_fire_active = true;
        }

        unit_selection = entry.shooter;
        unit_selection_mod = true;
        g_attack_map_dirty_for = entry.shooter;
        g_move_range_dirty_for = entry.shooter;

        if (StartAttack_NoHUD(entry.shooter, entry.target))
        {
            if (m_headless_replay) ++m_replay_reaction_started;
            spellcross_diag::Log(spellcross_diag::Level::Info, "COMBAT",
                "Reaction fire shooter=%d target=%d",
                entry.shooter->id, entry.target->id);
            return true;
        }
    }
    return false;
}
