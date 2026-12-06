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
#include "../tactical/map_range_invalidation.h"
#include "../tactical/map_visibility_internal.h"
#include "../tactical/map_unit_lookup_internal.h"

using spellcross_map_detail::_ptr_in_units_list;

using spellcross_map_detail::MarkObservedUnit;
#include "../night_palette.h"
#include "../pnm_frame_rules.h"
#include "../runtime_diagnostics.h"
#include "../unit_health_display.h"
#include "../destructible_health.h"
#include "../tactical_zoom.h"
#include "../tactical_range_input.h"
#include "../tactical_navigation_rules.h"
#include "../tactical_movement_presentation.h"
#include "../tactical_background_action_rules.h"
#include "../tactical_ai_group_rules.h"
#include "../tactical_ai_target_rules.h"
#include "../tactical_reaction_fire_rules.h"
#include "../tactical_rng.h"
#include "../predator_blast_rules.h"
#include "../strategic_formation_bonus_rules.h"
#include "../display_settings.h"
#include "../advanced_rendering.h"
#include "../render_perf.h"
#include "../render_rows.h"
#include "../legacy_rgb.h"
#include "../gpu_postprocess.h"
#include "../spellcross.h"
#include "../fs_archive.h"
#include "../fsu_archive.h"
#include "../spell_units.h"
#include "../sprites.h"
#include "../other.h"

#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
#include <regex>
#include <tuple>
#include <array>
#include <algorithm>
#include <unordered_map>
#include <random>
#include <chrono>
#include <climits>
#include <filesystem>
#include <cwctype>

#include "wx/dcgraph.h"
#include "wx/dcbuffer.h"
#include <wx/rawbmp.h>

#include <wx/msgdlg.h>
#include <wx/log.h>

#include <type_traits>
#include <sstream>
#include <cstring>

using spellcross_map_detail::ReconcileEnemyContactsAtPhaseBoundary;

void SpellMap::StartEnemyTurn()
{
    if (enemy_turn_running || IsQuickGroupActionRunning())
        return;
    // Each faction phase grants at most one Enhanced initiative attempt per
    // moving/shooting pair; start the new enemy phase with a fresh ledger.
    enhanced_reaction_attempts.Clear();
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Enemy turn starting; total_units=%llu",
        static_cast<unsigned long long>(units.size()));

    LockMap();

    enemy_turn_prev_selection = unit_selection;
    enemy_turn_prev_sel_mod = unit_selection_mod;
    enemy_turn_list.clear();
    ai_advance_unit_id = -1;
    ai_advance_goal.Clear();
    ai_advance_visited.clear();
    ai_deferred_advances.clear();
    ai_group_retry_pass_started = false;
    ai_scout_claimed_members.clear();
    ai_last_observer_id = -1;
    ai_last_observer_position.Clear();

    // Dead companies cannot remain members of persistent tactical groups.
    CleanupDeadUnits();
    ReconcileEnemyContactsAtPhaseBoundary(this, unit_view);

    for (auto* u : units)
    {
        if (!u)
            continue;
        if (u->is_enemy)
        {
            u->ResetAP();
            if (u->paralyze_turns > 0)
                u->action_points = 0;
        }
        else
        {
            // Alliance keeps unspent AP as the reserve for original defensive fire.
            // Its just-finished own phase consumes one status duration.
            if (u->panic_turns == 1) u->panic_turns = 0;
            if (u->paralyze_turns > 0) --u->paralyze_turns;
            if (u->freeze_turns > 0) --u->freeze_turns;
        }
    }

    // Reconcile persistent Other Side groups with event-created reinforcements,
    // then let the original-style planner assign/validate group orders.
    EnsureEnemyAIGroups();
    RefreshAIAllianceContacts();
    PlanEnemyAIGroups();

    // Execute in group order rather than raw map order.  This is important: the
    // DOS AI plans for a group first and its member companies execute that plan.
    for (auto& group : enemy_ai_groups)
    {
        group.phase_waypoints_prepared = false;
        group.phase_scout_checked = false;
        group.phase_leader_goal.Clear();
        group.phase_follower_goal.Clear();
        group.phase_waypoint_objective.Clear();
        group.phase_waypoint_revision = 0;
        group.phase_motion_revision = 0;
        spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
            "Group plan id=%d order=%u companies=%llu leader=%d strongest=%d base_tiles=%d strength=%d target_unit=%d target_group=%d target_point=%d",
            group.id, static_cast<unsigned int>(group.order),
            static_cast<unsigned long long>(group.unit_ids.size()), group.leader_unit_id,
            group.strongest_unit_id, group.speed, group.strength, group.target_unit_id,
            group.target_group_id, group.target_point_index);
        // DOS prepares a leader-first action list for several moving
        // orders. Keep the saved membership order intact and preserve
        // the existing per-company animation/reaction-fire scheduler.
        auto roster = spellcross_tactical::AIGroupExecutionRoster(
            group.unit_ids, group.leader_unit_id, static_cast<unsigned>(group.order));
        if (spellcross_tactical::AIOrderUsesSharedWaypoints(static_cast<unsigned>(group.order)) &&
            UsesRoutedAIJoin(group))
        {
            const MapXY goal = ResolveEnemyGroupGoal(group);
            if (IsTacticalMovementTile(goal))
                spellcross_tactical::AISortGroupFollowers(roster, group.leader_unit_id, [&](int uid) {
                    const auto* company = GetUnit(uid);
                    return company && !company->isDead() ?
                        spellcross_tactical::AIGroupTileDistance(company->coor, goal) : INT_MAX;
                });
        }
        for (int uid : roster)
        {
            MapUnit* u = GetUnit(uid);
            if (u && u->is_enemy && !u->isDead())
                enemy_turn_list.push_back(u);
        }
    }

    // Any malformed/unassigned enemy still gets a turn, but should normally have
    // been attached above.
    for (auto* u : units)
    {
        if (!u || !u->is_enemy || u->isDead())
            continue;
        if (std::find(enemy_turn_list.begin(), enemy_turn_list.end(), u) == enemy_turn_list.end())
            enemy_turn_list.push_back(u);
    }

    enemy_turn_idx = 0;
    enemy_turn_running = true;
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Enemy turn planned; enemy_companies=%llu tactical_groups=%llu",
        static_cast<unsigned long long>(enemy_turn_list.size()),
        static_cast<unsigned long long>(enemy_ai_groups.size()));
    unit_selection_mod = true;

    ReleaseMap();
    InvalidateHUDbuttons();
}

void SpellMap::EndEnemyTurn()
{
	// Count each accepted player turn once, when the enemy phase finishes.
	if (enemy_turn_running)
	{
		if (m_tactical_round > 0 && m_tactical_round < 2147483647)
			++m_tactical_round;
		else if (m_tactical_round < 0 && m_tactical_round > -2147483647)
			--m_tactical_round;
		else if (m_tactical_round == 0)
			m_tactical_round = -2;
	}
    // Start the player phase with fresh enemy-defender opportunities.
    enhanced_reaction_attempts.Clear();
	spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
		"Enemy turn completed; processed=%llu remaining_units=%llu",
		static_cast<unsigned long long>(enemy_turn_idx),
		static_cast<unsigned long long>(units.size()));
	LockMap();

	enemy_turn_running = false;
	enemy_turn_list.clear();
	enemy_turn_idx = 0;

	// clear any pending reaction fire
	reaction_fire_queue.clear();
	reaction_fire_active = false;
	reaction_fire_restore_selection = nullptr;

	// Remove any dead units that weren't cleaned up during attack processing
	CleanupDeadUnits();
	ReconcileEnemyContactsAtPhaseBoundary(this, unit_view);

	// The original entrenchment rule is based on the whole round: a unit may
	// dig only if it stayed put and lost no AP.  Finalize both sides here,
	// after enemy actions and defensive/reaction fire, but BEFORE AP restoration.
	FinishUnits();

	// Enemy own phase has ended: consume one turn of temporary status/panic.
	for (auto* u : units)
	{
		if (!u || !u->is_enemy) continue;
		if (u->panic_turns == 1) u->panic_turns = 0;
		if (u->paralyze_turns > 0) --u->paralyze_turns;
		if (u->freeze_turns > 0) --u->freeze_turns;
	}

	// restore player AP for alliance
	bool has_alliance = false;
	MapUnit* first_alliance = nullptr;
	for (auto* u : units)
	{
		if (u && !u->is_enemy)
		{
			u->ResetAP();
			if (u->paralyze_turns > 0)
				u->action_points = 0;
			has_alliance = true;
			if (!first_alliance)
				first_alliance = u;
		}
	}

	// === PANIC: original threshold is morale <= 20; pending units flee for one player phase ===
	// panic_turns meanings: 2=pending flee (execute now), 1=panicking (cannot be controlled), 0=normal
	std::vector<MapUnit*> panic_units;
	panic_units.reserve(units.size());
	for (auto* u : units)
	{
		if (!u || u->is_enemy) continue;
		if (u->panic_turns == 2)
			panic_units.push_back(u);
	}

	// If player has no units left -> do NOT exit game mode yet.
	// CheckAndTriggerMissionEnd() (called later in Tick) will detect
	// the failure and show the mission failed message. Game mode
	// is cleaned up during the mission-end flow transition.
	if (!has_alliance)
	{
		unit_selection = nullptr;
		unit_selection_mod = true;
		enemy_turn_prev_selection = nullptr;
		enemy_turn_prev_sel_mod = false;
		ReleaseMap();

		InvalidateHUDbuttons();
		return;
	}

	// restore selection (only if still alive), otherwise pick first alliance unit
	MapUnit* desired_selection = nullptr;
	if (_ptr_in_units_list(units, enemy_turn_prev_selection) && enemy_turn_prev_selection && !enemy_turn_prev_selection->is_enemy)
		desired_selection = enemy_turn_prev_selection;
	else
		desired_selection = first_alliance;

	// if restored selection is panicking, pick first controllable unit
	if (desired_selection && desired_selection->panic_turns > 0)
	{
		for (auto* u : units)
		{
			if (u && !u->is_enemy && u->panic_turns <= 0) { desired_selection = u; break; }
		}
	}

	if (!panic_units.empty())
	{
		StartPanicTurn(panic_units, desired_selection);
		spellcross_map_detail::g_attack_map_dirty_for = nullptr;
		enemy_turn_prev_selection = nullptr;
		enemy_turn_prev_sel_mod = false;
		ReleaseMap();
		InvalidateHUDbuttons();
		return;
	}

	unit_selection = desired_selection;
	unit_selection_mod = true;

	// v8: selection restored -> refresh attack map before player acts
	if (unit_selection)
		unit_view->CalcAttackRange(unit_selection, true);
	spellcross_map_detail::g_attack_map_dirty_for = nullptr;enemy_turn_prev_selection = nullptr;
	enemy_turn_prev_sel_mod = false;

	ReleaseMap();

	InvalidateHUDbuttons();
}

void SpellMap::StartPanicTurn(const std::vector<MapUnit*>& panic_units, MapUnit* restore_selection)
{
	panic_turn_running = true;
	panic_turn_list = panic_units;
	panic_turn_idx = 0;
	panic_turn_restore_selection = restore_selection;

	unit_selection = nullptr;
	unit_selection_mod = true;
}

void SpellMap::EndPanicTurn()
{
	panic_turn_running = false;
	panic_turn_list.clear();
	panic_turn_idx = 0;

	unit_selection = panic_turn_restore_selection;
	unit_selection_mod = true;

	// v8: selection restored -> refresh attack map before player acts
	if (unit_selection)
		unit_view->CalcAttackRange(unit_selection, true);

	spellcross_map_detail::g_attack_map_dirty_for = nullptr;
	panic_turn_restore_selection = nullptr;

	InvalidateHUDbuttons();
}

bool SpellMap::PanicTurnStep()
{
	if (!panic_turn_running)
		return(false);

	LockMap();

	const bool panic_use_visibility = unit_view && unit_view->view.size() == (size_t)(x_size * y_size);

	while (panic_turn_idx < panic_turn_list.size())
	{
		MapUnit* u = panic_turn_list[panic_turn_idx++];
		if (!u || u->is_enemy || !_ptr_in_units_list(units, u))
			continue;

		// skip if already busy or has no AP
		if (IsUnitBusy(u) || u->action_points <= 0)
		{
			u->panic_turns = 1;
			continue;
		}

		// panic actions are driven by the selected unit state machine -> temporarily select this unit
		unit_selection = u;
		unit_selection_mod = true;

		auto tile_blocked = [&](int idx) -> bool
		{
			for (auto* other = Lunit[idx]; other; other = other->next)
			{
				if (!other || other == u) continue;
				return true;
			}
			return false;
		};

		// Try to move as far as possible in a random direction. Use StartMove_NoRangeCheck (sync) to respect AP/path rules.
		int start_angle = rand() & 7;
		bool moved = false;
		for (int pass = 0; pass < 8 && !moved; pass++)
		{
			int angle = (start_angle + pass) & 7;

			MapXY farPos = u->coor;
			MapXY cur = u->coor;
			for (int step = 0; step < 40; step++)
			{
				MapXY nxt = GetNeighborTile8D(cur, angle);
				if (!nxt.IsSelected()) break;
				cur = nxt;
				farPos = cur;
			}

			MapXY trypos = farPos;
			for (int back = 0; back < 40; back++)
			{
				int idx = ConvXY(trypos);
				if (panic_use_visibility && unit_view->view[idx] < 2)
				{
					MapXY prev = GetNeighborTile8D(trypos, (angle + 4) & 7);
					if (!prev.IsSelected()) break;
					trypos = prev;
					continue;
				}

				if (!tile_blocked(idx) && StartMove_NoRangeCheck(u, trypos))
				{ moved = true; break; }

				MapXY prev = GetNeighborTile8D(trypos, (angle + 4) & 7);
				if (!prev.IsSelected()) break;
				trypos = prev;
			}
		}

		if (!moved && unit_range && !IsUnitBusy(u) && u->action_points > 0)
		{
			unit_range->FindRange(u);
			unit_range->ResultLock(true);

			static const int dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,-1},{1,-1},{-1,1} };
			int did = rand() & 7;
			int dirx = dirs[did][0];
			int diry = dirs[did][1];

			int best_idx = -1;
			long best_score = LONG_MIN;
			int sx = u->coor.x;
			int sy = u->coor.y;
			int sidx = ConvXY(u->coor);

			for (int idx = 0; idx < (int)unit_range->ap_left.size(); idx++)
			{
				if (idx == sidx) continue;
				if (unit_range->ap_left[idx] < 0) continue;
				if (panic_use_visibility && unit_view->view[idx] < 2) continue;

				if (tile_blocked(idx))
					continue;

				int x = idx % x_size;
				int y = idx / x_size;
				int dx = x - sx;
				int dy = y - sy;
				long dot = (long)dx * (long)dirx + (long)dy * (long)diry;
				long dist = (long)(abs(dx) + abs(dy));
				long score = dot * 1000 + dist;
				if (score > best_score)
				{
					best_score = score;
					best_idx = idx;
				}
			}

			unit_range->ResultLock(false);

			if (best_idx >= 0)
			{
				MapXY dst;
				dst.x = best_idx % x_size;
				dst.y = best_idx / x_size;
				if (StartMove_NoRangeCheck(u, dst))
					moved = true;
			}
		}

		u->panic_turns = 1; // panicking for this whole player phase (cannot be selected)

		if (moved)
		{
			ReleaseMap();
			return(true);
		}
	}

	ReleaseMap();
	return(false);
}

bool SpellMap::MovePanickedEnemy(MapUnit* unit)
{
	if (!unit || !unit->is_enemy || unit->action_points <= 0 || !unit_range)
		return false;

	MapUnit* nearest = FindNearestPlayerUnit(unit->coor, false, nullptr);
	if (!nearest)
	{
		unit->action_points = 0;
		return false;
	}

    // FindRange() queues an asynchronous HUD calculation. Reading ap_left
    // immediately may use another company's range. Use the synchronous,
    // AP-bounded movement graph already shared with scouting instead.
    auto reachable = unit_range->FindScoutRange(unit);
    const double current_distance = unit->coor.Distance(nearest->coor);
    std::stable_sort(reachable.begin(), reachable.end(), [&](MapXY a, MapXY b) {
        return a.Distance(nearest->coor) > b.Distance(nearest->coor);
    });
    for (auto dst : reachable)
    {
        if (dst.Distance(nearest->coor) <= current_distance)
            break;
        // Preserve the old panic policy of avoiding any occupied destination,
        // even one occupied by the other movement layer.
        const int idx = ConvXY(dst);
        bool occupied = false;
        for (auto* other = Lunit[idx]; other; other = other->next)
            if (other != unit) { occupied = true; break; }
        if (occupied)
            continue;
        const auto path = unit_range->FindPath(unit, dst, unit->action_points);
        if (StartMoveOnPreparedPath(unit, path))
            return true;
    }
	unit->action_points = 0;
	return false;
}

// Special-action state-machine integration for the enemy Magotar pair.
// EN SPELCROS.EXE 0x918aa/0x91948 and 0x92d71/0x92df0:
// choose the enemy form by comparing AIR vs GROUND effectiveness for the
// engaged Alliance company group. This replaces the guessed 1.5/4.5-tile
// thresholds. The 0x9c867 ratio and 0x7c9b8 (zero-random) hit-projection
// shape are ported; some dynamic DOS combat bonuses remain approximated by
// the existing Reloaded GetAttack/GetDefence implementations.
bool SpellMap::TryEnemyMagotarStance(MapUnit* enemy, AITacticalGroup& group)
{
    if (!enemy || !enemy->is_enemy || !enemy->unit || !unit_view ||
        !enemy->coor.IsSelected() || !spelldata || !spelldata->units || !unit_range)
        return false;
    const int type = enemy->unit->type_id;
    const bool takeoff = enemy->unit->isActionTakeOff();
    const bool land = enemy->unit->isActionLand();
    if (!takeoff && !land)
        return false;

    const unsigned order = static_cast<unsigned>(group.order);
    auto policy = spellcross_tactical::AIFlightPolicyForOrder(order, false);
    if (policy == spellcross_tactical::AIFlightPolicy::Disabled)
        return false;

    // EN JEDNOTKY.DEF has both Magotar (47/48) and Mobile infantry
    // (7/8). Require a reciprocal action pair and opposite flight form,
    // so unrelated morph, turret, teleport and fortress actions cannot
    // enter the aircraft scheduler.
    SpellUnitRec* nextType =
        spelldata->units->GetUnit(enemy->unit->action_params[2]);
    if (!nextType || !nextType->gr_base ||
        nextType->action_params[2] != type ||
        (takeoff && (enemy->unit->isAir() || !nextType->isAir() || !nextType->isActionLand())) ||
        (land && (!enemy->unit->isAir() || nextType->isAir() || !nextType->isActionTakeOff())))
        return false;

    spellcross_tactical::TacticalGroupFormEffect strength{};
    int preference = 0, projectedPreference = 0;
    const bool may_engage = spellcross_tactical::AIFlightMayEngageDuringTravel(order);
    // Pure JOIN/RETREAT/SCOUT never calls the combat comparator.
    // DOS random and directed movement can switch to bound attack before takeoff.
    // In Reloaded, use local contact as a conservative proxy for that
    // transition without changing the persistent group order here.
    if (policy == spellcross_tactical::AIFlightPolicy::Combat || may_engage)
    {
        // Find the Alliance group that is actually engaging this enemy group.
        // Original 0x9c867 filters both sides by AI tactical-group identifiers.
        auto locally_observed = [&](MapUnit* u) {
            return u && !u->is_enemy && !u->isDead() && u->unit &&
                (!may_engage || spellcross_tactical::AIGroupTileDistance(enemy->coor, u->coor) < 12) &&
                unit_view->HasDirectSight(enemy, u->coor);
        };
        MapUnit* observed = GetUnit(group.target_unit_id);
        if (!locally_observed(observed))
            observed = nullptr;
        if (!observed)
        {
            double nearest = 1e30;
            for (auto* u : units)
                if (locally_observed(u))
                {
                    const double dist = enemy->coor.Distance(u->coor);
                    if (dist < nearest) { observed = u; nearest = dist; }
                }
        }
        if (may_engage)
            policy = spellcross_tactical::AIFlightPolicyForOrder(order, observed != nullptr);
        if (policy == spellcross_tactical::AIFlightPolicy::Combat && !observed)
            return false;
        if (observed)
        {
            std::vector<MapUnit*> allied;
            auto clusters = BuildAllianceClusters();
            for (const auto& cluster : clusters)
                if (std::find(cluster.begin(), cluster.end(), observed) != cluster.end())
                {
                    allied = cluster;
                    break;
                }
            if (allied.empty())
                allied.push_back(observed);

            std::vector<MapUnit*> enemies;
            for (int id : group.unit_ids)
            {
                MapUnit* u = GetUnit(id);
                if (u && u->is_enemy && u->unit && !u->isDead())
                    enemies.push_back(u);
            }
            if (enemies.empty())
                enemies.push_back(enemy);

            // Estimate BOTH combat forms before transforming. The old calculation
            // used only the current type: landing could reverse the recommendation
            // and lead to an immediate (and expensive) take-off without an attack.
            // Project using the original unit definitions, never morph live units
            // just for scoring: the range worker can inspect them concurrently.
            auto estimatedEffect = [&](MapUnit* shooter, MapUnit* target,
                                       SpellUnitRec* projectedMagotar) -> int
            {
                if (!shooter || !target || !shooter->unit || !target->unit)
                    return 0;
                SpellUnitRec* sourceType = shooter == enemy ? projectedMagotar : shooter->unit;
                SpellUnitRec* targetType = target == enemy ? projectedMagotar : target->unit;
                if (!sourceType || !targetType || !sourceType->canAttack(targetType))
                    return 0;
                const MapUnit::TARGET_TYPE targetKind = targetType->isAir()
                    ? MapUnit::TARGET_TYPE::AIR
                    : (targetType->isArmored() ? MapUnit::TARGET_TYPE::ARMOR
                                               : MapUnit::TARGET_TYPE::LIGHT);
                int attack = 0;
                if (shooter == enemy)
                {
                    // Equivalent to GetAttack(kind), with projected sourceType.
                    const int baseAttack = targetKind == MapUnit::TARGET_TYPE::AIR
                        ? sourceType->attack_air
                        : (targetKind == MapUnit::TARGET_TYPE::ARMOR
                            ? sourceType->attack_armored : sourceType->attack_light);
                    if (baseAttack <= 0)
                        return 0;
                    attack = baseAttack + shooter->formation_attack_bonus +
                        shooter->upgrade_attack_bonus;
                    if (sourceType->bonuses)
                        attack += sourceType->bonuses->GetBonus(shooter->experience_level)->attack;
                }
                else
                    attack = shooter->GetAttack(targetKind);

                int defence = target->GetDefence();
                if (target == enemy)
                {
                    // Equivalent to GetDefence(), with projected targetType.
                    defence = targetType->defence;
                    if (defence > 0)
                    {
                        defence += target->formation_defence_bonus +
                            target->upgrade_defence_bonus;
                        if (targetType->bonuses)
                            defence += targetType->bonuses->GetBonus(target->experience_level)->defence;
                    }
                }
                return spellcross_tactical::OriginalEstimatedHitChance(attack, defence);
            };
            auto formEffect = [&](SpellUnitRec* projectedMagotar)
            {
                spellcross_tactical::TacticalGroupFormEffect effect;
                for (MapUnit* ally : allied)
                {
                    if (!ally || !ally->unit || ally->isDead())
                        continue;
                    const bool air = ally->unit->isAir();
                    if (air) ++effect.airUnits;
                    else ++effect.groundUnits;
                    for (MapUnit* foe : enemies)
                    {
                        const int attack = (std::max)(0, estimatedEffect(
                            ally, foe, projectedMagotar));
                        const int retaliation = (std::max)(0, estimatedEffect(
                            foe, ally, projectedMagotar));
                        if (air)
                        {
                            effect.airAttack += attack;
                            effect.airRetaliation += retaliation;
                        }
                        else
                        {
                            effect.groundAttack += attack;
                            effect.groundRetaliation += retaliation;
                        }
                    }
                }
                return effect;
            };
            strength = formEffect(enemy->unit);
            const auto projectedStrength = formEffect(nextType);
            preference = spellcross_tactical::OriginalFormPreference(strength);
            projectedPreference = spellcross_tactical::OriginalFormPreference(projectedStrength);
        }
    }
    const auto action = spellcross_tactical::AIFlightAction(
        enemy->unit->action_id, policy, preference, projectedPreference);
    if (action == spellcross_tactical::MagotarDecision::None)
        return false;

    // 0x9cdae: current cell first; otherwise seek an accessible unoccupied
    // landing site, ranked by route cost. Original high tile flags 0/0x9000
    // correspond here to open ground / walkable forest (0 / 0x90).
    auto siteClearFor = [&](MapXY tile, bool landing) -> bool
    {
        if (!IsTacticalMovementTile(tile)) return false;
        const int idx = ConvXY(tile);
        if (idx < 0 || idx >= static_cast<int>(tiles.size())) return false;
        if (landing)
        {
            const int flags = tiles[idx].flags;
            if (flags != 0 && !(flags == 0x90 && nextType->isWalk()))
                return false;
        }
        const bool nextIsAir = nextType->isAir();
        for (auto* other = Lunit[idx]; other; other = other->next)
            if (other != enemy && other->unit &&
                (static_cast<bool>(other->unit->isAir()) == nextIsAir ||
                 (landing && !other->unit->isAir())))
                return false;
        return true;
    };

    const bool landing =
        action == spellcross_tactical::MagotarDecision::Land;
    // Do not relocate an aircraft for a transformation it cannot pay for.
    // CanSpecAction also enforces freeze/paralysis restrictions.
    if (!enemy->CanSpecAction())
        return false;
    if (landing && !siteClearFor(enemy->coor, true))
    {
        if (!spellcross_tactical::AIOrderAllowsLandingRelocation(order))
            return false; // STATIC/SUICIDE_DEFENCE must hold their tile
        // Original 0x9cdae evaluates the already-known reachable candidates
        // and picks the smallest path COST (0x666eb0), not Euclidean distance.
        // Our A* equivalent supplies that cost on path.back().g_cost.
        // First prune cells outside the current AP budget; retain a generous
        // lower movement-cost bound because roads reduce per-step cost.
        const int apBudget = spellcross_tactical::AILandingMovementBudget(
            enemy->action_points, enemy->unit->action_ap);
        const int walkCost = enemy->GetWalkAP();
        if (apBudget <= 0 || walkCost <= 0)
            return false;
        const double distanceBudget = (double)apBudget / (0.6 * walkCost) + 2.0;
        MapXY cheapestSite;
        std::vector<AStarNode> cheapestPath;
        int cheapestCost = INT_MAX;
        double cheapestDistance = 1e30;
        for (int y = 0; y < y_size; ++y)
            for (int x = 0; x < x_size; ++x)
            {
                MapXY candidate(x, y);
                const double distance = enemy->coor.Distance(candidate);
                if (distance > distanceBudget ||
                    !siteClearFor(candidate, true))
                    continue;
                auto path = unit_range->FindPath(enemy, candidate, apBudget);
                if (path.size() < 2 || path.back().pos != candidate ||
                    path.back().g_cost > apBudget)
                    continue;
                const int pathCost = path.back().g_cost;
                if (pathCost < cheapestCost ||
                    (pathCost == cheapestCost && distance < cheapestDistance))
                {
                    cheapestSite = candidate;
                    cheapestPath = std::move(path);
                    cheapestCost = pathCost;
                    cheapestDistance = distance;
                }
            }
        if (!cheapestSite.IsSelected() ||
            !StartMoveOnPreparedPath(enemy, cheapestPath))
            return false;
        spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
            "Magotar landing approach id=%d target=(%d,%d) path_ap=%d",
            enemy->id, cheapestSite.x, cheapestSite.y, cheapestCost);
        return true;
    }
    if (!landing && !siteClearFor(enemy->coor, false))
        return false;

    // Original action AP check: 0x919b9 / 0x92e61, before action code 5.
    if (!enemy->CanSpecAction())
        return false;

    enemy->action_points -= enemy->unit->action_ap;
    enemy->PlayAction();
    if (landing)
    {
        enemy->altitude = 100;
        enemy->action_state = MapUnit::ACTION_STATE::AIR_LAND;
    }
    else
    {
        enemy->MorphUnit(nextType);
        enemy->altitude = 0;
        enemy->action_state = MapUnit::ACTION_STATE::AIR_TAKEOFF;
    }
    enemy->in_animation = enemy->unit->gr_base;
    enemy->frame_stop = enemy->in_animation->anim.frames;
    enemy->frame = 0;
    enemy->azimuth = enemy->in_animation->GetAnimAzim(
        enemy->in_animation->GetStaticAngle(enemy->azimuth));
    enemy->ClearDigLevel();
    enemy->ResetTurnsCounter();
    enemy->was_moved = true;
    // The form changes movement capabilities; do not keep previously
    // prepared ground-only reference tiles in this phase.
    group.phase_waypoints_prepared = true;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    group.phase_waypoint_objective.Clear();
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Magotar DOS action id=%d type=%d form=%d preference=%d projected=%d "
        "air=%d/%d ground=%d/%d at=(%d,%d) group_order=%u travel=%d",
        enemy->id, type, nextType->type_id, preference, projectedPreference,
        strength.airAttack, strength.airRetaliation,
        strength.groundAttack, strength.groundRetaliation,
        enemy->coor.x, enemy->coor.y, order,
        policy == spellcross_tactical::AIFlightPolicy::Travel ? 1 : 0);
    InvalidateHUDbuttons();
    return true;
}

bool SpellMap::EnemyTurnStep()
{
    // Schedule exactly one action.  enemy_turn_idx stays on the current company
    // while its movement/attack animation runs, so a company may move and then
    // fire (or fire repeatedly while AP remains) under one persistent group order.
    if (!enemy_turn_running)
        return false;

    LockMap();

    while (enemy_turn_idx < enemy_turn_list.size() || !ai_group_retry_pass_started)
    {
        if (enemy_turn_idx >= enemy_turn_list.size())
        {
            // At most one extra pass, using live IDs rather than retaining
            // pointers to companies that could die during reaction fire.
            for (const auto& deferred : ai_deferred_advances)
            {
                auto* company = GetUnit(deferred.unit_id);
                if (!company || !company->is_enemy || company->isDead() ||
                    !company->unit || company->action_points <= 0)
                    continue;
                auto* group = FindEnemyAIGroupForUnit(company);
                if (!group || group->id != deferred.group_id || group->order != deferred.order ||
                    group->target_unit_id != deferred.target_unit_id ||
                    group->target_group_id != deferred.target_group_id ||
                    group->target_point_index != deferred.target_point_index ||
                    !spellcross_tactical::AIShouldRetryGroupAdvance(ai_group_retry_pass_started,
                        deferred.revision, group->phase_motion_revision))
                    continue;
                enemy_turn_list.push_back(company);
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "Group %d deferred movement retry for company %d", group->id, company->id);
            }
            ai_deferred_advances.clear();
            ai_group_retry_pass_started = true;
            if (enemy_turn_idx >= enemy_turn_list.size())
                break;
        }
        MapUnit* enemy = enemy_turn_list[enemy_turn_idx];
        if (!enemy || !_ptr_in_units_list(units, enemy) || !enemy->is_enemy ||
            !enemy->unit || enemy->isDead())
        {
            ++enemy_turn_idx;
            continue;
        }
        if (IsUnitBusy(enemy))
        {
            // EnemyTurnStep() may encounter a company that already owns a pending
            // movement/attack/action state while another (usually the previous)
            // company is still selected.  Tick() only advances attack/action states
            // for the selected unit, so returning here without switching selection
            // deadlocks the enemy phase forever: the outer driver keeps seeing the
            // non-busy old selection and immediately calls us again for the same
            // busy company.
            //
            // Hand control of the state machine to the unit that is actually busy.
            // Movement is safe as well: the multi-move driver deliberately skips the
            // selected unit and the ordinary selected-unit state machine continues it.
            if (unit_selection != enemy)
            {
                unit_selection = enemy;
                unit_selection_mod = true;
                spellcross_map_detail::g_attack_map_dirty_for = enemy;
            }

            ReleaseMap();
            return true;
        }
        // Refresh observations at company handoff or after a completed
        // move, even if it spent its last AP. Do not age memory here.
        if (ai_last_observer_id != enemy->id ||
            !ai_last_observer_position.IsEqual(enemy->coor.x, enemy->coor.y))
        {
            ObserveAIContactsFrom(enemy);
            ai_last_observer_id = enemy->id;
            ai_last_observer_position = enemy->coor;
        }
        if (enemy->action_points <= 0)
        {
            ++enemy_turn_idx;
            continue;
        }

        // Low-morale Other Side companies obey the same <=20 panic threshold.
        // They spend this phase fleeing away from the nearest Alliance company
        // instead of executing their tactical-group order.
        if (enemy->panic_turns == 2)
            enemy->panic_turns = 1;
        if (enemy->panic_turns == 1)
        {
            unit_selection = enemy;
            unit_selection_mod = true;
            const bool moved = MovePanickedEnemy(enemy);
            if (moved)
            {
                ReleaseMap();
                return true;
            }
            ++enemy_turn_idx;
            continue;
        }

        AITacticalGroup* group = FindEnemyAIGroupForUnit(enemy);
        if (!group)
        {
            ++enemy_turn_idx;
            continue;
        }

        // Handle a scripted disappearance even if it did not pass through
        // the normal casualty cleanup. Do not change membership or orders.
        if (!IsTacticalMovementTile(GetAIGroupLeaderPosition(*group)))
            RefreshEnemyAIGroupStats(*group);

        unit_selection = enemy;
        unit_selection_mod = true;

        // A target may die or disappear during this same phase (including
        // reaction fire and scripted events). Never keep executing a stale
        // objective until the next turn. Do not rerun the group planner
        // here: its merges would invalidate this phase's execution roster.
        const bool kamikaze = group->order == AIGroupOrder::KAMIKAZE_MOVE_ATTACK;
        if (kamikaze || spellcross_tactical::AIOrderRequiresAllianceTarget(
            static_cast<unsigned>(group->order)))
        {
            const auto* assigned = GetUnit(group->target_unit_id);
            const bool valid_representative = assigned && !assigned->is_enemy && !assigned->isDead() &&
                assigned->unit && IsTacticalMovementTile(assigned->coor);
            // A dead representative is not necessarily a dead target group.
            if ((!valid_representative || group->alliance_target_members.empty()) &&
                !ReconcileAllianceTarget(*group, BuildAllianceClusters()))
            {
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "Group %d lost target %d during execution of order %u",
                    group->id, group->target_unit_id, static_cast<unsigned>(group->order));
                if (kamikaze)
                {
                    auto* replacement = FindNearestPlayerUnit(GetAIGroupCenter(*group), false, nullptr);
                    if (replacement && replacement->unit && IsTacticalMovementTile(replacement->coor))
                        SetGroupOrder(*group, AIGroupOrder::KAMIKAZE_MOVE_ATTACK, replacement->id);
                    else
                        SetGroupOrder(*group, AIGroupOrder::NONE);
                }
                else
                {
                    MapUnit* contact = nullptr;
                    const bool direct_contact = GroupHasDirectContact(*group, &contact);
                    SetGroupOrder(*group, AIGroupOrder::NONE, contact ? contact->id : -1);
                    group->contacted = direct_contact;
                    // Local legal fire is still attempted below. The next
                    // phase computes a new group strength/assignment.
                }
            }
        }

        // WAIT_FOR_CONTACT is genuinely dormant.  The planner releases order 13
        // only after real terrain-aware direct sight, not by geometric radius.
        if (group->order == AIGroupOrder::WAIT_CONTACT)
        {
            ++enemy_turn_idx;
            continue;
        }

        // Flight actions are now order-aware. The travel branch can
        // take off without seeing a target, but cannot land to fight
        // while still carrying a JOIN or RETREAT order.
        if (TryEnemyMagotarStance(enemy, *group))
        {
            ReleaseMap();
            return true;
        }

        // Morale/fear/paralysis/freezing are independent original special actions,
        // not an extra side effect glued onto an ordinary weapon hit.
        if (spellcross_tactical::AIAllowOffensiveSpecial(static_cast<unsigned>(group->order)) &&
            TryEnemyMoraleSpecialAction(enemy))
        {
            ReleaseMap();
            return true;
        }

        // Every active/defending order may exploit a legal target already in
        // weapon range.  Target selection is weapon-effectiveness based; the old
        // remake-only wounded/artillery/value scoring is intentionally gone.
        MapUnit* attack_target = SelectGroupAttackTarget(enemy, *group);
        if (attack_target && StartAttack_NoHUD(enemy, attack_target))
        {
            spellcross_diag::Log(spellcross_diag::Level::Info, "COMBAT",
                "AI attack attacker=%d target=%d at=(%d,%d)",
                enemy->id, attack_target->id, enemy->coor.x, enemy->coor.y);
            ReleaseMap();
            return true;
        }

        // Retail AI's action dispatcher (0x54B95/0x54DDE) accepts heal
        // action 4; the remaining-company fallback at 0xC3DEE..0xC3E08
        // selects it when wounds/damage remain. Preserve current orders and
        // movement retries: heal only when ordinary actions are exhausted.
        const auto try_idle_heal = [&]()
        {
            if (kamikaze || group->order == AIGroupOrder::SUICIDE_DEFENCE ||
                !enemy->CanHeal())
                return;
            const int recovered = enemy->Heal();
            if (recovered > 0)
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "AI heal company=%d recovered=%d", enemy->id, recovered);
        };

        // Original fixed defence orders hold ground.  They still attack above.
        if (group->order == AIGroupOrder::SUICIDE_DEFENCE ||
            group->order == AIGroupOrder::STATIC_DEFENCE)
        {
            try_idle_heal();
            ++enemy_turn_idx;
            continue;
        }

        bool moved = false;
        MapXY goal;
        switch (group->order)
        {
        case AIGroupOrder::RANDOM_MOVE:
            moved = MoveEnemyRandomly(enemy, *group);
            break;

        case AIGroupOrder::SCOUT:
        case AIGroupOrder::DEEP_SCOUT:
            goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected())
                moved = MoveEnemyToward(enemy, goal, false);
            break;

        case AIGroupOrder::MOVE_TO:
            goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected())
            {
                PrepareEnemyGroupWaypoints(*group, goal);
                if (group->phase_leader_goal.IsSelected() && enemy->id == group->leader_unit_id)
                    moved = MoveEnemyToward(enemy, group->phase_leader_goal, false);
                else if (group->phase_follower_goal.IsSelected())
                    moved = MoveEnemyGroupFollower(enemy, *group, goal);
                else
                    moved = MoveEnemyToward(enemy, goal, false);
            }
            break;

        case AIGroupOrder::JOIN:
        {
            const auto* destination = FindEnemyAIGroupById(group->target_group_id);
            goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected())
            {
                if (destination && UsesRoutedAIJoin(*group) && UsesRoutedAIJoin(*destination))
                {
                    // The DOS 7/8 preparation branch exempts RETREAT
                    // from the leader's group-speed AP clamp.
                    PrepareEnemyGroupWaypoints(*group, goal);
                    if (enemy->id == group->leader_unit_id)
                    {
                        const int movement_ap_limit = spellcross_tactical::AIJoinLeaderMovementAP(group->speed,
                            enemy->GetWalkAP(), enemy->GetMaxAP(), enemy->action_points);
                        // Preserve the routed JOIN leader's actual AP-limited
                        // approach; the prepared near waypoint is advisory here.
                        moved = MoveEnemyToRefuge(enemy, goal, movement_ap_limit);
                    }
                    else
                        moved = MoveEnemyGroupFollower(enemy, *group, goal);
                }
                else
                    moved = MoveEnemyToward(enemy, goal, false);
            }
            break;
        }

        case AIGroupOrder::RETREAT:
            goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected())
                moved = group->behavior == MapUnitType::NormalUnit
                    ? MoveEnemyToSafeRefuge(enemy, goal) : MoveEnemyToward(enemy, goal, false);
            break;

        case AIGroupOrder::FREE_ATTACK:
        case AIGroupOrder::BOUND_ATTACK:
            // A company incapable of attacking the representative can
            // pursue another member without redirecting the entire group.
            if (auto* target = SelectAllianceMovementTarget(enemy, *group))
                goal = AIAlliancePlanningPosition(target);
            else
                goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected())
                moved = MoveEnemyToward(enemy, goal, true);
            break;

        case AIGroupOrder::MOVE_ATTACK:
        case AIGroupOrder::KAMIKAZE_MOVE_ATTACK:
            goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected())
            {
                // Do not change the attack movement of single-company or
                // special/mixed groups that are outside the recovered scope.
                if (group->unit_ids.size() < 2 || !UsesRoutedAIJoin(*group))
                {
                    moved = MoveEnemyToward(enemy, goal, true);
                    break;
                }
                const auto* target = GetUnit(group->target_unit_id);
                // Attacks are attempted first by the scheduler above.
                // Keep a useful firing position instead of spending AP
                // just to follow a shared movement reference.
                if (EnemyCanFireFromPosition(enemy, target))
                    break;
                PrepareEnemyGroupWaypoints(*group, goal);
                if (group->phase_leader_goal.IsSelected() && enemy->id == group->leader_unit_id)
                    moved = MoveEnemyToward(enemy, group->phase_leader_goal, false);
                else if (group->phase_follower_goal.IsSelected())
                    moved = MoveEnemyGroupFollower(enemy, *group, goal);
                else
                    moved = MoveEnemyToward(enemy, goal, true);
                // Shared reference movement still has priority. Recover a
                // firing position after a blocked/finished shared advance
                // only when the company can actually shoot this phase.
                if (!moved && group->phase_leader_goal.IsSelected())
                    moved = MoveEnemyToward(enemy, goal, true, true);
            }
            break;

        case AIGroupOrder::MOBILE_DEFENCE:
            // Terrain can block LOS, slopes can forbid fire and artillery
            // has a minimum range. Geometric range alone is not enough.
            goal = ResolveEnemyGroupGoal(*group);
            if (goal.IsSelected() && !EnemyCanFireFromPosition(enemy, GetUnit(group->target_unit_id)))
                moved = MoveEnemyToward(enemy, goal, true);
            break;

        case AIGroupOrder::NONE:
        default:
            // A NormalUnit group with no current order has no omniscient
            // individual fallback.  The group planner will assign it next phase.
            break;
        }

        if (moved)
        {
            ++group->phase_motion_revision;
            spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                "AI move company=%d at=(%d,%d) group_order=%d",
                enemy->id, enemy->coor.x, enemy->coor.y, static_cast<int>(group->order));
            // Keep the index: after movement (and any defensive fire interrupt)
            // this same company gets a chance to execute the remaining order/AP.
            ReleaseMap();
            return true;
        }

        // A later company may clear a bridge or the leader's approach.
        // Defer only ordinary shared ground orders with real remaining AP;
        // the second pass never queues another retry.
        if (!ai_group_retry_pass_started && IsTacticalMovementTile(goal) &&
            spellcross_tactical::AIOrderUsesSharedWaypoints(static_cast<unsigned>(group->order)) &&
            UsesRoutedAIJoin(*group) && enemy->action_points > 0 &&
            enemy->GetWalkAP() > 0 && !enemy->radar_up &&
            enemy->paralyze_turns == 0 && enemy->freeze_turns == 0)
        {
            ai_deferred_advances.push_back({enemy->id, group->id, group->order,
                group->target_unit_id, group->target_group_id, group->target_point_index,
                group->phase_motion_revision});
        }
        else
            try_idle_heal();
        ++enemy_turn_idx;
    }

    ReleaseMap();
    return false;
}

void SpellMap::RecordEnemyIncomingAttack(MapUnit* unit, MapUnit* target)
{
	// Being attacked is a real contact event.  Wake only the attacked unit's
	// tactical group; do not broadcast remake-only radius aggro or omniscient
	// attacker knowledge to unrelated groups.
	if (unit && target && !unit->is_enemy && target->is_enemy)
	{
        // During a reaction volley, the active execution roster belongs to
        // this phase. Do not attach/prune groups in the middle of it.
        if (!enemy_turn_running)
		    EnsureEnemyAIGroups();
        // Record the real shot even if its victim was just spawned and has
        // no group yet. The next planning phase can attach that company.
        // Incoming fire supplies positional information, not visual contact.
        ObserveAIAllianceContact(unit, false);
		if (auto* group = FindEnemyAIGroupForUnit(target))
		{
			group->contacted = true;
			// Incoming fire wakes the group but should not replace a
			// still-valid attack objective with an unrelated shooter.
			const auto* assigned = GetUnit(group->target_unit_id);
			bool valid_target = assigned && !assigned->is_enemy &&
				!assigned->isDead() && assigned->unit && IsTacticalMovementTile(assigned->coor);
            const bool tracks_cohort = spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(group->order));
            if (tracks_cohort && (!valid_target || group->alliance_target_members.empty()))
                valid_target = ReconcileAllianceTarget(*group, BuildAllianceClusters());
			if (!(tracks_cohort && valid_target) &&
                spellcross_tactical::AIValidateAttackOrder(static_cast<unsigned>(group->order),
				valid_target) != spellcross_tactical::AIAttackOrderLifecycle::Keep)
			{
				// For an invalid attack order, release it now while
				// retaining this real new contact for the next plan.
				if (tracks_cohort && !valid_target)
					SetGroupOrder(*group, AIGroupOrder::NONE, unit->id);
				else
					group->target_unit_id = unit->id;
			}
			if (group->order == AIGroupOrder::WAIT_CONTACT)
				SetGroupOrder(*group, AIGroupOrder::NONE, unit->id);
		}
	}

}

// Common diving attack setup. The existing Tick() explosion sequence
// owns impact, mission loss accounting, cleanup and destruction.
void SpellMap::StartKamikazeAttack(MapUnit* unit, MapUnit* target)
{
    unit->attack_target = target;
    unit->attack_target_obj.Clear();
    unit->altitude = 100;
    unit->action_step = 0;
    unit->action_state = MapUnit::ACTION_STATE::KAMIKAZE;
    unit->PlayFire(target);
    unit->ResetTurnsCounter();
}

