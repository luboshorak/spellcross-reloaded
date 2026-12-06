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

static int MissionCommanderLossCount(const MapUnit* unit)
{
	if (!unit)
		return 0;

	// Strategic hierarchy commanders are carried by a host company. A company
	// may host battalion, regiment and brigade commanders simultaneously, so a
	// boolean is_commander would under-count a destroyed multi-command host.
	// formation_commander_mask keeps those three independent commander slots.
	unsigned int mask = static_cast<unsigned int>(unit->formation_commander_mask) & 0x07u;
	int count = 0;
	while (mask)
	{
		count += static_cast<int>(mask & 1u);
		mask >>= 1u;
	}
	if (count == 0 && unit->is_commander)
		count = 1; // legacy/standalone tactical saves pre-dating the mask
	return count;
}

void SpellMap::RecordMissionLoss(const MapUnit* unit)
{
	if (!unit || !unit->unit || !unit->isDead())
		return;

	if (!unit->is_enemy && unit->unit->type_id == 83)
		m_mission_end_req.campaign_defeat = true;
	QueueCommanderDeathNotification(unit);
	const bool air = unit->unit->isAir() != 0;
	const bool heavy = unit->unit->isArmored() != 0;
	const int commanderLosses = MissionCommanderLossCount(unit);
	if (unit->is_enemy)
	{
		if (air) ++m_mission_losses.enemy_air;
		else if (heavy) ++m_mission_losses.enemy_heavy;
		else ++m_mission_losses.enemy_light;
		// A commander is an additional casualty carried by the company, not a
		// replacement for the company's light/heavy/air loss. BIG_MAP.SAV stores
		// Alliance commander losses as a separate counter for exactly this reason.
		m_mission_losses.enemy_commanders += commanderLosses;
	}
	else
	{
		if (air) ++m_mission_losses.alliance_air;
		else if (heavy) ++m_mission_losses.alliance_heavy;
		else ++m_mission_losses.alliance_light;
		m_mission_losses.alliance_commanders += commanderLosses;
	}
}

SpellMap::MissionLossStats SpellMap::GetMissionLossStats() const
{
	MissionLossStats result = m_mission_losses;

	// A mission may end in the same tick in which a unit reached zero manpower,
	// before the normal cleanup path had a chance to extract it. Include such
	// lingering corpses here. Units already recorded above have been extracted,
	// so this cannot double-count them.
	for (auto* unit : units)
	{
		if (!unit || !unit->unit || !unit->isDead())
			continue;
		const bool air = unit->unit->isAir() != 0;
		const bool heavy = unit->unit->isArmored() != 0;
		const int commanderLosses = MissionCommanderLossCount(unit);
		if (unit->is_enemy)
		{
			if (air) ++result.enemy_air;
			else if (heavy) ++result.enemy_heavy;
			else ++result.enemy_light;
			result.enemy_commanders += commanderLosses;
		}
		else
		{
			if (air) ++result.alliance_air;
			else if (heavy) ++result.alliance_heavy;
			else ++result.alliance_light;
			result.alliance_commanders += commanderLosses;
		}
	}
	return result;
}

bool SpellMap::ConsumeMissionEndRequest(MissionEndRequest& out)
{
	if (!m_mission_end_req.pending)
		return false;
	out = m_mission_end_req;
	m_mission_end_req.pending = false;
	return true;
}

// Retreat is an explicit player-requested mission failure.  Do not route it
// through CheckAndTriggerMissionEnd(): that path is intended for objective/death
// conditions and would show the normal MISSION_FAILED message before returning.
bool SpellMap::RequestRetreatMissionEnd()
{
	if (!isGameMode() || m_mission_end_fired)
		return false;

	m_mission_end_fired = true;
	m_mission_end_shown = true;
	m_mission_end_ack = true;
	m_mission_end_req = MissionEndRequest();
	m_mission_end_req.success = false;
	m_mission_end_req.pending = true;
	return true;
}

bool SpellMap::AreAllObjectivesDone() const
{
	bool any_objective = false;
	for (auto* e : events->GetEvents())
	{
		if (!e) continue;
		if (!e->is_objective) continue;
		any_objective = true;
		if (!e->isDone())
			return false;
	}
	return any_objective; // pokud nejsou objectives, neskončíme automaticky
}

// Console-only shortcut: keep the normal mission completion/progression path.
bool SpellMap::CompleteAllMissionObjectivesForCheat()
{
    if (!isGameMode() || !events || m_mission_end_fired || m_mission_end_shown)
        return false;

    SpellMapEventsList pending;
    for (auto* evt : events->GetEvents())
    {
        if (!evt || !evt->is_objective)
            continue;
        evt->is_done = true;
        evt->objective_notified = true;
        // Avoid modal intermediate text, but preserve story/recruited units.
        for (auto& message : evt->texts)
            message.is_done = true;
        if (evt->HasPendingActions())
            pending.push_back(evt);
    }
    // Process queued unit spawns via the existing PlaceUnit/RelinkUnits path.
    // is_done alone is insufficient while HasPendingActions() is still true.
    if (!pending.empty())
        ProcEventsList(pending);

    CheckAndTriggerMissionEnd();
    return AreAllObjectivesDone();
}

void SpellMap::CheckObjectiveNotifications()
{
	if (!isGameMode())
		return;

	// The original game does not insert a separate "objective completed"
	// message between the final objective and the mission-result sequence.
	// MissionEndOKText/MissionEndBadText owns that presentation.  Keeping a
	// normal FormMsgBox alive here hid the native result overlay underneath it
	// and the next click on the battlefield then dismissed the invisible result.
	if (AreAllObjectivesDone())
	{
		for (auto* e : events->GetEvents())
			if (e && e->is_objective && e->isDone())
				e->objective_notified = true;
		m_objective_notify_queue.clear();
		m_objective_notify_active = false;
		return;
	}

	// If a notification is currently displayed, wait until dismissed
	if (m_objective_notify_active)
	{
		if (m_msg_checker && m_msg_checker())
			return; // still showing
		// Dismissed - pop the front message
		m_objective_notify_active = false;
		if (!m_objective_notify_queue.empty())
			m_objective_notify_queue.erase(m_objective_notify_queue.begin());
	}

	// Show next queued notification
	if (!m_objective_notify_queue.empty() && m_msg_creator)
	{
		if (!m_msg_checker || !m_msg_checker())
		{
			m_msg_creator(m_objective_notify_queue.front().get(), false, NULL);
			m_objective_notify_active = true;
		}
		return;
	}

	// Scan objectives for newly completed ones
	for (auto* e : events->GetEvents())
	{
		if (!e) continue;
		if (!e->is_objective) continue;
		if (e->objective_notified) continue;

		if (e->isDone())
		{
			e->objective_notified = true;

			// Build notification text from the objective label
			std::wstring msg = L"*** ";
			if (!e->label.empty())
				msg += e->label;
			else
				msg += L"Objective completed";
			msg += L" ***";

			auto text_rec = std::make_unique<SpellTextRec>(
				std::string(msg.begin(), msg.end()), SpellLang::CZE, "OBJ_DONE");
			text_rec->text = msg;
			m_objective_notify_queue.push_back(std::move(text_rec));
		}
	}

	// Show first if just enqueued
	if (!m_objective_notify_queue.empty() && !m_objective_notify_active && m_msg_creator)
	{
		if (!m_msg_checker || !m_msg_checker())
		{
			m_msg_creator(m_objective_notify_queue.front().get(), false, NULL);
			m_objective_notify_active = true;
		}
	}
}

SpellMap::SpellMap()
{
	is_valid = false;

	game_mode = false;
	game_difficulty = GameDifficulty::NORMAL;

	spelldata = NULL;
	pic = NULL;

	last_gamma = 0.0;
	gamma = 1.0;
	wL1 = true;
	wL2 = true;
	wL3 = true;
	wL4 = true;
	wSTCI = true;
	wUnits = true;

	map_path = L"";
	def_path = L"";

	unit_selection = NULL;
	hud_enabled = true;
	selected_event = NULL;

	unit_view = NULL;
	unit_range = NULL;

	unit_range_view_mode = UNIT_RANGE_NONE;
	unit_range_view_mode_lock = false;

	sounds = NULL;
	sound_selection = NULL;

	events = NULL;

	saves = NULL;

	SetDefaultRenderFilter(NULL);
	SetRenderFilter(NULL);
}

void SpellMap::CheckAndTriggerMissionEnd()
{
	if (!isGameMode())
		return;

	// HARD LATCH: mission end smí proběhnout jen jednou pro aktuálně nahranou misi
	if (m_mission_end_fired)
		return;

	// už jsme to ukázali
	if (m_mission_end_shown)
	{
		// čekáme až hráč zavře okno; jakmile UI není "busy", tak to bereme jako ACK.
		// Pozor: m_msg_checker může být null -> v takovém případě nesmí flow viset.
		if (!m_mission_end_ack)
		{
			if (!m_msg_checker)
			{
				m_mission_end_ack = true;
				m_mission_end_req.pending = true;
			}
			else if (!m_msg_checker())
			{
				m_mission_end_ack = true;
				m_mission_end_req.pending = true;
			}
		}
		return;
	}

	// dokud běží jiné message okno, neotravuj
	if (m_msg_checker && m_msg_checker())
		return;

	// A result overlay must wait for every commander casualty message, including
	// several officers hosted by the same destroyed company.
	if (m_msg_creator && !m_commander_death_queue.empty()) return;

	// --- success condition ---
	// Check live positions even if an extraction unit spawned on a START tile,
	// a save was loaded with the unit already there, or its movement finished
	// without the normal per-step trigger. SaveUnit uses START squares while
	// TransportUnit uses ESCAPE squares, per the original mission DEF format.
	if (events)
	{
		for (auto* objective : events->GetEvents())
		{
			if (objective && objective->is_objective && objective->isTransportSave())
				objective->CheckUnitInPos(true);
		}
	}
	bool success = AreAllObjectivesDone();
	// Retail unit death routine sets a global defeat flag for type 83 (Alexander).
	// Also check corpses still waiting for normal removal.
	for (auto* unit : units)
		if (unit && !unit->is_enemy && unit->unit &&
			unit->unit->type_id == 83 && unit->isDead())
			m_mission_end_req.campaign_defeat = true;

	// Special: po první misi dovol success i bez objective, když velitel dojede na EscapeSquare (transport)
	std::wstring stem = std::filesystem::path(map_path).stem().wstring();
	for (auto& ch : stem) ch = (wchar_t)towupper(ch);

	const bool is_first =
		(stem == L"M01_01") || (stem == L"LEVEL_01") || (stem == L"LEVEL1_1") || (stem == L"LEVEL_01_01");

	if (!success && is_first)
	{
		MapUnit* commander = nullptr;

		// Look for the SpecUnit (commander/key unit) or is_commander flagged unit
		for (auto* u : units)
		{
			if (!u) continue;
			if (u->is_enemy) continue;
			if (u->is_commander || u->spec_type == MapUnitType::SpecUnit)
			{
				commander = u;
				break;
			}
		}
		// No fallback — if the commander/SpecUnit is dead, mission cannot succeed this way

		if (commander)
		{
			const MapXY pos = commander->coor;
			for (auto& e : escape)
			{
				if (e == pos)
				{
					success = true;
					break;
				}
			}
		}
	}

	// --- failure condition: all alliance units dead OR key objective unit killed ---
	bool failure = false;
	if (!success)
	{
		bool any_alive = false;
		for (auto* u : units)
		{
			if (!u) continue;
			if (u->is_enemy) continue;
			if (!u->isDead()) { any_alive = true; break; }
		}
		if (!any_alive)
			failure = true;

		// Check if any objective's key unit was killed (TransportUnit/SaveUnit with dead trig_unit)
		if (!failure && events)
		{
			for (auto* e : events->GetEvents())
			{
				if (!e) continue;
				if (!e->is_objective) continue;
				if (!e->isTransportSave()) continue;
				// trig_unit is NULL (unit died) and objective was not completed
				if (!e->trig_unit && !e->is_done)
				{
					failure = true;
					break;
				}
			}
		}
	}

	if (m_mission_end_req.campaign_defeat)
	{
		success = false;
		failure = true;
	}

	if (!success && !failure)
		return;

	// !!! KLÍČ:
	m_mission_end_fired = true;

	m_mission_end_req.success = success;

	SpellTextRec* txt = nullptr;
	if (success)
	{
		if (!params.end_ok_text.empty())
			txt = spelldata->texts->GetText(params.end_ok_text);
		if (!txt)
			txt = spelldata->texts->GetText("MISSION_COMPLETE");
	}
	else
	{
		if (!params.end_bad_text.empty())
			txt = spelldata->texts->GetText(params.end_bad_text);
		if (!txt)
			txt = spelldata->texts->GetText("MISSION_FAILED");
	}

	m_mission_end_req.text = txt;

	// Fallback: if no text resource found, create a simple one so the message always shows
	if (!txt)
	{
		std::wstring msg = success ? L"*** Mission Complete ***" : L"*** Mission Failed ***";
		m_mission_end_fallback_text = std::make_unique<SpellTextRec>(
			std::string(msg.begin(), msg.end()), SpellLang::CZE, success ? "MISSION_COMPLETE" : "MISSION_FAILED");
		m_mission_end_fallback_text->text = msg;
		m_mission_end_req.text = m_mission_end_fallback_text.get();
		txt = m_mission_end_req.text;
	}

	// Nastav video cestu z parametrů mise
	// Video soubory jsou v MOVIE.FS / temp/MOVIE/ jako DPK/DP2
	if (success && !params.end_ok_video.empty())
	{
		m_mission_end_req.movie_path = std::wstring(params.end_ok_video.begin(), params.end_ok_video.end());
	}
	else if (!success && !params.end_bad_video.empty())
	{
		m_mission_end_req.movie_path = std::wstring(params.end_bad_video.begin(), params.end_bad_video.end());
	}
	// next_level_def se zpracovává ve Strategic Level (HandleMissionResult/AdvanceToNextLevel)

	// Mission-end presentation belongs to MainFrame.  Earlier restoration
	// builds opened a normal tactical message box here and only queued the
	// mission result after that child window closed.  That inverted the DOS
	// order (banner/debrief first, then statistics) and could strand completed
	// missions on the tactical map if the child-window callback was missed.
	// Queue the completed result immediately; keep `text` attached to the
	// request so MainFrame can render the original debrief flow.
	m_mission_end_ack = true;
	m_mission_end_shown = true;
	m_mission_end_req.pending = true;

}



int SpellMap::ResetUnitEvents()
{
	// remove event units
	auto sel_unit = GetSelectedUnit();
	for (int k = units.size() - 1; k > 0; k--)
	{
		auto unit = units[k];
		if (unit->is_event)
		{
			if (sel_unit == unit)
				SelectUnit(NULL);
			delete unit;
			units.erase(units.begin() + k);
		}
	}

	// resort untis map
	SortUnits();

	// try select some unit if not selected
	if (GetSelectedUnit())
		return(0);
	for (auto& unit : units)
		if (!unit->is_enemy)
		{
			SelectUnit(unit);
			return(0);
		}
	if (!units.empty())
		SelectUnit(units[0]);

	return(0);
}

// place mission start event units (if not done yet)
int SpellMap::MissionStartEvent()
{
	if (!isGameMode())
		return(1);

	// get list of events
	auto list = events->GetMissionStartEvent(true);
    const size_t eventCount = list.size();
    size_t expectedUnits = 0;
    size_t placedUnits = 0;
    size_t failedUnits = 0;
	if (list.empty())
    {
        spellcross_diag::Log(spellcross_diag::Level::Info, "MISSION",
            "MissionStart: no start events; map=%s total_events=%llu escape=%llu target=%llu",
            std::filesystem::path(map_path).filename().string().c_str(),
            static_cast<unsigned long long>(events->GetEvents().size()),
            static_cast<unsigned long long>(escape.size()),
            static_cast<unsigned long long>(target.size()));
		return(0);
    }

	// Preserve a friendly unit already selected by the strategic launcher.
	// Older code always selected the first MissionStart event unit, which could
	// replace the player's deployed company with an enemy selection.
	int is_selected = (unit_selection && !unit_selection->is_enemy && !unit_selection->isDead()) ? 1 : 0;
	bool spawned_units = false;
	for (auto& evt : list)
	{
		if (evt->units.empty())
			continue;

		// for each unit to place:
		for (auto& unit : evt->units)
		{
            ++expectedUnits;
			// make new unit
			MapUnit* new_unit = new MapUnit(*unit.unit, true);
			if (PlaceUnit(new_unit, true))
			{
                ++failedUnits;
                // Previously this failure was silent, including for convoy
                // SpecUnit1/SpecUnit2 (IDs 48/49) needed by TransportUnit.
                spellcross_diag::Log(spellcross_diag::Level::Error, "MISSION",
                    "MissionStart spawn FAILED map=%s unit_id=%d type=%d pos=(%d,%d) enemy=%d",
                    std::filesystem::path(map_path).filename().string().c_str(),
                    new_unit->id, new_unit->unit ? new_unit->unit->type_id : -1,
                    new_unit->coor.x, new_unit->coor.y,
                    static_cast<int>(new_unit->is_enemy));
				delete new_unit;
				continue;
			}
            ++placedUnits;
			AdjustEnemyExperienceForDifficulty(new_unit);
			unit.is_placed = true;
			spawned_units = true;
			if (!is_selected && !new_unit->is_enemy)
			{
				// Stand-alone missions may still create the first Alliance unit via
				// MissionStart. Select that unit, but never auto-select an enemy.
				is_selected = true;
				SelectUnit(new_unit, true);
			}
		}

		// check if everything is done and mark it as done eventually
		evt->isDone();
	}

	// The DEF objective initially points at a MissionStart template.
	// Bind by ID again after playable copies are inserted into map->units.
	if (spawned_units)
		events->RelinkUnits();

    spellcross_diag::Log(
        failedUnits ? spellcross_diag::Level::Error : spellcross_diag::Level::Info,
        "MISSION",
        "MissionStart map=%s events=%llu expected_units=%llu placed_units=%llu failed_units=%llu escape=%llu target=%llu",
        std::filesystem::path(map_path).filename().string().c_str(),
        static_cast<unsigned long long>(eventCount),
        static_cast<unsigned long long>(expectedUnits),
        static_cast<unsigned long long>(placedUnits),
        static_cast<unsigned long long>(failedUnits),
        static_cast<unsigned long long>(escape.size()),
        static_cast<unsigned long long>(target.size()));

	// Queue MissionStartText to be shown on first available Tick (after video etc.)
	if (!params.start_text.empty())
		m_start_text_pending = true;

	return(0);
}

// execute list of given events, remove finished from the list
int SpellMap::ProcEventsList(SpellMapEventsList& list)
{
	if (!isGameMode())
		return(1);

	while (!list.empty())
	{
		auto evt = list.back();
		bool spawned_units = false;

		// place units:
		for (auto& unit : evt->units)
		{
			// skip if already placed
			if (unit.is_placed)
				continue;

			// make new unit						
			MapUnit* new_unit = new MapUnit(*unit.unit);
			unit.is_placed = true;
			if (PlaceUnit(new_unit, true))
			{
				spellcross_diag::Log(spellcross_diag::Level::Error, "MISSION",
					"Scripted event spawn FAILED map=%s unit_id=%d type=%d pos=(%d,%d)",
					std::filesystem::path(map_path).filename().string().c_str(),
					new_unit->id, new_unit->unit ? new_unit->unit->type_id : -1,
					new_unit->coor.x, new_unit->coor.y);
				delete new_unit;
				continue;
			}
			AdjustEnemyExperienceForDifficulty(new_unit);
			spawned_units = true;
		}

		// A SeePlace/SeeUnit event (such as the colonel rescue in M07_03A)
		// spawns a new live instance, not the unit template held in EventData.
		// Rebuild trigger pointers now: the template cannot walk to START squares.
		if (spawned_units)
			events->RelinkUnits();

		// show messages
		for (auto& text : evt->texts)
		{
			// skip processed
			if (text.is_done)
				continue;

			// skip if message interface is still busy (previous message)
			if (m_msg_checker())
				continue;

			// show info message (no user interaction)
			m_msg_creator(text.text, false, NULL);
			text.is_done = true;
		}


		if (evt->isDone())
		{
			// entire event is done: remove it from pending list
			list.pop_back();
		}
		else
			break;
	}

	return(0);
}

