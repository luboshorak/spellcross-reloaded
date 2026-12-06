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
#include "../runtime_diagnostics.h"
#include "../tactical_background_action_rules.h"

#include <algorithm>
#include <climits>
#include <cstdlib>

using spellcross_map_detail::g_attack_map_dirty_for;
using spellcross_map_detail::g_move_range_dirty_for;

// --- EN original group movement ---
// The range cache can belong to a previous AI/group mover when a group is
// cancelled. Refresh it before accepting the next individual player command.
void SpellMap::RefreshIndividualUnitControls()
{
    if (!isGameMode())
        return;
    unit_selection_mod = true;
    MapUnit* live = unit_selection &&
        std::find(units.begin(), units.end(), unit_selection) != units.end() &&
        unit_selection->unit && !unit_selection->isDead() &&
        !unit_selection->is_enemy ? unit_selection : nullptr;
    g_move_range_dirty_for = live;
    g_attack_map_dirty_for = live;
    InvalidateHUDbuttons();
    spellcross_diag::Log(spellcross_diag::Level::Info, "CONTROL",
        "Individual controls restored unit=%d ap=%d attacks=%d",
        live ? live->id : -1,
        live ? live->action_points : -1,
        live ? live->GetFireCount() : -1);
}

void SpellMap::SetActiveGroup(int g)
{
    const bool was_group_mode = IsGroupMode();
	if (g < 0 || g > 8)
		g = 0;

	// EN executable: pressing the currently selected number unselects that
	// group. A number key replaces a transient box selection without changing
	// any persistent memberships.
	if (!box_group_active && g != 0 && g == active_group)
		g = 0;

	if (group_move_active)
		StopGroupMoveCommand(true);

	box_group_active = false;
	box_group_units.clear();
	active_group = g;
    if (was_group_mode && !IsGroupMode())
        RefreshIndividualUnitControls();
    spellcross_diag::Log(spellcross_diag::Level::Info, "CONTROL",
        "Group selection now slot=%d box=%d", active_group, static_cast<int>(box_group_active));
}

void SpellMap::SetBoxSelectionEnabled(bool enabled)
{
    const bool was_group_mode = IsGroupMode();
	if (box_selection_enabled == enabled)
		return;

	box_selection_enabled = enabled;
	if (!enabled)
	{
		if (box_group_active && group_move_active)
			StopGroupMoveCommand(true);
		box_group_active = false;
		box_group_units.clear();
	}
    if (was_group_mode && !IsGroupMode())
        RefreshIndividualUnitControls();
}

const std::vector<int>* SpellMap::ActiveGroupUnits() const
{
	if (box_group_active)
		return &box_group_units;
	if (active_group >= 1 && active_group <= 8)
		return &group_units[active_group];
	return nullptr;
}

bool SpellMap::IsUnitInActiveGroup(const MapUnit* u) const
{
	if (!u)
		return false;
	const auto* active_units = ActiveGroupUnits();
	return active_units && std::find(active_units->begin(), active_units->end(), u->id) != active_units->end();
}

int SpellMap::SelectUnitsInScreenRect(const spellcross_tactical::SelectionRect& rect)
{
    const bool was_group_mode = IsGroupMode();
	// Marquee selection is an experimental player command. Never let it take
	// control away from another tactical state machine or an in-progress move.
	if (!box_selection_enabled || !isGameMode() || deployment_mode || enemy_turn_running || panic_turn_running ||
		reaction_fire_active || !reaction_fire_queue.empty() || group_move_active)
		return -1;

	active_group = 0;
	box_group_units.clear();

	for (auto* u : units)
	{
		if (!u || !u->unit || u->is_enemy || u->isDead() || !u->isActive() ||
			u->hide || !u->coor.IsSelected())
			continue;
		if (!show_map_cheat && u->is_visible < 2)
			continue;
		if (u->coor.x < 0 || u->coor.x >= x_size || u->coor.y < 0 || u->coor.y >= y_size)
			continue;

		const int tile_index = ConvXY(u->coor);
		if (tile_index < 0 || static_cast<size_t>(tile_index) >= tiles.size())
			continue;

		auto [tile_x, tile_y] = GetSurfPos(u->coor);
		int anchor_x = tile_x + 40 - surf_x_origin;
		int anchor_y = tile_y + 24 - surf_y_origin;
		if (tiles[tile_index].L1)
		{
			const auto* terrain_sprite = tiles[tile_index].L1;
			anchor_y = tile_y + terrain_sprite->y_ofs + terrain_sprite->y_size / 2 - surf_y_origin;
		}
		if (u->unit->isAir())
			anchor_y -= SpellUnitRec::AIR_UNIT_FLY_HEIGHT;

		if (rect.Contains(anchor_x, anchor_y))
			box_group_units.push_back(u->id);
	}

	std::sort(box_group_units.begin(), box_group_units.end());
	box_group_units.erase(std::unique(box_group_units.begin(), box_group_units.end()), box_group_units.end());
	box_group_active = !box_group_units.empty();
    if (was_group_mode && !IsGroupMode())
        RefreshIndividualUnitControls();
	return static_cast<int>(box_group_units.size());
}

// The quick panel is another way to create an existing transient group.
// Do not modify the numbered formations, AP, pathfinding or saved state.
bool SpellMap::CanQuickSelectUnit(MapUnit* u)
{
    if (!u || !u->unit || u->is_enemy || u->isDead() || !u->isActive() ||
        u->hide || !u->coor.IsSelected() || (!show_map_cheat && u->is_visible < 2))
        return false;
    return u->coor.x >= 0 && u->coor.x < x_size &&
           u->coor.y >= 0 && u->coor.y < y_size;
}

bool SpellMap::CanQuickSelectGroup()
{
    return isGameMode() && !deployment_mode && !enemy_turn_running &&
        !panic_turn_running && !reaction_fire_active && reaction_fire_queue.empty() &&
        !group_move_active && !IsQuickGroupActionRunning() &&
        !IsUnitBusy(unit_selection);
}

int SpellMap::SelectQuickUnitGroup(const std::vector<int>& ids, bool append)
{
    if (!CanQuickSelectGroup() || ids.empty())
        return -1;

    std::vector<int> members;
    const auto* previous = append ? ActiveGroupUnits() : nullptr;
    for (auto* u : units)
    {
        if (!CanQuickSelectUnit(u))
            continue;
        if (std::find(ids.begin(), ids.end(), u->id) != ids.end() ||
            (previous && std::find(previous->begin(), previous->end(), u->id) != previous->end()))
            members.push_back(u->id);
    }
    if (members.empty())
        return 0;
    std::sort(members.begin(), members.end());
    members.erase(std::unique(members.begin(), members.end()), members.end());
    active_group = 0;
    box_group_units.swap(members);
    box_group_active = true;
    InvalidateHUDbuttons();
    return static_cast<int>(box_group_units.size());
}

// Heal/repair the current selection, not the entire army. In group mode
// the individual HUD reference can be outside the group; ignore it then.
bool SpellMap::CanQuickHealUnit(MapUnit* u)
{
    if (!CanQuickSelectUnit(u) ||
        (IsGroupMode() ? !IsUnitInActiveGroup(u) : u != GetSelectedUnit()))
        return false;
    return u->CanHeal();
}

int SpellMap::CountQuickHealUnits()
{
    if (!IsLoaded() || !CanQuickSelectGroup()) return 0;
    int count = 0;
    for (auto* u : units)
        if (CanQuickHealUnit(u)) ++count;
    return count;
}

int SpellMap::HealQuickSelectedUnits()
{
    if (!IsLoaded() || !CanQuickSelectGroup()) return 0;
    int count = 0;
    for (auto* u : units)
    {
        if (!CanQuickHealUnit(u)) continue;
        // The native implementation heals wounded men or repairs damage
        // and consumes the company's entire AP pool, never reviving dead men.
        if (u->Heal() > 0) ++count;
    }
    if (count > 0)
        RefreshIndividualUnitControls(); // AP/range/HUD changed; group stays intact.
    return count;
}

bool SpellMap::IsQuickGroupActionRunning() const
{
    if (quick_group_action_ids.empty()) return false;
    for (auto* u : units)
        if (u && !u->isDead() &&
            std::find(quick_group_action_ids.begin(), quick_group_action_ids.end(), u->id) != quick_group_action_ids.end() &&
            u->action_state != MapUnit::ACTION_STATE::IDLE)
            return true;
    return false;
}

bool SpellMap::MatchesQuickGroupAction(MapUnit* u, QuickGroupAction action)
{
    if (!CanQuickSelectUnit(u) || !IsUnitInActiveGroup(u))
        return false;
    auto* rec = u->unit;
    switch (action)
    {
    case QuickGroupAction::Deploy: return rec->isActionToFortres();
    case QuickGroupAction::Undeploy: return rec->isActionFromFortres();
    case QuickGroupAction::Takeoff: return !rec->isAir() && rec->isActionTakeOff();
    case QuickGroupAction::Land: return rec->isAir() && rec->isActionLand();
    case QuickGroupAction::RadarOn: return rec->isActionToggleRadar() && !u->radar_up;
    case QuickGroupAction::RadarOff: return rec->isActionToggleRadar() && u->radar_up;
    case QuickGroupAction::TurretUp: return rec->isActionTurretUp();
    case QuickGroupAction::TurretDown: return rec->isActionTurretDown();
    }
    return false;
}

bool SpellMap::CanQuickGroupAction(MapUnit* u, QuickGroupAction action)
{
    if (!MatchesQuickGroupAction(u, action) || IsUnitBusy(u) ||
        u->panic_turns > 0 || !u->CanSpecAction() || u->unit->action_ap < 0 ||
        !u->unit->gr_base)
        return false;
    auto* rec = u->unit;
    if (action == QuickGroupAction::RadarOn || action == QuickGroupAction::RadarOff)
        return rec->gr_action && rec->action_fsu_frames > 0;

    // All other supported actions morph to a retail target record.
    if (!spelldata || !spelldata->units) return false;
    auto* next = spelldata->units->GetUnit(rec->action_params[2]);
    if (!next || !next->gr_base) return false;
    if (action == QuickGroupAction::Deploy || action == QuickGroupAction::Undeploy)
        return rec->gr_action && rec->action_fsu_frames > 0 &&
            (action != QuickGroupAction::Deploy || next->gr_aux);
    if (action == QuickGroupAction::Takeoff || action == QuickGroupAction::Land)
    {
        const int idx = ConvXY(u->coor);
        if (!IsTacticalMovementTile(u->coor) || idx < 0 ||
            static_cast<size_t>(idx) >= tiles.size()) return false;
        const bool landing = action == QuickGroupAction::Land;
        if (static_cast<bool>(next->isAir()) == landing) return false;
        // Same landing rules as the existing tactical stance AI: open ground
        // or walkable forest, and no occupant on the destination layer.
        if (landing && tiles[idx].flags != 0 &&
            !(tiles[idx].flags == 0x90 && next->isWalk())) return false;
        for (auto* other : units)
            if (other && other != u && other->unit && !other->isDead() &&
                other->coor == u->coor &&
                static_cast<bool>(other->unit->isAir()) == static_cast<bool>(next->isAir()))
                return false;
    }
    return true;
}

std::pair<int,int> SpellMap::GetQuickGroupActionCounts(QuickGroupAction action)
{
    int ready = 0, total = 0;
    const bool allow = CanQuickSelectGroup();
    for (auto* u : units)
        if (MatchesQuickGroupAction(u, action))
        {
            ++total;
            if (allow && CanQuickGroupAction(u, action)) ++ready;
        }
    return {ready, total};
}

int SpellMap::RunQuickGroupAction(QuickGroupAction action)
{
    if (!IsGroupMode() || !CanQuickSelectGroup())
        return 0;
    // Each unit uses the original AP cost and native state machine. Tick
    // already advances off-selection animation owners one at a time; don't
    // change unit_selection or issue independent movement orders.
    quick_group_action_ids.clear();
    for (auto* u : units)
    {
        if (!CanQuickGroupAction(u, action)) continue;
        switch (action)
        {
        case QuickGroupAction::Deploy: case QuickGroupAction::Undeploy:
            StartFortressAction(u); break;
        case QuickGroupAction::Takeoff: case QuickGroupAction::Land:
            StartAirAction(u); break;
        case QuickGroupAction::RadarOn: case QuickGroupAction::RadarOff:
            StartRadarAction(u); break;
        case QuickGroupAction::TurretUp: case QuickGroupAction::TurretDown:
            StartTurretAction(u); break;
        }
        quick_group_action_ids.push_back(u->id);
    }
    if (!quick_group_action_ids.empty())
    {
        unit_selection_mod = true;
        InvalidateHUDbuttons();
    }
    return static_cast<int>(quick_group_action_ids.size());
}

void SpellMap::RemoveUnitFromAllGroups(int unit_id)
{
	for (int g = 1; g <= 8; g++)
	{
		auto& v = group_units[g];
		v.erase(std::remove(v.begin(), v.end(), unit_id), v.end());
	}
	box_group_units.erase(std::remove(box_group_units.begin(), box_group_units.end(), unit_id), box_group_units.end());
	if (box_group_units.empty())
		box_group_active = false;
	group_move_units.erase(std::remove(group_move_units.begin(), group_move_units.end(), unit_id), group_move_units.end());
}

void SpellMap::StopGroupMoveCommand(bool stop_current_unit)
{
	if (stop_current_unit && group_move_unit_id >= 0)
	{
		MapUnit* u = GetUnit(group_move_unit_id);
		if (u && u->move_state != MapUnit::MOVE_STATE::IDLE)
		{
			LockMap();
			u->move_nodes.clear();
			u->move_step = 0;
			u->move_presentation_phase = 0;
			u->move_state = MapUnit::MOVE_STATE::IDLE;
			u->in_animation = nullptr;
			u->frame = 0;
			u->PlayStop();
			u->was_moved = true;
			ReleaseMap();
		}
	}

	group_move_active = false;
	group_move_units.clear();
	group_move_unit_id = -1;
	group_move_target = MapXY();
	group_move_reserve_one_shot = false;
}

void SpellMap::CancelActiveGroupMovement()
{
	StopGroupMoveCommand(true);
}

bool SpellMap::StartNextGroupMove()
{
	if (!group_move_active)
		return false;
	if (group_move_units.empty())
	{
		StopGroupMoveCommand(false);
		return false;
	}

	// A reaction shot, panic phase or Other Side turn owns the tactical state
	// machine.  Keep the group command pending and resume it afterwards.
	if (enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty())
		return true;

	// Wait until the member currently animated by the normal movement state
	// machine has completely finished.  If it died, GetUnit() returns null and
	// we simply continue with the remaining members.
	if (group_move_unit_id >= 0)
	{
		MapUnit* current = GetUnit(group_move_unit_id);
		if (current && IsUnitBusy(current))
			return true;
		group_move_unit_id = -1;
	}

	std::vector<MapUnit*> members;
	members.reserve(group_move_units.size());
	for (int id : group_move_units)
	{
		MapUnit* u = GetUnit(id);
		if (!u || u->is_enemy || u->isDead())
			continue;
		members.push_back(u);
	}

	// The EN executable builds [unit,distance] records and qsorts them before
	// looking for the next member that can start moving.  0x75650 uses the
	// original staggered-map integer distance, not Euclidean screen distance.
	auto en_group_distance = [&](MapUnit* u) -> int
	{
		if (!u || !u->coor.IsSelected() || !group_move_target.IsSelected() || x_size <= 0)
			return INT_MAX;

		int a = u->coor.y * x_size + u->coor.x;
		int b = group_move_target.y * x_size + group_move_target.x;
		int y1 = a / x_size, x1 = a % x_size;
		int y2 = b / x_size, x2 = b % x_size;

		if ((y1 & 1) == (y2 & 1))
			return std::abs(y2 - y1) / 2 + std::abs(x2 - x1);

		// This is the odd/even-row branch from SPELCROS.EXE 0x75650.
		if (y2 & 1)
		{
			std::swap(y1, y2);
			std::swap(x1, x2);
		}
		if (x1 > x2)
			return std::abs(y1 - y2) / 2 + (x1 - x2);
		return std::abs(y1 - y2) / 2 + (x2 - x1) + 1;
	};

    // Preserve a queued group command while members are finishing takeoff/
    // landing. Otherwise they are silently skipped when StartNextGroupMove
    // builds its movement-ready list (#161).
    bool pendingMemberAction = false;
    for (const MapUnit* member : members)
        if (member->action_state != MapUnit::ACTION_STATE::IDLE)
        {
            pendingMemberAction = true;
            break;
        }
    if (spellcross_tactical::WaitForGroupMemberActions(
        group_move_active, group_move_unit_id >= 0, pendingMemberAction))
        return true;

	std::stable_sort(members.begin(), members.end(),
		[&](MapUnit* a, MapUnit* b)
		{
			const int da = en_group_distance(a);
			const int db = en_group_distance(b);
			if (da != db) return da < db;
			return a->id < b->id;
		});

	for (MapUnit* u : members)
	{
		if (!u->isActive() || u->radar_up || IsUnitBusy(u))
			continue;
		if (u->paralyze_turns > 0 || u->freeze_turns > 0 || u->action_points <= 0)
			continue;

		int budget = u->action_points;
		if (group_move_reserve_one_shot)
		{
			const int shot_ap = u->GetAPperFire();
			if (shot_ap > 0)
				budget -= shot_ap;
		}
		if (budget <= 0)
			continue;

		// Group destination may lie far beyond this round's AP.  Find the real
		// route first, then keep only the prefix affordable this round.  Other
		// group members remain ordinary blockers; the next member is replanned
		// only after this one has physically moved away.
		HaltUnitRanging(true);
		auto path = unit_range->FindPathToward(u, group_move_target);
		ResumeUnitRanging(false);

		if (path.size() < 2)
			continue;

		int last = 0;
		for (int i = 1; i < (int)path.size(); ++i)
		{
			if (path[i].g_cost > budget)
				break;
			last = i;
		}
		if (last <= 0)
			continue;

		LockMap();
		u->move_nodes.clear();
		u->move_step = 0;
		u->move_presentation_phase = 0;
		for (int i = 1; i <= last; ++i)
			u->move_nodes.push_back(path[i]);
		u->move_state = MapUnit::MOVE_STATE::TURRET;
		u->ClearDigLevel();
		u->ResetTurnsCounter();

		// The ordinary single-unit movement state machine is intentionally reused
		// verbatim.  This avoids the parallel duplicate that previously diverged
		// from reaction fire, events, teleport and visibility handling.
		unit_selection = u;
		unit_selection_mod = true;
		g_attack_map_dirty_for = u;
		group_move_unit_id = u->id;
        // First solo click after group exit must not use this unit's old
        // range result (or the previous group member's range result).
        g_move_range_dirty_for = u;
		InvalidateHUDbuttons();
		ReleaseMap();
		return true;
	}

	// No member can make another legal step with its remaining AP.  The group
	// remains selected, exactly as in the EN version; only this move command ends.
	StopGroupMoveCommand(false);
	return false;
}

void SpellMap::AddAllUnitsToActiveGroup()
{
	if (!IsGroupMode() || group_move_active)
		return;

	if (box_group_active)
		box_group_units.clear();

	for (auto* u : units)
	{
		if (!u || u->is_enemy || u->isDead())
			continue;
		if (box_group_active)
			box_group_units.push_back(u->id);
		else
		{
			RemoveUnitFromAllGroups(u->id);
			group_units[active_group].push_back(u->id);
		}
	}
	if (box_group_active)
		box_group_active = !box_group_units.empty();
}

void SpellMap::ToggleUnitInActiveGroup(MapUnit* u)
{
	if (!u || !IsGroupMode() || group_move_active || u->is_enemy || u->isDead())
		return;

	auto& v = box_group_active ? box_group_units : group_units[active_group];
	auto it = std::find(v.begin(), v.end(), u->id);
	if (it != v.end())
	{
		v.erase(it);
		if (box_group_active && v.empty())
        {
			box_group_active = false;
            if (!IsGroupMode())
                RefreshIndividualUnitControls();
        }
		return;
	}

	if (!box_group_active)
		RemoveUnitFromAllGroups(u->id);
	v.push_back(u->id);
}
