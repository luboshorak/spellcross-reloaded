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


using spellcross_map_detail::g_attack_map_dirty_for;
using spellcross_map_detail::g_move_range_dirty_for;
using spellcross_map_detail::UpdateEnemyVisibilityFromPlayerView;
using spellcross_map_detail::FinishTemporaryEnemyReveal;

// timer tick - update of palettes and animations
int SpellMap::Tick()
{
	if (!this->IsLoaded())
		return(0);

	int update = false;
    // The animation owner IDs are independent of group membership. Changing
    // numbered slots must not release the batch's tactical input guard.
    if (!quick_group_action_ids.empty() && !IsQuickGroupActionRunning())
    {
        quick_group_action_ids.clear();
        InvalidateHUDbuttons();
        update = true;
    }

	static int tick_250ms_div;
	tick_250ms_div++;
	if (tick_250ms_div >= 25)
		tick_250ms_div = 0;
	int tick_250ms = (tick_250ms_div == 0);

	static int tick_100ms_div;
	tick_100ms_div++;
	if (tick_100ms_div >= 10)
		tick_100ms_div = 0;
	int tick_100ms = (tick_100ms_div == 0);

	static int tick_40ms_div;
	tick_40ms_div++;
	if (tick_40ms_div >= 4)
		tick_40ms_div = 0;
	int tick_40ms = (tick_40ms_div == 0);

	static int tick_30ms_div;
	tick_30ms_div++;
	if (tick_30ms_div >= 3)
		tick_30ms_div = 0;
	int tick_30ms = (tick_30ms_div == 0);

	if (tick_250ms)
	{
		// selection blinking
		sel_blink_state = !sel_blink_state;
	}

	if (tick_100ms)
	{
		LockMap();

		// cycle water palette
		uint8_t water[10][3];
		std::memcpy((void*)water, (void*)&pal[240][0], 10 * 3);
		std::memcpy((void*)&pal[240][0], (void*)&water[1][0], 9 * 3);
		std::memcpy((void*)&pal[249][0], (void*)&water[0][0], 1 * 3);

		// animate L3 animations
		for (int k = 0; k < L3.size(); k++)
		{
			MapLayer3* anm = &L3[k];
			// cycle through frames
			anm->frame_ofs++;
			if (anm->frame_ofs >= anm->frame_limit)
				anm->frame_ofs = 0;
		}

		// animate L4 animations
		for (int k = 0; k < L4.size(); k++)
		{
			MapLayer4* pnm = &L4[k];
			// cycle through frames
			const int limit = pnm_frame_rules::limit(pnm->frame_limit, pnm->anim ? pnm->anim->frames.size() : 0);
			pnm->frame_ofs = pnm_frame_rules::advance(pnm->frame_ofs, limit);
		}

		// animate unit pointer
		const int pointer_limit = pnm_frame_rules::limit(pnm_sipka.frame_limit, pnm_sipka.anim ? pnm_sipka.anim->frames.size() : 0);
		pnm_sipka.frame_ofs = pnm_frame_rules::advance(pnm_sipka.frame_ofs, pointer_limit);

		update = true;

		ReleaseMap();
	}


	// === Random map sounds ===
	static int rnd_sound_delay = 0;
	static chrono::steady_clock::time_point ref_time = std::chrono::high_resolution_clock::now();
	auto now_time = std::chrono::high_resolution_clock::now();
	auto duration = std::chrono::duration_cast<std::chrono::seconds>(now_time - ref_time).count();
	if (!m_headless_replay && duration >= rnd_sound_delay)
	{
		LockMap();
		if (rnd_sound_delay && sounds && sounds->sounds.size())
		{
			// play some sound			
			double left_vol;
			double right_vol;
			auto sound = GetRandomSound(&left_vol, &right_vol);
			if (sound && sound->GetSample())
			{
				auto sound_obj = new SpellSound(spelldata->sounds->channels, sound->GetSample());
				sound_obj->SetPanning(left_vol, right_vol);
				sound_obj->Play(true);
			}
		}
		rnd_sound_delay = rand() % 20;
		ref_time = std::chrono::high_resolution_clock::now();
		ReleaseMap();
	}

	// === Update loop sound volumes ===
	if (tick_100ms && sounds)
	{
		LockMap();
		sounds->UpdateVolumes(xs_ofs, ys_ofs, xs_size, ys_size);
		ReleaseMap();
	}

	// get ref. unit
	auto* unit = GetSelectedUnit();

	// === Defensive/opportunity fire driver ===
	// This is deliberately outside the enemy-turn driver: the original game uses
	// the same mechanism in both directions.  A queued reaction interrupts the
	// mover, plays all eligible defensive shots, then restores the interrupted
	// selection so movement can continue from the exact same state.
	if (isGameMode())
	{
		if (!reaction_fire_active && !reaction_fire_queue.empty())
		{
			ProcessReactionFire();
			unit = GetSelectedUnit();
		}
		else if (reaction_fire_active && (!unit || !IsUnitBusy(unit)))
		{
			if (!reaction_fire_queue.empty())
			{
				ProcessReactionFire();
				unit = GetSelectedUnit();
			}

			// No more valid shots: return control to the unit/action that was
			// interrupted.  The mover may have died during defensive fire.
			if (reaction_fire_active && reaction_fire_queue.empty() && (!unit || !IsUnitBusy(unit)))
			{
				MapUnit* restore = reaction_fire_restore_selection;
				reaction_fire_active = false;
				reaction_fire_restore_selection = nullptr;
				if (!_ptr_in_units_list(units, restore) || (restore && restore->isDead()))
					restore = nullptr;
				unit_selection = restore;
				unit_selection_mod = true;
				g_attack_map_dirty_for = restore;
				// Damage, AP and occupancy may have changed during the volley.
				// Flush the shared movement range before the next player click,
				// just as SelectUnit does for an ordinary selection change.
				g_move_range_dirty_for = restore;
				unit = restore;
				InvalidateHUDbuttons();
			}
		}
	}

	// === Enemy turn driver ===
	if (enemy_turn_running && !reaction_fire_active && reaction_fire_queue.empty())
	{
		int safety = 0;
		// If no unit is currently animating, schedule the next enemy action.
		// Reaction candidates are generated per movement tile by the common unit
		// movement state machine, not here after an arbitrary completed action.
		while (enemy_turn_running && (!unit || !IsUnitBusy(unit)) && safety < 50)
		{
			if (!EnemyTurnStep())
			{
				EndEnemyTurn();
				break;
			}

			unit = GetSelectedUnit();
			safety++;
		}
	}

	// FIX: EndEnemyTurn() changes selection, but local 'unit' can still point to an enemy.
	// Refresh it so player can act immediately without �reclick�.
	unit = GetSelectedUnit();

	// === Panic turn driver ===
	if (panic_turn_running)
	{
		int safety = 0;
		// if no unit is currently animating, schedule next panic action
		while (panic_turn_running && (!unit || !IsUnitBusy(unit)) && safety < 50)
		{
			if (!PanicTurnStep())
			{
				// no more panic actions -> back to player
				EndPanicTurn();
				break;
			}
			unit = GetSelectedUnit();
			safety++;
		}
	}

	// refresh selection after panic turn
	unit = GetSelectedUnit();

	// === Game over check: player has no units left in game mode ===
	if (isGameMode())
	{
		bool any_player = false;
		for (auto* u : units)
		{
			if (u && !u->is_enemy)
			{
				any_player = true;
				break;
			}
		}
		if (!any_player)
		{
			// stop any running enemy phase
			if (enemy_turn_running)
				EndEnemyTurn();
			CheckCommanderDeathNotifications();
			if (m_msg_creator && !m_commander_death_queue.empty())
				return(true);
			// Trigger mission end BEFORE disabling game mode
			// (CheckAndTriggerMissionEnd requires game mode to be active)
			CheckAndTriggerMissionEnd();
			SetGameMode(0);
			unit_selection = NULL;
			unit_selection_mod = true;
			InvalidateHUDbuttons();
			return(true);
		}
	}

	// === EN sequential group movement driver ===
	// The original English build advances one group member through the normal
	// movement state machine, then replans the next member against the new map
	// occupancy.  Drive that command before the no-selection fast path because
	// a killed/removed mover may temporarily leave unit_selection null.
	if (isGameMode() && group_move_active &&
		!enemy_turn_running && !panic_turn_running &&
		!reaction_fire_active && reaction_fire_queue.empty())
	{
		StartNextGroupMove();
		unit = GetSelectedUnit();
	}

	// Tactical actions belong to their original owner even after the player
	// selects a different company. Finish its rocket flight, takeoff/landing,
	// and other pending animation before advancing a newer selected action.
	// This prevents lost MLRS impacts and stranded mobile infantry (#161, #164).
	// Keep the player's selection/HUD unchanged; only this Tick's local owner
	// changes. Enemy, panic and reaction sequences keep their own driver.
	if (isGameMode() && !enemy_turn_running && !panic_turn_running &&
		!reaction_fire_active && reaction_fire_queue.empty() &&
		(!group_move_active || group_move_unit_id < 0))
	{
		for (auto* owner : units)
		{
			if (!owner || owner == unit)
				continue;
			const spellcross_tactical::PendingUnitAnimation pending{
				!owner->isDead(),
				static_cast<bool>(owner->is_enemy),
				owner->move_state != MapUnit::MOVE_STATE::IDLE,
				owner->attack_state != MapUnit::ATTACK_STATE::IDLE,
				owner->action_state != MapUnit::ACTION_STATE::IDLE,
				owner->attack_target != nullptr,
				static_cast<bool>(owner->attack_target_obj.IsSelected())
			};
			if (!spellcross_tactical::ShouldAdvanceBackgroundAnimation(pending))
				continue;
			// A target in the HIT state but with no attack of its own is
			// advanced by its attacker, never as a separate attack owner.
			unit = owner;
			break;
		}
	}

	if (!unit)
	{
		// A finished objective must be allowed to advance the mission even when
		// no tactical unit is currently selected.  The old early return here
		// skipped the common end-of-tick event/mission-end processing entirely.
		// Result: the player could see the final mission text, but the result
		// screen was not queued until some later click selected a unit.
		//
		// Keep the no-selection fast path, but run the presentation-independent
		// mission finalisation first.  This is especially important after a
		// message box closes and after loading a tactical save with no selection.
		const size_t beforeCleanup = units.size();
		CleanupDeadUnits();
		if (units.size() != beforeCleanup)
		{
			update = true;
			if (unit_view)
			{
				unit_view->PrepareUnitsViewMask(true);
				if (isGameMode())
				{
					unit_view->ClearUnitsView(ViewRange::ClearMode::HIDE, true);
					unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, true);
					unit_view->WaitIdle();
				}
			}
		}

		if (m_start_text_pending && m_msg_creator && m_msg_checker && !m_msg_checker())
		{
			m_start_text_pending = false;
			if (spelldata && spelldata->texts && !params.start_text.empty())
			{
				SpellTextRec* start_txt = spelldata->texts->GetText(params.start_text);
				if (start_txt)
					m_msg_creator(start_txt, false, NULL);
			}
		}

		CheckCommanderDeathNotifications();
		ProcEventsList(event_list);
		CheckObjectiveNotifications();
		CheckAndTriggerMissionEnd();
		return(update);
	}

	

// === Unit state machine ===
	LockMap();

	// Presentation uses the player's fog-of-war mask. The simulation must
	// always process the real path regardless of what the player can see.
	auto movement_visible_to_player = [&](const MapUnit* mover) -> bool
	{
		if (!mover || !isGameMode() || !mover->is_enemy)
			return true;
		if (!unit_view)
			return true; // invalid vision state: retain normal presentation

		const int index = ConvXY(mover->coor.x, mover->coor.y);
		unit_view->ResultLock(true);
		const bool valid_mask = unit_view->view.size() == (size_t)(x_size * y_size);
		const bool visible = valid_mask && index >= 0 &&
			(size_t)index < unit_view->view.size() && unit_view->view[index] == 2;
		unit_view->ResultLock(false);
		return !valid_mask || visible;
	};

	// A route can become obstructed after A* plans it (AI moves, summons,
	// mission events). Never permit two units of the same map layer to overlap.
	// Different layers (air/ground) may legitimately share a tile.
	auto movement_tile_is_free = [&](MapUnit* mover, MapXY pos) -> bool
	{
		if (!mover || !mover->unit || !pos.IsSelected() ||
			pos.x >= x_size || pos.y >= y_size)
			return false;
		const int idx = ConvXY(pos.x, pos.y);
		if (idx < 0 || (size_t)idx >= Lunit.size())
			return false;
		for (MapUnit* occupant = Lunit[idx]; occupant; occupant = occupant->next)
			if (occupant != mover && occupant->unit &&
				occupant->unit->isAir() == mover->unit->isAir())
				return false;
		return true;
	};
	auto abort_blocked_movement = [&](MapUnit* mover)
	{
		// The start-of-movement snapshot excludes this mover; put its view
		// back before returning the state machine to IDLE.
		unit_view->RestoreUnitsView(mover->is_enemy);
		if (!mover->is_enemy)
		{
			unit_view->AddUnitView(mover, ViewRange::ClearMode::NONE);
		}
		else
			UpdateEnemyVisibilityFromPlayerView(this, unit_view, mover, nullptr);
		mover->PlayStop();
		mover->move_nodes.clear();
		mover->move_step = 0;
		mover->move_presentation_phase = 0;
		mover->move_state = MapUnit::MOVE_STATE::IDLE;
		mover->in_animation = nullptr;
		mover->frame = 0;
		mover->was_moved = true;
	};

	if (unit->move_state != MapUnit::MOVE_STATE::IDLE)
	{
		// === UNIT MOVEMENT ===

		//unit_action_lock.lock();

		if (unit->unit->usingTeleportMove())
		{
			// --- teleport move mode:

			if (unit->move_state == MapUnit::MOVE_STATE::TURRET)
			{
				// turn unit to match teleport animation
				int azim_count = unit->unit->gr_base->stat.azimuths;
				int delta_azim = mod(0x0A - unit->azimuth + azim_count / 2, azim_count) - azim_count / 2;
				if (enemy_turn_running && unit->is_enemy && !movement_visible_to_player(unit))
				{
					// A hidden teleport does not spend presentation ticks turning.
					unit->azimuth = mod(0x0A, azim_count);
					delta_azim = 0;
				}
				if (delta_azim == 0)
				{
					// aligned: done										
					unit->frame = -1;
					unit->move_state = MapUnit::MOVE_STATE::TELEPORT_IN;
				}
				else if (delta_azim > 0)
					unit->azimuth++;
				else
					unit->azimuth--;
				if (unit->azimuth < 0)
					unit->azimuth += azim_count;
				else if (unit->azimuth >= azim_count)
					unit->azimuth -= azim_count;

				update = true;
			}
			else if (unit->move_state == MapUnit::MOVE_STATE::TELEPORT_IN &&
				(tick_30ms || (enemy_turn_running && unit->is_enemy && !movement_visible_to_player(unit))))
			{
				// play teleport animation

				if (unit->frame < 0)
				{
					// start animation				
					unit->in_animation = unit->unit->gr_action;
					unit->azimuth = 0; // animation has no azimuth!

					// Do not start sound for a teleport hidden from the player.
					if (movement_visible_to_player(unit))
						unit->PlayMove();

					// update view of all but this unit:
					unit_view->ClearUnitsView();
					unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, true, unit);
					unit_view->StoreUnitsView(true);
					if (!unit->is_enemy)
					{
						unit_view->AddUnitView(unit);
						// Finish the departure observation BEFORE changing coordinates.
						unit_view->WaitIdle();
					}

					// go directly to last step
					unit->move_step = unit->move_nodes.size() - 1;
				}

				// Skip hidden departure animation, but keep its logical landing.
				if (enemy_turn_running && unit->is_enemy && !movement_visible_to_player(unit))
					unit->frame = unit->in_animation->anim.frames - 1;
				unit->frame++;
				if (unit->frame >= unit->in_animation->anim.frames)
				{
					// unit disappeared:

					// move unit
					const bool departure_presented = movement_visible_to_player(unit);
					auto next_pos = unit->move_nodes[unit->move_step];
					if (!movement_tile_is_free(unit, next_pos.pos))
					{
						// Another unit reached the landing tile since path planning.
						abort_blocked_movement(unit);
					}
					else
					{
						unit->action_points -= (next_pos.g_cost - 0);
						unit->coor = next_pos.pos;

						// stop move sound
						unit->PlayStop();

						SortUnits();
						if (unit->is_enemy)
							UpdateEnemyVisibilityFromPlayerView(this, unit_view, unit, nullptr);
						// A hidden departure may land in sight: show the arrival.
						if (enemy_turn_running && unit->is_enemy && !departure_presented &&
							movement_visible_to_player(unit))
							unit->PlayMove();

						unit->move_state = MapUnit::MOVE_STATE::TELEPORT_OUT;
					}
				}

				update = true;
			}
			if (unit->move_state == MapUnit::MOVE_STATE::TELEPORT_OUT &&
				(tick_30ms || (enemy_turn_running && unit->is_enemy && !movement_visible_to_player(unit))))
			{
				// Hidden arrivals finish immediately; visible ones still animate.
				if (enemy_turn_running && unit->is_enemy && !movement_visible_to_player(unit))
					unit->frame = 0;
				unit->frame--;
				if (unit->frame < 0)
				{
					// unit again visible:					

					// update this unit view
					unit_view->RestoreUnitsView(unit->is_enemy);
					SpellMapEventsList events;
					int new_contact;
					if (!unit->is_enemy)
					{
						unit_view->AddUnitView(unit, ViewRange::ClearMode::NONE, &new_contact, &events);
					}
					else
					{
						new_contact = 0;
						UpdateEnemyVisibilityFromPlayerView(this, unit_view, unit, nullptr);
					}
					const bool contact_interrupt = spellcross_tactical::InterruptPlayerMovementOnContact(
						isGameMode(), unit->is_enemy, panic_turn_running, new_contact != 0);
					// append events
					event_list.insert(event_list.end(), events.begin(), events.end());

					// check and append TransportUnit/SaveUnit events
					for (auto& trig_event : unit->trig_events)
						if (trig_event->CheckUnitInPos(true))
							event_list.push_back(trig_event);

					if (isGameMode())
						CheckReactionFire(unit, MapXY());

					// done
					unit->PlayStop(); // also stop audio started on a visible arrival
					if (contact_interrupt)
					{
						unit->PlayContact();
						if (group_move_active)
							StopGroupMoveCommand(false);
					}
					unit->in_animation = NULL;
					unit->azimuth = 0x0A; // azimuth matching teleport animation which has only one azimumth
					unit->move_nodes.clear();
					unit->was_moved = true; // this will force range recalculation
					unit->move_state = MapUnit::MOVE_STATE::IDLE;
				}

				update = true;
			}

		}
		else
		{
			if (unit->move_state == MapUnit::MOVE_STATE::TURRET)
			{
				// turret allign:
				if (unit->unit->hasTurret())
				{
					// has turret: align it first with rest of vehicle

					unit->move_state = MapUnit::MOVE_STATE::MOVE;
					unit->move_step = 0;
					unit->move_presentation_phase = 0;
				}
				else
				{
					// no turret: skip step
					unit->move_state = MapUnit::MOVE_STATE::MOVE;
					unit->move_step = 0;
					unit->move_presentation_phase = 0;
				}

			}
			else if (unit->move_state == MapUnit::MOVE_STATE::MOVE)
			{
				// Fast-forward only hidden enemies. Every tile retains all normal
				// simulation, reaction-fire and script-event checks.
				constexpr int MAX_HIDDEN_STEPS_PER_TICK = 32;
				int steps_this_tick = 0;
				bool presented_after_step = true;
				while (unit->move_state == MapUnit::MOVE_STATE::MOVE &&
					steps_this_tick < MAX_HIDDEN_STEPS_PER_TICK)
				{
					const bool presented_before_step = movement_visible_to_player(unit);
					const size_t event_count_before_step = event_list.size();
                    if (unit->move_step >= unit->move_nodes.size())
                    {
                        abort_blocked_movement(unit);
                        break;
                    }
                    const auto next_pos = unit->move_nodes[unit->move_step];
                    // Only interpolate between two currently visible enemy tiles.
                    // Hidden crossings keep the existing fast logical path and
                    // must not leak direction, destination or sound to the player.
                    bool destination_visible = true;
                    if (unit->is_enemy && isGameMode())
                    {
                        const int destination_index = ConvXY(next_pos.pos.x, next_pos.pos.y);
                        unit_view->ResultLock(true);
                        destination_visible = destination_index >= 0 &&
                            static_cast<size_t>(destination_index) < unit_view->view.size() &&
                            unit_view->view[destination_index] == 2;
                        unit_view->ResultLock(false);
                    }
                    const auto mode = spellcross_tactical::movement::Current(unit->is_enemy);
                    const bool interpolate = spellcross_tactical::movement::ShouldInterpolate(
                        mode, isGameMode(), presented_before_step &&
                        (!unit->is_enemy || (!unit->hide && unit->is_visible == 2)),
                        destination_visible);
                    if (interpolate && !tick_30ms)
                        break;

				if (unit->move_step == 0 && unit->move_presentation_phase == 0)
				{
					// first step:

					// Presentation is optional; the logical move is not.
					if (presented_before_step)
						unit->PlayMove();
					unit->frame = -1;
					unit->in_animation = nullptr;

					// update view of all but this unit:
					unit_view->ClearUnitsView();
					unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, true, unit);
					unit_view->StoreUnitsView(true);
					if (!unit->is_enemy)
					{
						unit_view->AddUnitView(unit);
						// Finish the departure observation BEFORE changing coordinates.
						unit_view->WaitIdle();
					}

				}

				auto this_pos = unit->coor;

				int ap_prev = 0;
				if (unit->move_step)
					ap_prev = unit->move_nodes[unit->move_step - 1].g_cost;

				if (!movement_tile_is_free(unit, next_pos.pos))
				{
					// Stop before spending AP or overwriting an occupied tile.
					abort_blocked_movement(unit);
					break;
				}
                // Presentation progresses independently of the real tile step.
                // Recheck occupancy every substep; commit exactly once at arrival.
                if (interpolate)
                {
                    unit->move_presentation_phase = spellcross_tactical::movement::Advance(
                        unit->move_presentation_phase, mode);
                    if (unit->move_presentation_phase < spellcross_tactical::movement::TilePhase)
                    {
                        const double direction = this_pos.Angle(next_pos.pos);
                        auto* base = unit->unit->gr_base;
                        if (base->anim.frames)
                        {
                            if (unit->in_animation != base)
                            {
                                unit->in_animation = base;
                                unit->frame = -1;
                            }
                            unit->azimuth = base->GetAnimAzim(direction);
                            unit->frame = (unit->frame + 1) % base->anim.frames;
                        }
                        else
                            unit->azimuth = base->GetStaticAzim(direction);
                        unit->azimuth_turret = unit->azimuth;
                        break;
                    }
                }
                unit->move_presentation_phase = 0;
				++unit->move_step;

				HaltUnitRanging(true);
				unit->action_points -= (next_pos.g_cost - ap_prev);
				unit->coor = next_pos.pos;
				ResumeUnitRanging(false);

				double azimuth = this_pos.Angle(next_pos.pos);

				// resort units in map
				unit_view->WaitIdle();
				SortUnits();

				// update this unit view
				unit_view->RestoreUnitsView(unit->is_enemy);
				SpellMapEventsList events;
				int new_contact = 0;
				if (!unit->is_enemy)
				{
					unit_view->AddUnitView(unit, ViewRange::ClearMode::NONE, &new_contact, &events);
				}
				else
				{
					UpdateEnemyVisibilityFromPlayerView(this, unit_view, unit, nullptr);
				}
				const bool contact_interrupt = spellcross_tactical::InterruptPlayerMovementOnContact(
					isGameMode(), unit->is_enemy, panic_turn_running, new_contact != 0);
				// append eventual events
				event_list.insert(event_list.end(), events.begin(), events.end());

				// check and append TransportUnit/SaveUnit events
				for (auto& trig_event : unit->trig_events)
					if (trig_event->CheckUnitInPos(true))
						event_list.push_back(trig_event);

				// Evaluate symmetric defensive fire on this exact movement step.
				if (isGameMode())
					CheckReactionFire(unit, this_pos);

				presented_after_step = movement_visible_to_player(unit);
				const bool movement_finished = contact_interrupt ||
					unit->move_step >= unit->move_nodes.size();

				// Sounds and animations exist only while the mover is seen.
				if (unit->is_enemy && presented_after_step != presented_before_step)
				{
					if (presented_after_step && !movement_finished)
						unit->PlayMove();
					else
						unit->PlayStop();
				}
				if (presented_after_step && unit->unit->gr_base->anim.frames)
				{
					if (!unit->in_animation)
						unit->frame = -1;
					unit->in_animation = unit->unit->gr_base;
				}
				else
				{
					unit->in_animation = nullptr;
					unit->frame = 0;
				}

				if (unit->in_animation)
				{
					// animated move
					unit->azimuth = unit->unit->gr_base->GetAnimAzim(azimuth);
					unit->frame++;
					if (unit->frame >= unit->in_animation->anim.frames)
						unit->frame = 0;
				}
				else
				{
					// static
					unit->azimuth = unit->unit->gr_base->GetStaticAzim(azimuth);
				}
				unit->azimuth_turret = unit->azimuth;

				// Retail checks the contact stop flag after each real step (0x4caac).
				// Reaction and script checks above still execute; no untraversed AP.
				if (movement_finished)
				{
					// movement done:
					unit->move_state = MapUnit::MOVE_STATE::IDLE;
					unit->move_nodes.clear();
					unit->move_step = 0;
					unit->move_presentation_phase = 0;
					unit->was_moved = true; // this will force range recalculation

					// stop move sound (async - this is just flag to shut donw in next sound frame)
					unit->PlayStop();
					if (contact_interrupt)
					{
						unit->PlayContact();
						// Group movement is a Reloaded extension. Stop the queue too.
						if (group_move_active)
							StopGroupMoveCommand(false);
					}

					// stop animation (switch to static)
					unit->in_animation = NULL;
					unit->azimuth = unit->unit->gr_base->GetStaticAzim(azimuth);
					unit->frame = 0;
				}

					++steps_this_tick;
					// Yield on contact, defensive-fire, scripted events or after
					// any visible step. Never batch presentation or interrupts.
					if (!enemy_turn_running || !unit->is_enemy ||
						presented_before_step || presented_after_step ||
						reaction_fire_active || !reaction_fire_queue.empty() ||
						event_count_before_step != 0 ||
						event_list.size() != event_count_before_step)
						break;
				}
			}

			update = true;
		}

		//unit_action_lock.unlock();


	}
	else if (unit->attack_state != MapUnit::ATTACK_STATE::IDLE)
	{
		// === UNIT ATTACK ===

		// attack_target is a raw pointer because the original state machine keeps
		// it across multiple animation ticks.  Never dereference it unless the
		// target still belongs to the tactical roster.  External events/removals
		// are allowed to invalidate a target between ticks.
		MapUnit* target = unit->attack_target;
		if (target && (!_ptr_in_units_list(units, target) || !target->unit))
		{
			AbortAttackOnMissingTarget(unit);
			update = true;
		}
		else if (!target && ConvXY(unit->attack_target_obj) < 0)
		{
			// A unit-target attack may lose its target asynchronously (cleanup/event/
			// reaction fire).  attack_target_obj is only valid for real map-object
			// attacks; for unit attacks it is deliberately Clear() == (-1,-1).
			// Never reinterpret that sentinel as tiles[-1].
			AbortAttackOnMissingTarget(unit);
			update = true;
		}
		else
		{
			// target unit/position
			MapXY target_pos = (target) ? (target->coor) : (unit->attack_target_obj);
			int target_mxy = ConvXY(target_pos);
			auto* target_obj = &tiles[target_mxy];

		auto* sprite = tiles[ConvXY(unit->coor)].L1;
		int slope_id = sprite->GetSlope() - 'A';

		if (unit->attack_state == MapUnit::ATTACK_STATE::DIR)
		{
			// determining fire azimuth (determined during render)

			//unit->projectile_angle = GetUnitsAngle(unit,target);
			//unit->unit_angle = GetUnitsAngle(unit,target);//unit->coor.Angle(target->coor);
			unit->unit_angle = unit->coor.Angle(target_pos);
			unit->attack_angle = unit->unit_angle;
			//unit->attack_angle = GetUnitsAngle(unit,target);
			if (unit->unit->isMLRS())
			{
				unit->unit_angle -= 90.0;
				unit->attack_angle -= 90.0;
			}
			unit->attack_dist = unit->coor.Distance(target_pos);
			unit->attack_state = MapUnit::ATTACK_STATE::TURN;

			// play move sound when rotating unit (async)
			if (!unit->unit->hasTurret())
				unit->PlayMove();

		}
		else if (unit->attack_state == MapUnit::ATTACK_STATE::TURN && tick_40ms_div)
		{
			// turning unit or turret to direction:

			// turret allign:
			if (unit->unit->hasTurret())
			{
				// has turret:

				// rotate turret to the target				
				//int target_azimuth = unit->unit->gr_aux->GetStaticFireAzim(slope_id, unit->unit_angle);
				int target_azimuth = unit->unit->gr_aux->GetStaticAzim(unit->unit_angle);
				int azim_count = unit->unit->gr_base->stat.azimuths;
				int delta_azim = mod(target_azimuth - unit->azimuth_turret + azim_count / 2, azim_count) - azim_count / 2;
				if (delta_azim == 0)
				{
					// aligned: done
					unit->attack_state = MapUnit::ATTACK_STATE::SHOT;
				}
				else if (delta_azim > 0)
					unit->azimuth_turret++;
				else
					unit->azimuth_turret--;
				if (unit->azimuth_turret < 0)
					unit->azimuth_turret += azim_count;
				else if (unit->azimuth_turret >= azim_count)
					unit->azimuth_turret -= azim_count;

			}
			else
			{
				// no turret: rotate whole unit

				// rotate turrent to the target				
				//int target_azimuth = unit->unit->gr_base->GetStaticFireAzim(slope_id,unit->unit_angle);
				int target_azimuth = unit->unit->gr_base->GetStaticAzim(unit->unit_angle);
				auto* shot_anim = unit->GetShotAnim(target, &unit->frame_stop);
				if (shot_anim)
					target_azimuth = shot_anim->GetAnimAzim(unit->unit_angle);
				int azim_count = unit->unit->gr_base->stat.azimuths;
				int delta_azim = mod(target_azimuth - unit->azimuth + azim_count / 2, azim_count) - azim_count / 2;
				if (delta_azim == 0)
				{
					// aligned: done
					unit->attack_state = MapUnit::ATTACK_STATE::SHOT;

					// stop rotation sound
					unit->PlayStop();
				}
				else if (delta_azim > 0)
					unit->azimuth++;
				else
					unit->azimuth--;
				if (unit->azimuth < 0)
					unit->azimuth += azim_count;
				else if (unit->azimuth >= azim_count)
					unit->azimuth -= azim_count;

			}

			update = true;
		}
		else if (unit->attack_state == MapUnit::ATTACK_STATE::SHOT && tick_30ms)
		{
			// shot anim running:

			if (unit->frame == 0)
			{
				// start shot animation:

				unit->in_animation = unit->GetShotAnim(target, &unit->frame_stop);
				if (unit->in_animation)
					unit->azimuth = unit->in_animation->GetAnimAzim(unit->unit_angle);

				// play shot sound (async)
				unit->PlayFire(target);

				// mark target unit
				if (target)
					target->is_target = true;
				else
					target_obj->is_target = true;

				// reduce AP by single shot
				unit->UpdateFireAP();
				unit->was_moved = true; // this will force range recalculation
			}

			// next frame
			unit->frame++;
			if (unit->frame >= unit->frame_stop || !unit->in_animation)
			{
				// optional fire animation (cannon fireball)
				unit->attack_fire_pnm = unit->GetFirePNM(target);
				unit->attack_fire_frame = 0;

				// get fire origin (SAFE)
				FSU_resource::Txy fire_org{ 0, 0 };

				if (unit->in_animation &&
					unit->azimuth >= 0 &&
					unit->azimuth < unit->in_animation->anim.azimuths)
				{
					fire_org = unit->in_animation->anim.fire_origin[unit->azimuth];
				}
				else if (unit->unit->hasTurret() &&
					unit->unit->gr_aux &&
					slope_id >= 0 &&
					slope_id < unit->unit->gr_aux->stat.slopes &&
					unit->azimuth_turret >= 0 &&
					unit->azimuth_turret < unit->unit->gr_aux->stat.azimuths)
				{
					fire_org =
						unit->unit->gr_aux
						->stat.fire_origin[slope_id][unit->azimuth_turret];
				}
				else if (unit->unit->gr_base &&
					slope_id >= 0 &&
					slope_id < unit->unit->gr_base->stat.slopes &&
					unit->azimuth >= 0 &&
					unit->azimuth < unit->unit->gr_base->stat.azimuths)
				{
					fire_org =
						unit->unit->gr_base
						->stat.fire_origin[slope_id][unit->azimuth];
				}

				// store
				unit->attack_fire_x_org = fire_org.x;
				unit->attack_fire_y_org = fire_org.y;

				// stop anim
				unit->in_animation = NULL;
				unit->frame = 0;

				// start projectile flight
				unit->attack_proj_step = 0;
				if ((target && unit->unit->hasProjectile(target->unit)) || unit->unit->hasProjectile())
				{
					unit->attack_proj_delay = (int)(0.04 * unit->attack_dist / 0.02);
				}
				else
				{
					unit->attack_proj_delay = (int)(0.01 * unit->attack_dist / 0.02);
				}
				if (unit->attack_proj_delay <= 0)
					unit->attack_proj_delay = 1;

				unit->attack_state = MapUnit::ATTACK_STATE::FLIGHT;
			}

			update = true;
		}
		else if (unit->attack_state == MapUnit::ATTACK_STATE::FLIGHT)
		{
			// projectile flight and fire PNM:

			// progress fire PNM
			unit->attack_fire_frame++;
			if (unit->attack_fire_pnm && unit->attack_fire_frame >= unit->attack_fire_pnm->frames.size())
			{
				// fire PNM done:
				unit->attack_fire_pnm = NULL;
				unit->attack_fire_frame = 0;
			}

			// progress projectile trace
			unit->attack_proj_step++;
			if (unit->attack_proj_step >= unit->attack_proj_delay)
			{
				// projectile flight done:
				unit->attack_state = MapUnit::ATTACK_STATE::HIT;

				// stop fire anim if still goes
				unit->attack_fire_pnm = NULL;
				unit->attack_fire_frame = 0;

				// apply damage to target
				MapUnit::AttackResult hit = MapUnit::AttackResult::Hit;
				if (target)
					hit = unit->DamageTarget(target);
				else
					hit = unit->DamageTarget(target_obj);

				// play hit sound
				unit->PlayHit(target, hit == MapUnit::AttackResult::Missed);

				// play target hit sound if applicable
				if (target && hit == MapUnit::AttackResult::Hit)
					target->PlayBeingHit();
				else if (target && hit == MapUnit::AttackResult::Kill)
					target->PlayDie();
				else if (!target && hit == MapUnit::AttackResult::Hit)
					target_obj->PlayHit();
				else if (!target && hit == MapUnit::AttackResult::Kill)
					target_obj->PlayDestruct();

				// default hit PNM
				auto hit_pnm = unit->GetTargetHitPNM(target);

				// override by object destruction PNM?
				if (!target && hit == MapUnit::AttackResult::Kill && target_obj->GetDestructible()->destroy_pnm)
				{
					hit_pnm = target_obj->GetDestructible()->destroy_pnm;
					attack_explosion_list = GetDestructibleList(target_pos);
				}

				// init hit PNM
				if (target && hit_pnm)
				{
					// being hit PNM for unit target
					target->attack_hit_pnm = hit_pnm;
					target->attack_hit_frame = 0;
					target->attack_state = MapUnit::ATTACK_STATE::HIT;
				}
				else if (!target && hit_pnm)
				{
					// being hit PNM for map tile target
					target_obj->hit_pnm = hit_pnm;
					target_obj->hit_pnm_frame = 0;
				}
				else
				{
					// not PNM needed - stop here					
					unit->attack_state = MapUnit::ATTACK_STATE::DIE_INIT;

					// unmark target unit
					if (target)
						target->is_target = false;
					else
						target_obj->is_target = false;
				}

				// expand explosion to linked tiles
				for (auto& kaboom_tile : attack_explosion_list)
				{
					kaboom_tile->hit_pnm = target_obj->hit_pnm;
					kaboom_tile->hit_pnm_frame = target_obj->hit_pnm_frame;
				}
			}

			update = true;
		}

		else if (unit->attack_state == MapUnit::ATTACK_STATE::HIT && tick_40ms)
		{
			// hit animation:
			if (target)
			{
				// for unit target
				if (!target->attack_hit_pnm || target->attack_hit_pnm->frames.empty())
				{
					// no hit animation available -> finish immediately
					unit->attack_state = MapUnit::ATTACK_STATE::DIE_INIT;
					target->attack_state = MapUnit::ATTACK_STATE::IDLE;
					target->attack_hit_pnm = NULL;
					target->is_target = false;
				}
				else
				{
					target->attack_hit_frame++;
					if (target->attack_hit_frame >= (int)target->attack_hit_pnm->frames.size())
					{
						// hit anim done:
						unit->attack_state = MapUnit::ATTACK_STATE::DIE_INIT;
						target->attack_state = MapUnit::ATTACK_STATE::IDLE;
						target->attack_hit_pnm = NULL;
						target->is_target = false;
					}
				}
			}

			else
			{
				// for map tile target(s)
				// Two attacks may overlap on one tile: an earlier animation can
				// clear hit_pnm while another attacker is still in HIT state.
				// Match the unit-target branch: a missing/empty PNM is finished,
				// not dereferenced. UPDATE still processes destructible events.
				const AnimPNM* hit_pnm = target_obj->hit_pnm;
				if (!hit_pnm || hit_pnm->frames.empty())
				{
					spellcross_diag::Log(spellcross_diag::Level::Warning, "COMBAT",
						"Missing map hit animation attacker=%d tile=(%d,%d); resuming UPDATE",
						unit->id, target_pos.x, target_pos.y);
					unit->attack_state = MapUnit::ATTACK_STATE::UPDATE;
					target_obj->hit_pnm = nullptr;
					target_obj->hit_pnm_frame = 0;
					target_obj->is_target = false;
				}
				else if (++target_obj->hit_pnm_frame >= static_cast<int>(hit_pnm->frames.size()))
				{
					// hit anim done:
					unit->attack_state = MapUnit::ATTACK_STATE::UPDATE;
					target_obj->hit_pnm = NULL;
					target_obj->is_target = false;
				}
				// duplicate PNM state to linked tiles
				for (auto& kaboom_tile : attack_explosion_list)
				{
					kaboom_tile->hit_pnm_frame = target_obj->hit_pnm_frame;
					kaboom_tile->hit_pnm = target_obj->hit_pnm;
				}
				if (!target_obj->hit_pnm)
					attack_explosion_list.clear();

			}

			update = true;
		}
		else if (unit->attack_state == MapUnit::ATTACK_STATE::DIE_INIT)
		{
			// target can be NULL (e.g. cleanup earlier in the state machine)
			if (!target)
			{
				unit->attack_state = MapUnit::ATTACK_STATE::UPDATE;
			}
			else if (target->isDead() && target->unit && target->unit->gr_die && target->unit->die_anim_frames > 0)
			{
				// play die action
				target->in_animation = target->unit->gr_die;
				target->frame_stop = target->unit->die_anim_frames;
				target->frame = 0;
				unit->attack_state = MapUnit::ATTACK_STATE::DIE;
			}
			else
			{
				// no die animation or zero frames -> skip directly to UPDATE
				unit->attack_state = MapUnit::ATTACK_STATE::UPDATE;
			}
		}
		else if (unit->attack_state == MapUnit::ATTACK_STATE::DIE && tick_40ms)
		{
			// play die animation (animation data is on the target, not the attacker)
			if (target && target->in_animation)
			{
				target->frame++;
				if (target->frame >= target->frame_stop)
				{
					// stop anim
					target->in_animation = NULL;
					target->frame = 0;
					unit->attack_state = MapUnit::ATTACK_STATE::UPDATE;
				}
			}
			else
			{
				// no valid target or animation -> finish immediately
				unit->attack_state = MapUnit::ATTACK_STATE::UPDATE;
			}
		}
		else if (unit->attack_state == MapUnit::ATTACK_STATE::UPDATE)
		{
			// update target unit/object after attack:
			if (target && target->isDead())
			{
				// update unit after attack
				bool need_extract = true;

				if (target->unit->die_action_id == SpellUnitRec::DIE_ACTION::MORPH)
				{
					// morph unit
					auto new_type = spelldata->units->GetUnit(target->unit->die_action_params[2]);
					if (new_type)
					{
						target->MorphUnit(new_type, 50);
						// check if morph resulted in a living unit
						if (!target->isDead())
							need_extract = false;
					}
					// else: morph type not found -> fall through to extract
				}

				if (need_extract)
				{
					// Count the loss before ExtractUnit()/Kill() removes the unit from
					// the tactical roster. The original statistics count destroyed
					// companies, not only corpses still present at mission end.
					RecordMissionLoss(target);
					ApplyCommanderDeathMorale(target);
					auto dead = ExtractUnit(target, unit);
					if (dead)
						dead->Kill(event_list);

					// clear stale pointer - target memory is freed by Kill()
					unit->attack_target = NULL;
					target = NULL;

					SortUnits();

					// update view mask (synchronous - must finish before next render)
					unit_view->PrepareUnitsViewMask(true);

					// rebuild shared fog-of-war immediately (synchronous) so the dead unit
					// disappears from the map in the same frame, not after next click/turn
					if (isGameMode())
					{
						unit_view->ClearUnitsView(ViewRange::ClearMode::HIDE, true);
						unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, true);
						unit_view->WaitIdle();
					}
				}
			}
			else if (!target)
			{
				// update hit object and map
				auto destroyed_list = UpdateDestructible(target_pos);
				if (!destroyed_list.empty())
				{
					// update view mask
					unit_view->PrepareUnitsViewMask();
				}
				unit->was_moved = true; // this will force range recalculation

				// try get eventual DestroyObject events
				for (auto& destroyed : destroyed_list)
				{
					auto destroy_events = events->GetDestroyObjectEvents(destroyed, true);
					event_list.insert(event_list.end(), destroy_events.begin(), destroy_events.end());
				}

			}

			// idle
			unit->attack_state = MapUnit::ATTACK_STATE::IDLE;

			// Only expire this shot's temporary reveal, not other contacts.
			if (unit->is_enemy)
				FinishTemporaryEnemyReveal(this, unit_view, unit);

			update = true;
		}
		}

	}
	else if (unit->action_state != MapUnit::ACTION_STATE::IDLE && tick_30ms_div)
	{
		// === Special action ===

		bool air_done = false;
		if (unit->action_state == MapUnit::ACTION_STATE::AIR_LAND)
		{
			// landing
			unit->altitude -= 3;
			if (unit->altitude <= 0)
			{
				// landed: morph unit and stop				
				auto morph_type = spelldata->units->GetUnit(unit->unit->action_params[2]);
				unit->MorphUnit(morph_type);
				air_done = true;
			}
			unit->frame++;
			if (unit->frame >= unit->frame_stop)
				unit->frame = 0;
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::AIR_TAKEOFF)
		{
			unit->altitude += 3;
			if (unit->altitude >= 100)
			{
				// took off: stop
				air_done = true;
			}
			unit->frame++;
			if (unit->frame >= unit->frame_stop)
				unit->frame = 0;
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::AIR_FINISH)
		{
			// waiting to finish sound, so the unit morph can be finished
			if (unit->AreSoundsDone())
			{
				// reload sounds for morphed unit
				unit->ClearSounds();
				unit->action_state = MapUnit::ACTION_STATE::IDLE;
			}
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::TURRET_DOWN)
		{
			// align turret:
			int azim_count = unit->unit->gr_base->stat.azimuths;
			int delta_azim = mod(unit->azimuth - unit->azimuth_turret + azim_count / 2, azim_count) - azim_count / 2;
			if (delta_azim == 0)
			{
				// aligned: done
				unit->action_state = MapUnit::ACTION_STATE::TURRET_FINISH;
			}
			else if (delta_azim > 0)
				unit->azimuth_turret++;
			else
				unit->azimuth_turret--;
			if (unit->azimuth_turret < 0)
				unit->azimuth_turret += azim_count;
			else if (unit->azimuth_turret >= azim_count)
				unit->azimuth_turret -= azim_count;

			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::TURRET_FINISH)
		{
			// morph unit
			auto morph_type = spelldata->units->GetUnit(unit->unit->action_params[2]);
			unit->MorphUnit(morph_type);
			air_done = true;
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::RADAR_UP)
		{
			// radar tower up:
			unit->frame++;
			if (unit->frame >= unit->frame_stop)
			{
				unit->frame = unit->frame_stop - 1;
				unit->radar_up = true;
				air_done = true;
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::RADAR_DOWN)
		{
			// radar tower down:
			unit->frame--;
			if (unit->frame <= 0)
			{
				unit->frame = 0;
				unit->radar_up = false;
				unit->azimuth = unit->unit->gr_base->GetStaticAzim(unit->in_animation->GetAnimAngle(unit->azimuth));
				unit->in_animation = NULL;
				air_done = true;
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::TO_FORT)
		{
			// morhp to fortress:

			unit->frame++;
			if (unit->frame >= unit->frame_stop)
			{
				// morph unit to fortress
				auto morph_type = spelldata->units->GetUnit(unit->unit->action_params[2]);
				unit->MorphUnit(morph_type);
				double angle = unit->in_animation->GetAnimAngle(unit->azimuth);
				unit->azimuth = unit->unit->gr_base->GetStaticAzim(angle);
				unit->azimuth_turret = unit->unit->gr_aux->GetStaticAzim(angle);
				unit->in_animation = NULL;
				air_done = true;
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::FROM_FORT_TURRET)
		{
			// morph from fortress:

			// align turret:
			int azim_count = unit->unit->gr_base->stat.azimuths;
			int delta_azim = mod(unit->azimuth - unit->azimuth_turret + azim_count / 2, azim_count) - azim_count / 2;
			if (delta_azim == 0)
			{
				// aligned: go to animation state	
				unit->in_animation = unit->unit->gr_action;
				unit->frame_stop = unit->unit->action_fsu_frames;
				unit->frame = unit->frame_stop - 1;
				unit->azimuth = unit->in_animation->GetAnimAzim(unit->unit->gr_base->GetStaticAngle(unit->azimuth));
				unit->action_state = MapUnit::ACTION_STATE::FROM_FORT;
			}
			else if (delta_azim > 0)
				unit->azimuth_turret++;
			else
				unit->azimuth_turret--;
			if (unit->azimuth_turret < 0)
				unit->azimuth_turret += azim_count;
			else if (unit->azimuth_turret >= azim_count)
				unit->azimuth_turret -= azim_count;

			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::FROM_FORT)
		{
			// morph from fortress:			
			unit->frame--;
			if (unit->frame <= 0)
			{
				// morph unit to fortress
				auto morph_type = spelldata->units->GetUnit(unit->unit->action_params[2]);
				unit->MorphUnit(morph_type);
				unit->azimuth = unit->unit->gr_base->GetStaticAzim(unit->in_animation->GetAnimAngle(unit->azimuth));
				unit->in_animation = NULL;
				air_done = true;
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::CREATE_UNIT)
		{
			// create new unit
			unit->frame++;
			if (unit->frame >= unit->frame_stop)
			{
				// stop anim
				unit->azimuth = unit->unit->gr_base->GetStaticAzim(unit->in_animation->GetAnimAngle(unit->azimuth));
				unit->in_animation = NULL;

				// create new unit
				auto new_type = spelldata->units->GetUnit(unit->unit->action_params[2]);
				CreateUnit(unit, new_type);
				unit->action_points = 0;

				air_done = true;
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::SPECIAL_MORALE)
		{
			// Dedicated DOS-style area special.  Apply once when its action animation
			// reaches the end (or immediately for units without an action animation).
			bool done = (unit->frame_stop <= 0 || !unit->in_animation);
			if (!done)
			{
				++unit->frame;
				done = unit->frame >= unit->frame_stop;
			}
			if (done)
			{
				if (unit->action_step == 0)
				{
					ApplyMoraleSpecialAction(unit);
					unit->action_step = 1;
				}
				if (unit->in_animation && unit->unit && unit->unit->gr_base)
					unit->azimuth = unit->unit->gr_base->GetStaticAzim(unit->in_animation->GetAnimAngle(unit->azimuth));
				unit->in_animation = NULL;
				unit->frame = 0;
				unit->action_state = MapUnit::ACTION_STATE::IDLE;
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::KAMIKAZE)
		{
			// kamikaze attack: drop
			MapUnit* kamikaze_target = unit->attack_target;
			if (!kamikaze_target || !_ptr_in_units_list(units, kamikaze_target))
			{
				// Scripted removal of the target must not leave the diving unit with
				// a dangling pointer.  Cancel safely and restore its visible state.
				AbortAttackOnMissingTarget(unit);
				unit->action_state = MapUnit::ACTION_STATE::IDLE;
				unit->hide = false;
				unit->altitude = 100;
			}
			else
			{
				// fast drop
				unit->altitude -= 10;
				if (unit->altitude <= 20)
				{
					// reached ground: kaboom!
					unit->hide = true;

					// start explosion PNM; action_step==0 means impact damage has
					// not yet been applied.  This also supports attacks with no PNM.
					kamikaze_target->attack_hit_pnm = unit->GetTargetHitPNM(kamikaze_target);
					kamikaze_target->attack_hit_frame = 0;
					kamikaze_target->attack_state = MapUnit::ATTACK_STATE::HIT;
					unit->action_step = 0;
					unit->action_state = MapUnit::ACTION_STATE::KAMIKAZE_EXPLOSION;

					// play explosion sound
					unit->PlayHit(kamikaze_target);
				}
			}
			update = true;
		}
		else if (unit->action_state == MapUnit::ACTION_STATE::KAMIKAZE_EXPLOSION)
		{
			// kamikaze attack: explosion.  The normal attack state machine may
			// remove a killed target before this action resumes, so nullptr is a
			// valid post-impact state here.
			MapUnit* kamikaze_target = unit->attack_target;
			if (kamikaze_target && !_ptr_in_units_list(units, kamikaze_target))
			{
				unit->attack_target = nullptr;
				kamikaze_target = nullptr;
			}

			bool impact_ready = false;
			if (kamikaze_target && unit->action_step == 0)
			{
				if (kamikaze_target->attack_hit_pnm)
				{
					kamikaze_target->attack_hit_frame++;
					if (kamikaze_target->attack_hit_frame >= (int)kamikaze_target->attack_hit_pnm->frames.size())
					{
						kamikaze_target->attack_hit_pnm = NULL;
						kamikaze_target->attack_state = MapUnit::ATTACK_STATE::IDLE;
						kamikaze_target->is_target = false;
						impact_ready = true;
					}
				}
				else
				{
					// Some kamikaze target classes have no hit PNM.  The impact still
					// happens immediately instead of silently doing zero damage.
					impact_ready = true;
				}
			}

			if (kamikaze_target && impact_ready && unit->action_step == 0)
			{
				unit->action_step = 1;
				MapUnit::AttackResult hit = unit->DamageTarget(kamikaze_target);
				unit->PlayHit(kamikaze_target, hit != MapUnit::AttackResult::Missed);
				if (hit == MapUnit::AttackResult::Hit)
					kamikaze_target->PlayBeingHit();
				else if (hit == MapUnit::AttackResult::Kill)
					kamikaze_target->PlayDie();

				// Reuse the ordinary target death/update sequence.  CleanupDeadUnits
				// now keeps this target alive until that sequence is finished.
				unit->attack_state = MapUnit::ATTACK_STATE::DIE_INIT;
			}

			// After the ordinary UPDATE step a killed target is intentionally gone
			// and attack_target is nullptr.  Once impact sounds are done, destroy the
			// kamikaze attacker without touching the former target again.
			if ((!kamikaze_target || unit->action_step > 0) &&
				unit->attack_state == MapUnit::ATTACK_STATE::IDLE && unit->AreSoundsDone())
			{
				unit->action_state = MapUnit::ACTION_STATE::IDLE;

				MapUnit* parent_ref = unit->parent;
				if (parent_ref)
					SelectUnit(parent_ref);
				else
					OnHUDnextUnit();

				RemoveUnit(unit);
				unit = nullptr; // RemoveUnit() deleted it; protect the rest of Tick().

				unit_view->RestoreUnitsView();
				SortUnits();
				InvalidateHUDbuttons();
			}

			update = true;
		}

		if (air_done)
		{
			// animation finished
			unit->altitude = 100;
			if (unit->in_animation && !unit->radar_up)
				unit->azimuth = unit->in_animation->GetStaticAzim(unit->in_animation->GetAnimAngle(unit->azimuth));
			if (!unit->radar_up)
				unit->in_animation = NULL;
			unit->action_state = MapUnit::ACTION_STATE::AIR_FINISH;
			unit->was_moved = true; // this will force range recalculation			
			// resort units in map
			//SortUnits();
			// Form/radar changes have no fresh movement snapshot. Rebuild the
			// other living allies instead of restoring stale view_mem.
			SpellMapEventsList events;
			int new_contact = 0;
			if (!unit->is_enemy)
			{
				unit_view->WaitIdle();
				unit_view->ClearUnitsView(ViewRange::ClearMode::HIDE, true);
				unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, false, unit);
				unit_view->WaitIdle();
				unit_view->AddUnitView(unit, ViewRange::ClearMode::NONE, &new_contact, &events);
			}
			else
			{
				UpdateEnemyVisibilityFromPlayerView(this, unit_view, unit, nullptr);
                // A form/radar change changes both movement and observation
                // without changing coordinates. Refresh derived AI state.
                if (enemy_turn_running)
                {
                    if (auto* group = FindEnemyAIGroupForUnit(unit))
                        RefreshEnemyAIGroupStats(*group);
                    ObserveAIContactsFrom(unit);
                }
			}
			if (new_contact)
			{
				// enemy contact event:
				unit->PlayContact();
			}
			// append events
			event_list.insert(event_list.end(), events.begin(), events.end());

			// check and append TransportUnit/SaveUnit events
			for (auto& trig_event : unit->trig_events)
				if (trig_event->CheckUnitInPos(true))
					event_list.push_back(trig_event);

			InvalidateHUDbuttons();
		}
	}

	// check if units position moved since last test (and clear movement flags)
	int units_moved = UnitsMoved(true);

	// check if unit selection changed
	int unit_changed = UnitChanged(true);

	// initialize unit move range recalculation?
	if ((units_moved || unit_changed || !unit) && (!unit || !unit->isMoving()))
	{
		SortUnits();

		// rebuild shared fog-of-war from ALL allied units on any selection/movement change
		if (isGameMode() && unit && !unit->is_enemy)
		{
			unit_view->ClearUnitsView(ViewRange::ClearMode::HIDE, true);
			unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, true);
			unit_view->WaitIdle();
		}
	}

	ReleaseMap();

	// Ranges belong to the *actual selection*, not an off-selection unit
	// whose deferred death/attack animation we advanced in this Tick.
	// Never switch the HUD's MOVE/ATTACK preview to the background animator.
	MapUnit* selected_for_range = GetSelectedUnit();
	if (selected_for_range && (units_moved || unit_changed) && !selected_for_range->isMoving())
	{
		unit_range->FindRange(selected_for_range);
		unit_view->CalcAttackRange(selected_for_range);
	}

	// try fetch unread view events
	SpellMapEventsList new_events;
	// Background visibility rebuilds have no reporting unit. Movement and
	// radar actions play their own contact sound using the synchronous result.
	unit_view->GetResults(&new_events);
	// add new events to pending list
	if (!new_events.empty())
		event_list.insert(event_list.end(), new_events.begin(), new_events.end());

	// Cleanup dead units that weren't removed during attack state machine.
	// If cleanup removes a corpse, force a repaint this tick. Previously Tick()
	// could return false despite the roster having changed, leaving the last
	// rendered dead sprite visible until an unrelated mouse/turn event.
	const size_t beforeCleanup = units.size();
	CleanupDeadUnits();
	if (units.size() != beforeCleanup)
	{
		update = true;
		if (unit_view)
		{
			unit_view->PrepareUnitsViewMask(true);
			if (isGameMode())
			{
				unit_view->ClearUnitsView(ViewRange::ClearMode::HIDE, true);
				unit_view->AddUnitsView(UNIT_TYPE_ALIANCE, true);
				unit_view->WaitIdle();
			}
		}
	}

	// Show MissionStartText briefing on first available tick (after video/message finishes)
	if (m_start_text_pending && m_msg_creator && m_msg_checker && !m_msg_checker())
	{
		m_start_text_pending = false;

		// Show the explicit MissionStartText (works for missions 2+ where text resource exists)
		if (spelldata && spelldata->texts && !params.start_text.empty())
		{
			SpellTextRec* start_txt = spelldata->texts->GetText(params.start_text);
			if (start_txt)
				m_msg_creator(start_txt, false, NULL);
		}
	}

	// try process pending events
	CheckCommanderDeathNotifications();
	ProcEventsList(event_list);
	CheckObjectiveNotifications();
	CheckAndTriggerMissionEnd();

	// repaint
	return(update);
}

