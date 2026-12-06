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

// returns path to DEF file or DTA file if DEF was not used
wstring SpellMap::GetTopPath()
{
	if (def_path.empty())
		return(map_path);
	return(def_path);
}

// is some valid map data loaded?
int SpellMap::IsLoaded()
{
	return(is_valid);
}

// cleanup MAP data
void SpellMap::Close()
{
    enhanced_reaction_attempts.Clear();
    quick_group_action_ids.clear();
	// Stop asynchronous range/view workers BEFORE taking the map mutex.
	// The old order held map_lock while waiting for workers to become idle,
	// which is exactly the wrong shutdown ordering if a worker (now or after a
	// future change) needs map data protected by the same lock.
	HaltUnitRanging(true);
	LockMap();
	is_valid = false;

    // Close() is also the first step of Load() when switching tactical
    // missions. A previous battle may have been interrupted in an enemy
    // phase; carrying its queue or game-mode flag into the next map makes
    // the new deployment show LISTA_1 ("enemy turn") and skip the normal
    // SetGameMode(1) initialization. In that state the player cannot finish
    // deployment, and scripted MissionStart convoy units never appear.
    game_mode = false;
    enemy_turn_running = false;
    enemy_turn_list.clear();
    enemy_turn_idx = 0;
    enemy_turn_prev_selection = nullptr;
    enemy_turn_prev_sel_mod = false;
    panic_turn_running = false;
    panic_turn_list.clear();
    panic_turn_idx = 0;
    panic_turn_restore_selection = nullptr;
    reaction_fire_active = false;
    reaction_fire_queue.clear();
    reaction_fire_restore_selection = nullptr;
    unit_range_view_mode = UNIT_RANGE_NONE;
    unit_range_view_mode_lock = false;
    unit_range_temp_active = 0;
    unit_range_temp_saved_mode = UNIT_RANGE_NONE;
    unit_range_temp_saved_lock = false;

	// these must go before touching anything else as they are async!
	if (unit_view)
		delete unit_view;
	unit_view = NULL;

	if (unit_range)
		delete unit_range;
	unit_range = NULL;
	SetUnitRangeViewMode(UNIT_RANGE_NONE);

	// loose layer data
    m_retail_nav_padding = false;
	tiles.clear();
	L3.clear();
	L4.clear();
	counter_attack_post_enemy.clear();
	counter_attack_post_player.clear();
	enemy_ai_groups.clear();
    ai_alliance_contacts.clear();
    ai_scout_claimed_members.clear();
    ai_last_observer_id = -1;
    ai_last_observer_position.Clear();
	next_enemy_ai_group_id = 1;
	enemy_ai_groups_initialized = false;
	// START/ESCAPE/TARGET all belong to the loaded mission, not the map
    // object's lifetime. TARGET was previously left behind across reloads.
	start.clear();
	escape.clear();
    target.clear();
	// Queued company previews are owned by MainFrame, not this map.
	deployment_mode = false;
	deployment_preview_unit = nullptr;
	// loose units layer
	Lunit.clear();
	// loose units list
	for (int k = 0; k < units.size(); k++)
		delete units[k];
	units.clear();
	unit_selection = NULL;

	// EN group state belongs to this tactical map only.
	active_group = 0;
	box_group_active = false;
	box_group_units.clear();
	for (auto& g : group_units)
		g.clear();
	group_move_active = false;
	group_move_units.clear();
	group_move_unit_id = -1;
	group_move_target.Clear();
	group_move_reserve_one_shot = false;

	// loose selection array
	select.clear();
	L1_flags.clear();


	if (pic)
		delete[] pic;
	pic = NULL;
	pic_y_buffer.clear();
	screen_pixels.clear();
	hud_surface_height = 0;
	screen_surface_width = 0;

	// delete events 
	if (events)
		delete events;
	events = NULL;

	ClearHUDbuttons();

	selected_event = NULL;
	unit_sel_land_preference = true;
	w_unit_hud = true;
	pnm_selection = NULL;
	anm_selection = NULL;

	msel.clear();

	filter.clear();

	// sounds stuff
	sound_selection = NULL;
	if (sounds)
		delete sounds;
	sounds = NULL;

	if (saves)
		delete saves;
	saves = NULL;

	// reset gamma to make correctio recalculation
	last_gamma = 0.0;

	// default mission parameters
	params.Clear();

	// reset mission-end flow state
	m_mission_end_shown = false;
	m_mission_end_ack = false;
	m_mission_end_req = MissionEndRequest();
	m_mission_end_fired = false;
	m_mission_losses = MissionLossStats();
	m_tactical_round = 1;
	m_commander_death_queue.clear();
	m_commander_death_active = false;
    m_objective_notify_queue.clear();
    m_objective_notify_active = false;
	m_start_text_pending = false;

	SetDefaultRenderFilter(NULL);
	SetRenderFilter(NULL);

	units_view_debug_mode = false;
	show_map_cheat = false;

	// unlock map
	ResumeUnitRanging(true);
	ReleaseMap();
}


// create blank map
int SpellMap::Create(SpellData* spelldata, const char* terr_name, int x, int y)
{
	// loose old map data
	Close();

	// lock map before doing anything
	LockMap();
	HaltUnitRanging(true);

	// set terrain
	terrain = spelldata->GetTerrain(terr_name);
	if (!terrain)
	{
		Close();
		return(1);
	}

	// set map size
	x_size = x;
	y_size = y;

	// load L1 sprite indices
	tiles.resize(x_size * y_size);
	L1_flags.resize(x_size * y_size);

	// filter mask
	filter.assign(x_size * y_size, NULL);

	// generate plain map
	for (int k = 0; k < (x_size * y_size); k++)
	{
		tiles[k].SetL1(terrain->GetSpriteWild("PLA00_??", Terrain::RANDOM), 2);
		tiles[k].SetL2(NULL, 0);
	}

	// get tile flags from context data
	SyncL1flags();

	// create selections maps
	select.assign(x_size * y_size, 0x00);

	// prefetch pointers to common stuff needed fast when rendering
	start_sprite = terrain->GetSprite("START");
	escape_sprite = terrain->GetSprite("CIEL");
    // Original T11/PUST/DEVAST archives have CIEL.DTA but no TARGET.DTA.
    // Both goal command types need the same authored red-cross glyph.
    target_sprite = terrain->GetSprite("TARGET");
    if (!target_sprite)
        target_sprite = escape_sprite;

	// reset scroller
	scroller.Reset();

	// create events
	events = new SpellMapEvents(this);
	events->ResetEvents();

	// create sounds layer
	sounds = new MapSounds(spelldata, x_size, y_size);

	// make save slots
	saves = new Saves(this);

	// initialize view range calculator
	unit_view = new ViewRange(this);
	unit_range = new MoveRange(this);
	unit_view->PrepareUnitsViewMask();
	unit_view->ClearUnitsView(ViewRange::ClearMode::RESET);

	SortUnits();

	// unlock map
	is_valid = true;
	ResumeUnitRanging(true);
	ReleaseMap();

	return(0);
}

// Load MAP from file
int SpellMap::Load(wstring& path, SpellData* spelldata)
{
	last_error = "";

	// loose old map data
	Close();

	// default map file
	map_path = path;
	def_path = L"";

	// DEF file
	SpellDEF* def = NULL;

	// Strategic mission resolution may return lowercase .def (including on
	// case-insensitive Windows filesystems).  Checking only for uppercase
	// ".DEF" treats a valid text MissionData file as binary DTA and interprets
	// bytes 4..7 ("ionD") as an impossible L1 sprite count.
	std::wstring map_extension = std::filesystem::path(path).extension().wstring();
	std::transform(map_extension.begin(), map_extension.end(), map_extension.begin(),
		[](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
	if (map_extension == L".def")
	{
		// --- this is DEF file: parse it ---

		// load DEF file
		try {
			def = new SpellDEF(path);
		}
		catch (const runtime_error&) {
			last_error = string_format("Loading map DEF file '%ls' failed!", path.c_str());
			Close();
			return(1);
		}

		// parse mission data
		SpellDefSection* mission_data = def->GetSection("MissionData");
		if (!mission_data || !mission_data->Size())
		{
			// likely not a valid DEF file
			last_error = string_format("MissionData section not found if map DEF file '%ls'!", map_path.c_str());
			delete def;
			Close();
			return(1);
		}

		std::wstring dta_path = L"";
		for (int k = 0; k < mission_data->Size(); k++)
		{
			SpellDefCmd* cmd = (*mission_data)[k];
			if (cmd->name.compare("MissionMap") == 0)
			{
				// --- *.MAP file definition ---				
				if (cmd->parameters->size() != 1)
				{
					last_error = string_format("Wrong parameters count in command '%s'!", cmd->full_command.c_str());
					delete def;
					Close();
					return(1);
				}

				// make map path				
				// old code:
				// dta_path = (std::filesystem::path(map_path).parent_path() / std::filesystem::path(cmd->parameters->at(0))).wstring() + ".DTA";

				// patched:
				dta_path = (std::filesystem::path(map_path).parent_path() / std::filesystem::path(cmd->parameters->at(0))).wstring();
				dta_path += L".DTA";
			}
		}
		if (dta_path.empty())
		{
			last_error = string_format("Map name command MissionMap() not found in DEF file '%ls'!", map_path.c_str());
			delete def;
			Close();
			return(1);
		}

		// store mew DTA and DEF file paths
		def_path = path;
		map_path = dta_path;
	}


	// --- Load MAP file to buffer
	// try open file
	ifstream fr(map_path, ios::in | ios::binary | ios::ate);
	if (!fr.is_open())
	{
		last_error = string_format("Loading map DTA file '%ls' failed!", map_path.c_str());
		if (def)
			delete def;
		Close();
		return(1);
	}

	// read to local buffer and close
	streampos flen = fr.tellg();
	fr.seekg(0);
	vector<uint8_t> map_buffer(flen);
	fr.read((char*)map_buffer.data(), flen);
	fr.close();
	unsigned char* data = map_buffer.data();
	unsigned char* dend = map_buffer.data() + map_buffer.size();


	// get L1 data offset
	//int L1_offset = *(int32_t*)data;
	data += 4;

	// get L1 sprites list size
	int L1_count = *(int32_t*)data;
	data += 4;
	if (L1_count > 4095)
	{
		last_error = string_format("More than %d sprites in terrain layer!", L1_count);
		if (def)
			delete def;
		Close();
		return(1);
	}

	// version check (actually dunno what is that but it's always the same and looks like version code)
	if (*data++ != 0x12)
	{
		last_error = string_format("Unknown DTA file version 0x%02X!", data[-1]);
		if (def)
			delete def;
		Close();
		return(1);
	}

	// get map size
	this->x_size = *(int16_t*)data;
	data += 2;
	this->y_size = *(int16_t*)data;
	data += 2;

	// get map terrain name
	std::memset((void*)this->terrain_name, '\0', sizeof(this->terrain_name));
	std::memcpy((void*)this->terrain_name, data, 13);
	data += 13;

	// try to get terrain data pointer
	this->terrain = spelldata->GetTerrain(this->terrain_name);
	if (!this->terrain)
	{
		last_error = string_format("Map DTA files references unknown terrain '%s'!", this->terrain_name);
		if (def)
			delete def;
		Close();
		return(1);
	}

	// back ref to spellcross data
	this->spelldata = spelldata;

	//////////////
	///// L1 /////
	//////////////

	// load list of used L1 sprites
	vector<Sprite*> sprites;
	sprites.assign(L1_count, NULL);
	for (auto& sprite : sprites)
	{
		// read sprite name		
		char name[9];
		std::memset((void*)name, '\0', sizeof(name));
		std::memcpy((void*)name, (void*)data, 8);
		data += 8;

		// try to get sprite's data
		sprite = terrain->GetSprite(name);
		if (!sprite)
		{
			// not found!
			last_error = string_format("Map DTA terrain layer references unknown sprite name '%s'!", name);
			if (def)
				delete def;
			Close();
			return(1);
		}
	}

	// load L1 sprite indices
	tiles.resize(x_size * y_size);
	L1_flags.resize(x_size * y_size);
	for (auto& tile : tiles)
	{
		// get cell code
		int16_t code = *(int16_t*)data;
		data += 2;

		// extract sprite index
		int sid = code & 0x0FFF;

		// elevation code
		int elev = code >> 12;

		// put sprite ref to map array
		if (sid >= L1_count)
		{
			// out of available range
			last_error = string_format("Map DTA terrain layer sprite index %d out of range!", sid);
			if (def)
				delete def;
			Close();
			return(1);
		}
		tile.SetL1(sprites[sid], elev);

	}
	// get tile flags from context data
	SyncL1flags();

    // The original DOS map loader marks outer rows non-traversable even
    // when they contain real scenery instead of PLA00 filler tiles. Do not
    // infer retail identity from the percentage of grey cells: four of the
    // 75 original English DTAs fail that check. Custom DLC/editor map names
    // remain exempt unless their scenario opts into original MNN_NN format.
    m_retail_nav_padding = spellcross_tactical::IsOriginalMissionMapStem(
        std::filesystem::path(map_path).stem().string());

	//////////////
	///// L2 /////
	//////////////

	// read count of L2 sprites
	int L2_count = *(int32_t*)data;
	data += 4;
	if (L2_count > 255)
	{
		Close();
		return(1);
	}

	// load list of used L2 sprites
	sprites.assign(L2_count, NULL);
	for (auto& sprite : sprites)
	{
		// read sprite name
		char name[9];
		std::memset((void*)name, '\0', sizeof(name));
		std::memcpy((void*)name, (void*)data, 8);
		data += 8;

		// try to get sprite's data
		sprite = terrain->GetSprite(name);
		if (!sprite)
		{
			// not found!
			last_error = string_format("Map DTA objects layer references unknown sprite name '%s'!", name);
			if (def)
				delete def;
			Close();
			return(1);
		}
	}

	// load L2 sprite indices
	for (auto& tile : tiles)
	{
		// get sprite index
		int sid = *(uint8_t*)data++;
		// get sprite flags
		int code = *(uint8_t*)data++;

		// put sprite ref to map array
		if (sid > L2_count)
		{
			// out of available range
			last_error = string_format("Map DTA objects layer sprite index %d out of range!", sid);
			if (def)
				delete def;
			Close();
			return(1);
		}
		tile.SetL2((sid) ? sprites[sid - 1] : NULL, code);
	}

	//////////////////////////////
	///// L3 - ANM animation /////
	//////////////////////////////

	// read count of ANM used
	int L3_count = *(int32_t*)data; data += 4;

	// load list of used L3 sprites
	if (L3_count)
	{
		vector<AnimL1*> anims(L3_count);
		for (int k = 0; k < L3_count; k++)
		{
			// read anim name
			char name[9];
			std::memset((void*)name, '\0', sizeof(name));
			std::memcpy((void*)name, (void*)data, 8);
			data += 8;

			// try to get sprite's data
			anims[k] = this->terrain->GetANM(name);
			if (!anims[k])
			{
				// not found!
				last_error = string_format("Map DTA ANM layer references unknown sprite name '%s'!", name);
				if (def)
					delete def;
				Close();
				return(1);
			}
		}

		// decode animation locations
		if (L3_count)
		{
			// get total ANM items count
			int L3_items = *(int32_t*)data; data += 4;

			// for each item:
			L3.reserve(L3_items);
			for (int k = 0; k < L3_items; k++)
			{
				// initial frame offset
				int frame_ofs = *data++;
				// frames count limit, ###note: this may be actually frames count from offset???
				// ###todo: findout why frame offset is byte and frames count word??? Maybe it is byte limit, and another byte of whatever?
				int frame_limit = *(int16_t*)data; data += 2;
				// x,y position in map
				int x_pos = *(int16_t*)data; data += 2;
				int y_pos = *(int16_t*)data; data += 2;
				// animation ID
				int aid = *(int16_t*)data; data += 2;
				if (aid >= L3_count)
				{
					last_error = string_format("Map DTA ANM layer animation index %d out of range!", aid);
					if (def)
						delete def;
					Close();
					return(1);
				}

				// put new animation entry to list
				//MapLayer3* anim = new MapLayer3(anims[aid], x_pos, y_pos, frame_ofs, frame_limit);
				L3.emplace_back(anims[aid], x_pos, y_pos, frame_ofs, frame_limit);

			}

		}

	}

	//////////////////////////////
	///// L4 - PNM animation /////
	//////////////////////////////

	// read count of L4 animations
	int L4_count = *(int32_t*)data; data += 4;

	// load list of used L3 sprites
	vector<AnimPNM*> pnims(L4_count);
	for (int k = 0; k < L4_count; k++)
	{
		// read anim name
		char name[9];
		std::memset((void*)name, '\0', sizeof(name));
		std::memcpy((void*)name, (void*)data, 8);
		data += 8;

		// try to get sprite's data
		pnims[k] = this->terrain->GetPNM(name);
		if (!pnims[k])
		{
			// not found!
			last_error = string_format("Map DTA PNM layer references unknown sprite name '%s'!", name);
			if (def)
				delete def;
			Close();
			return(1);
		}
	}

	// decode animation locations
	if (L4_count)
	{
		// get total PNM items count
		int L4_items = *(int32_t*)data; data += 4;

		// for each item:
		for (int k = 0; k < L4_items; k++)
		{
			// 17 bytes per record

			// initial frame offset
			int frame_ofs = *data++;
			// frames count limit, ###note: this may be actually frames count from offset???
			// ###todo: findout why frame offset is byte and frames count word??? Maybe it is byte limit, and another byte of whatever?
			int frame_limit = *(uint16_t*)data; data += 2;
			// x,y position in map
			int x_pos = *(uint16_t*)data; data += 2;
			int y_pos = *(uint16_t*)data; data += 2;
			// animation ID
			int pid = *(uint16_t*)data; data += 2;
			// origin shift in pixels, ###todo: really 4-byte integers??? Seems strange waste of memory
			// ###note: the coordinates seem to be in y,x order for whatever reason
			int y_ofs = *(int32_t*)data; data += 4;
			int x_ofs = *(int32_t*)data; data += 4;
			if (pid >= L4_count)
			{
				last_error = string_format("Map DTA PNM layer animation index %d out of range!", pid);
				if (def)
					delete def;
				Close();
				return(1);
			}

			// put new animation entry to list
			//MapLayer4* pnim = new MapLayer4(pnims[pid], x_pos, y_pos, x_ofs, y_ofs, frame_ofs, frame_limit);
			L4.emplace_back(pnims[pid], x_pos, y_pos, x_ofs, y_ofs, frame_ofs, frame_limit);
		}

	}

	////////////////////////////////////////////////
	///// L5 - Other Side counter-attack posts /////
	////////////////////////////////////////////////

	if (data + sizeof(uint32_t) > dend)
	{
		last_error = string_format("Possibly corrupted map DTA file '%s'!", map_path);
		if (def) delete def;
		Close();
		return(1);
	}
	int L5_count = *(int32_t*)data; data += 4;
	if (L5_count < 0 || data + (size_t)L5_count * sizeof(uint16_t) > dend)
	{
		last_error = string_format("Possibly corrupted map DTA file '%s'!", map_path);
		if (def) delete def;
		Close();
		return(1);
	}
	counter_attack_post_enemy.clear();
	counter_attack_post_enemy.reserve(L5_count);
	for (int k = 0; k < L5_count; k++)
	{
		int pxy = *(uint16_t*)data; data += 2;
		counter_attack_post_enemy.push_back(MapXY(pxy % x_size, pxy / x_size));
	}

	/////////////////////////////////////////////
	///// L6 - Alliance counter-attack posts /////
	/////////////////////////////////////////////

	if (data + sizeof(uint32_t) > dend)
	{
		last_error = string_format("Possibly corrupted map DTA file '%s'!", map_path);
		if (def) delete def;
		Close();
		return(1);
	}
	int L6_count = *(int32_t*)data; data += 4;
	if (L6_count < 0 || data + (size_t)L6_count * sizeof(uint16_t) > dend)
	{
		last_error = string_format("Possibly corrupted map DTA file '%s'!", map_path);
		if (def) delete def;
		Close();
		return(1);
	}
	counter_attack_post_player.clear();
	counter_attack_post_player.reserve(L6_count);
	for (int k = 0; k < L6_count; k++)
	{
		int pxy = *(uint16_t*)data; data += 2;
		counter_attack_post_player.push_back(MapXY(pxy % x_size, pxy / x_size));
	}

	//////////////////////////
	///// L7 - Sounds #1 /////
	//////////////////////////

	std::vector<SpellSample*> L7_list;
	sounds = new MapSounds(spelldata, x_size, y_size);
	int L7_names_count = *(int32_t*)data; data += 4;
	for (int k = 0; k < L7_names_count; k++)
	{
		char name[9];
		char* pstr = name;
		while (*data)
			*pstr++ = *data++;
		data++;
		*pstr = '\0';
		auto snd_ref = spelldata->sounds->GetSample(name);
		if (!snd_ref && spelldata->sounds->GetSamplesCount() > 0)
		{
			last_error = string_format("Map DTA sound #1 layer references unknown sound resource name '%s'!", name);
			if (def)
				delete def;
			Close();
			return(1);
		}
		L7_list.push_back(snd_ref); // nullptr is valid in intentional silent mode
		/*auto sound = new SpellSound(spelldata->sounds->channels,snd_ref);
		sounds->list.push_back(sound);*/
	}
	int L7_count = *(int32_t*)data; data += 4;
	for (int k = 0; k < L7_count; k++)
	{
		int pxy = *(uint16_t*)data; data += 2;
		int sid = (int)*data; data++;
		if (sid >= L7_names_count)
		{
			last_error = string_format("Map DTA sound #1 layer sound index %d ouf of range!", sid);
			if (def)
				delete def;
			Close();
			return(1);
		}
		sounds->sounds.emplace_back(MapXY(pxy % x_size, pxy / x_size), L7_list[sid], MapSound::SoundType::LOOP);
	}
	sounds->InitSounds();
	sounds->UpdateMaps();

	//////////////////////////
	///// L8 - Sounds #2 /////
	//////////////////////////

	int L8_names_count = *(int32_t*)data; data += 4;
	vector<SpellSample*> L8_sounds;
	for (int k = 0; k < L8_names_count; k++)
	{
		char name[9];
		char* pstr = name;
		while (*data)
			*pstr++ = *data++;
		data++;
		*pstr = '\0';
		auto snd_ref = spelldata->sounds->GetSample(name);
		if (!snd_ref && spelldata->sounds->GetSamplesCount() > 0)
		{
			last_error = string_format("Map DTA sound #2 layer references unknown sound resource name '%s'!", name);
			if (def)
				delete def;
			Close();
			return(1);
		}
		L8_sounds.push_back(snd_ref); // nullptr is valid in intentional silent mode
	}
	int L8_count = *(int32_t*)data; data += 4;
	for (int k = 0; k < L8_count; k++)
	{
		int pxy = *(uint16_t*)data; data += 2;
		int sid = (int)*data; data++;
		if (sid >= L8_names_count)
		{
			last_error = string_format("Map DTA sound #2 layer sound index %d ouf of range!", sid);
			if (def)
				delete def;
			Close();
			return(1);
		}
		sounds->sounds.emplace_back(MapXY(pxy % x_size, pxy / x_size), L8_sounds[sid], MapSound::SoundType::RANDOM);
	}


	//////////////////////////////////////
	///// Other map arrays and stuff /////
	//////////////////////////////////////

	// create selections maps
	select.assign(x_size * y_size, 0x00);

	// filter mask
	filter.resize(x_size * y_size, NULL);

	// init unit pointer PNM
	pnm_sipka = MapLayer4(spelldata->gres.pnm_sipka);

	// create events list
	events = new SpellMapEvents(this);

	// make save slots
	saves = new Saves(this);

	//////////////////////////
	///// Load DEF stuff /////
	//////////////////////////
	int last_unit_index = 0;
	if (def)
	{
		// parse mission data
		SpellDefSection* mission_data = def->GetSection("MissionData");
if (!mission_data || !mission_data->Size())
{
	last_error = "MissionData section not found in DEF file!";
	delete def;
	Close();
	return(1);
}

		for (int k = 0; k < mission_data->Size(); k++)
		{
			SpellDefCmd* cmd = (*mission_data)[k];
			if (cmd->name.compare("AddStartSquare") == 0)
			{
				// --- AddStartSquare(s) ---				
				for (int p = 0; p < cmd->parameters->size(); p++)
				{
					int xy = stoi(cmd->parameters->at(p));
					MapXY coor;
					coor.y = (xy / x_size);
					coor.x = xy - coor.y * x_size;
					if (!coor.IsSelected())
					{
						last_error = string_format("Position %d out of valid range in command '%s'!", xy, cmd->full_command.c_str());
						delete def;
						Close();
						return(1);
					}
					start.push_back(coor);
				}
			}
			else if (cmd->name.compare("AddEscapeSquare") == 0)
			{
				// --- AddStartSquare(s) ---				
				for (int p = 0; p < cmd->parameters->size(); p++)
				{
					int xy = stoi(cmd->parameters->at(p));
					MapXY coor;
					coor.y = (xy / x_size);
					coor.x = xy - coor.y * x_size;
					if (!coor.IsSelected())
					{
						last_error = string_format("Position %d out of valid range in command '%s'!", xy, cmd->full_command.c_str());
						delete def;
						Close();
						return(1);
					}
					escape.push_back(coor);
				}
			}
			else if (cmd->name.compare("AddTargetSquare") == 0)
			{
				// --- AddTargetSquare(s) ---				
				for (int p = 0; p < cmd->parameters->size(); p++)
				{
					int xy = stoi(cmd->parameters->at(p));
					MapXY coor;
					coor.y = (xy / x_size);
					coor.x = xy - coor.y * x_size;
					if (!coor.IsSelected())
					{
						last_error = string_format("Position %d out of valid range in command '%s'!", xy, cmd->full_command.c_str());
						delete def;
						Close();
						return(1);
					}
					target.push_back(coor);
				}
			}
			else if (cmd->name.compare("AddUnit") == 0)
			{
				// --- AddUnit(unit_order, unit_id, position, experience, man_count, unit_behave, name) ---				
				if (cmd->parameters->size() != 7)
				{
					// failed - not enough parameters
					last_error = string_format("Wrong parameter count in command '%s'!", cmd->full_command.c_str());
					delete def;
					Close();
					return(1);
				}

				// make void unit
				MapUnit* unit = new MapUnit(this);

				// always os
				unit->is_enemy = 1;

				// unit index within map (identifier)
				unit->id = stoi(cmd->parameters->at(0));

				// unit type index
				int unit_type_id = stoi(cmd->parameters->at(1));

				// try fetch unit record from spelldata
				unit->unit = spelldata->units->GetUnit(unit_type_id);
				if (!unit->unit)
				{
					last_error = string_format("Unknown unit type %d parameter in command '%s'!", unit_type_id, cmd->full_command.c_str());
					delete unit;
					delete def;
					Close();
					return(1);
				}

				// position
				int xy = stoi(cmd->parameters->at(2));
				unit->coor.y = (xy / x_size);
				unit->coor.x = xy - unit->coor.y * x_size;
				if (!unit->coor.IsSelected())
				{
					last_error = string_format("Unit position %d out of valid range in command '%s'!", xy, cmd->full_command.c_str());
					delete def;
					Close();
					return(1);
				}

				// experience
				unit->InitExperience(stoi(cmd->parameters->at(3)) + 1);

				// man count
				unit->man = (std::min)(stoi(cmd->parameters->at(4)), unit->unit->cnt);


				// unit behaviour type
				unit->behave = cmd->parameters->at(5).c_str();
				if (unit->behave == MapUnitType::Unknown)
				{
					last_error = string_format("Unit behaviour '%s' not recognized in command '%s'!", cmd->parameters->at(5).c_str(), cmd->full_command.c_str());
					delete def;
					Close();
					return(1);
				}

				// unit active (to change in game mode)
				unit->is_active = 1;

				// copy unit name
				unit->name = "";
				auto& custom_name = cmd->parameters->at(6);
				if (custom_name.size() && custom_name.compare("-") != 0)
					unit->name = custom_name;

				// initial action points
				unit->ResetAP();

				unit->dig_level = 0;
				unit->commander_id = 0;
				unit->is_commander = false;
				unit->morale = 100;

				// add unit to list
				units.push_back(unit);
			}
			else if (cmd->name.compare("AddSpecialEvent") == 0)
			{
				// --- Event definitions: AddSpecialEvent(type, position, index, probability) ---
				if (events->AddSpecialEvent(spelldata, def, cmd))
				{
					// failed
					last_error = events->GetLastError();
					delete def;
					Close();
					return(1);
				}
			}
			else if (cmd->name.compare("AddMissionObjective") == 0)
			{
				// --- Mission objectives: treating them as events too				
				if (events->AddMissionObjective(spelldata, def, cmd))
				{
					// failed
					last_error = events->GetLastError();
					delete def;
					Close();
					return(1);
				}
			}
			else if (cmd->name.compare("NightMission") == 0)
			{
				// --- Night mission flag
				params.is_night = true;
			}
			else if (cmd->name.compare("MissionMap") == 0)
			{
				// placeholder to not generate errors
			}
			else
			{
				// unknown stuff in MissionData
				last_error = string_format("Unknown command '%s'!", cmd->full_command.c_str());
				delete def;
				Close();
				return(1);
			}
		}
		// parse mission parameters
		SpellDefSection* mission_params = def->GetSection("MissionParameters");
		if (!mission_params)
		{
			last_error = string_format("MissionParameters section not found in map DEF file!");
			delete def;
			Close();
			return(1);
		}
		for (int k = 0; k < mission_params->Size(); k++)
		{
			SpellDefCmd* cmd = (*mission_params)[k];

			std::vector<std::string> cmd_list = { "MissionText", "MissionStartText", "MissionEndOKText", "MissionEndBadText" };
			std::vector<std::string*> cmd_dest = { &params.mission_text, &params.start_text, &params.end_ok_text, &params.end_bad_text };
			for (int k = 0; k < cmd_list.size(); k++)
			{
				if (cmd->name.compare(cmd_list[k]) == 0)
				{
					if (cmd->parameters->size() != 1)
					{
						last_error = string_format("%s command not found in MissionParameters section in map DEF file!", cmd_list[k].c_str());
						delete mission_params;
						delete def;
						Close();
						return(1);
					}
					*cmd_dest[k] = cmd->parameters->at(0);
					if (!spelldata->texts->GetText(*cmd_dest[k]))
					{
						// resource not found - ignore because first mission has invalid record...
						/*delete mission_params;
						delete def;
						Close();
						return(1);*/
					}
				}
			}
		}
		delete mission_params;

		delete def;

	}

	// initialize events
	events->ResetEvents();

	// reset scroller
	scroller.Reset();

	// select some unit
	if (units.size())
		unit_selection = units[0];

	// initial sorting of units to map
	SortUnits();

	// clear units view range map
	unit_view = new ViewRange(this);
	unit_view->PrepareUnitsViewMask();
	unit_view->ClearUnitsView(ViewRange::ClearMode::RESET);

	// init range maps
	unit_range = new MoveRange(this);

	// prefetch pointers to common stuff needed fast when rendering
	start_sprite = terrain->GetSprite("START");
	escape_sprite = terrain->GetSprite("CIEL");
    target_sprite = terrain->GetSprite("TARGET");
    if (!target_sprite)
        target_sprite = escape_sprite;

	// map should be valid from this point
	is_valid = true;

	// ViewRange/MoveRange constructors deliberately start their worker threads
	// halted (was_halted=1). Unlike Create(), Load() did not resume them.
	// Later nested Halt()/Resume(false) calls only restore that original halted
	// state, so every MOVE preview can stay permanently empty after loading a
	// fresh mission. Loading a tactical save takes a different path and already
	// calls ResumeUnitRanging(true), explaining the inconsistent repro.
	// Start both workers after all mission data and their buffers exist.
	ResumeUnitRanging(true);

	// done
	return(0);
}

// save map DTA file
int SpellMap::SaveDTA(std::wstring path)
{
	last_error = "";

	// try open file
	ofstreamext fw(path, ios::out | ios::binary | ios::trunc);
	if (!fw.is_open())
		return(1);

	// prepare L1 map and list of used sprites
	std::vector<Sprite*> L1_list;
	std::vector<uint16_t> L1_map;
	for (auto tile : tiles)
	{
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L1_list.begin(), L1_list.end(), tile.L1);
		if (sid == L1_list.end())
			L1_list.push_back(tile.L1);
		sid = std::find(L1_list.begin(), L1_list.end(), tile.L1);
		// make map tile sprite id
		uint16_t tid = (sid - L1_list.begin());
		if (tid > 0x0FFF)
		{
			// failed - too many sprites in L1!
			last_error = string_format("Saving DTA file: too many sprites (>%d) in terrain layer!", tid - 1);
			fw.close();
			return(1);
		}
		// add elevation
		tid += (((uint16_t)tile.elev) << 12);
		L1_map.push_back(tid);
	}
	uint32_t L1_count = L1_list.size();

	// write L1 data offset
	uint32_t L1_offset = L1_count * 8 + 0x1A;
	fw.write((uint32_t)L1_offset);

	// write L1 sprites count
	fw.write((uint32_t)L1_count);

	// version ID
	fw.write((uint8_t)0x12);

	// write map size
	fw.write((uint16_t)x_size);
	fw.write((uint16_t)y_size);

	// terrain name	
	char terr_name[13];
	memset(terr_name, '\0', sizeof(terr_name));
	memcpy(terr_name, terrain->name.c_str(), strnlen_s(terrain->name.c_str(), sizeof(terr_name)));
	fw.write(terr_name, sizeof(terr_name));

	// write sprites names
	for (auto spr : L1_list)
	{
		// non terminated 8 chars
		char name[8];
		memset(name, '\0', sizeof(name));
		memcpy(name, spr->name.c_str(), strnlen_s(spr->name.c_str(), sizeof(name)));
		fw.write(name, sizeof(name));
	}

	// write L1 map
	fw.write((char*)L1_map.data(), L1_map.size() * sizeof(uint16_t));

	// prepare L2 map and list of used sprites
	std::vector<Sprite*> L2_list;
	std::vector<uint16_t> L2_map;
	for (auto tile : tiles)
	{
		// check sprite presence in the list, eventually add new
		uint16_t tid = 0x0000;
		if (tile.L2)
		{
			auto sid = std::find(L2_list.begin(), L2_list.end(), tile.L2);
			if (sid == L2_list.end())
				L2_list.push_back(tile.L2);
			sid = std::find(L2_list.begin(), L2_list.end(), tile.L2);
			// make map tile sprite id
			tid = (sid - L2_list.begin()) + 1;
			if (tid > 0xFF)
			{
				// failed - too many sprites in L2!
				last_error = string_format("Saving DTA file: too many sprites (>%d) in objects layer!", tid - 1);
				fw.close();
				return(1);
			}
		}

		// add flags
		tid += (((uint16_t)(tile.flags)) << 8);
		L2_map.push_back(tid);
	}
	uint32_t L2_count = L2_list.size();

	// write L2 sprites count
	fw.write((uint32_t)L2_count);

	// write L2 sprites names
	for (auto spr : L2_list)
	{
		// non terminated 8 chars
		char name[8];
		memset(name, '\0', sizeof(name));
		memcpy(name, spr->name.c_str(), strnlen_s(spr->name.c_str(), sizeof(name)));
		fw.write(name, sizeof(name));
	}

	// write L2 map
	fw.write((char*)L2_map.data(), L2_map.size() * sizeof(uint16_t));



	// prepare L3 list of used sprites, write names
	std::vector<AnimL1*> L3_list;
	for (auto anm : L3)
	{
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L3_list.begin(), L3_list.end(), anm.anim);
		if (sid == L3_list.end())
			L3_list.push_back(anm.anim);
		if (L3_list.size() > 65535)
		{
			// failed - too many anims
			last_error = string_format("Saving DTA file: too many animations (%d) in ANM layer!", L3_list.size());
			fw.close();
			return(1);
		}
	}
	uint32_t L3_count = L3_list.size();

	// write ANM used animations count
	fw.write((uint32_t)L3_count);

	// write ANM names list
	for (auto anm : L3_list)
	{
		// write non terminated 8 char names
		char name[8];
		memset(name, '\0', sizeof(name));
		memcpy(name, anm->name, strnlen_s(anm->name, sizeof(name)));
		fw.write(name, sizeof(name));
	}

	// write ANM items count in map
	if (L3_count)
		fw.write((uint32_t)L3.size());

	// write ANM items in map
	for (auto anm : L3)
	{
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L3_list.begin(), L3_list.end(), anm.anim);
		// make anm id
		auto aid = (sid - L3_list.begin());

		// randomize first frame offset
		uint8_t ofs = rand() % anm.anim->frames.size();
		fw.write((uint8_t)ofs);

		// write frames limit (or whatever it is)
		fw.write((uint16_t)anm.frame_limit);

		// write map position
		fw.write((uint16_t)anm.x_pos);
		fw.write((uint16_t)anm.y_pos);

		// write ANM id
		fw.write((uint16_t)aid);
	}



	// prepare L4 list of used sprites, write names
	std::vector<AnimPNM*> L4_list;
	for (auto pnm : L4)
	{
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L4_list.begin(), L4_list.end(), pnm.anim);
		if (sid == L4_list.end())
			L4_list.push_back(pnm.anim);
		if (L4_list.size() > 255)
		{
			// failed - too many anims
			last_error = string_format("Saving DTA file: too many animations (%d) in PNM layer!", L4_list.size());
			fw.close();
			return(1);
		}
	}
	uint32_t L4_count = L4_list.size();

	// write PNM used animations count
	fw.write((uint32_t)L4_count);

	// write PNM names list
	for (auto pnm : L4_list)
	{
		// write non terminated 8 char names
		char name[8];
		memset(name, '\0', sizeof(name));
		memcpy(name, pnm->name, strnlen_s(pnm->name, sizeof(name)));
		fw.write(name, sizeof(name));
	}

	// write PNM items count in map
	if (L4_count)
		fw.write((uint32_t)L4.size());

	// write PNM items in map
	for (auto pnm : L4)
	{
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L4_list.begin(), L4_list.end(), pnm.anim);
		// make pnm id
		auto aid = (sid - L4_list.begin());

		// randomize first frame offset
		uint8_t ofs = rand() % pnm.anim->frames.size();
		fw.write((uint8_t)ofs);

		// write frames limit (or whatever it is)
		fw.write((uint16_t)pnm.frame_limit);

		// write map position
		fw.write((uint16_t)pnm.x_pos);
		fw.write((uint16_t)pnm.y_pos);

		// write PNM id
		fw.write((uint16_t)aid);

		// write PNM origin offset (y,x order for whatever reason)
		fw.write((int32_t)pnm.y_ofs);
		fw.write((int32_t)pnm.x_ofs);
	}


	// write original DTA L5 Other Side counter-attack positions
	fw.write((uint32_t)counter_attack_post_enemy.size());
	for (auto pos : counter_attack_post_enemy)
	{
		auto pxy = ConvXY(pos);
		fw.write((uint16_t)pxy);
	}

	// write original DTA L6 Alliance counter-attack positions
	fw.write((uint32_t)counter_attack_post_player.size());
	for (auto pos : counter_attack_post_player)
	{
		auto pxy = ConvXY(pos);
		fw.write((uint16_t)pxy);
	}




	// prepare L7 list of used sounds
	std::vector<SpellSample*> L7_list;
	int L7_count = 0;
	for (auto snd : sounds->sounds)
	{
		if (snd.GetType() != MapSound::SoundType::LOOP)
			continue;
		L7_count++;
		// check sound presence in the list, eventually add new
		auto sid = std::find(L7_list.begin(), L7_list.end(), snd.GetSample());
		if (sid == L7_list.end())
			L7_list.push_back(snd.GetSample());
		if (L7_list.size() > 255)
		{
			// failed - too many unique sounds
			last_error = string_format("Saving DTA file: too many used sound (%d) in sounds #1 layer!", L7_list.size());
			fw.close();
			return(1);
		}
	}
	uint32_t L7_list_size = L7_list.size();

	// write unique sounds count
	fw.write((uint32_t)L7_list_size);

	// write unique sounds names list
	for (auto snd : L7_list)
	{
		// write zero-terminated names
		fw.write(snd->name, strlen(snd->name) + 1);
	}

	// write sound items count in map
	if (L7_list_size)
		fw.write((uint32_t)L7_count);
	if (L7_count > 255)
	{
		// too many sounds placed
		last_error = string_format("Saving DTA file: too many placed sound (%d) instances in sounds #1 layer!", L7_count);
		fw.close();
		return(1);
	}

	// write sound items in map
	for (auto snd : sounds->sounds)
	{
		if (snd.GetType() != MapSound::SoundType::LOOP)
			continue;
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L7_list.begin(), L7_list.end(), snd.GetSample());
		// make pnm id
		auto sndid = (sid - L7_list.begin());

		// write position (combined xy)
		auto mxy = snd.GetPosition();
		fw.write((uint16_t)ConvXY(mxy));

		// write sound id
		fw.write((uint8_t)sndid);
	}



	// prepare L8 list of used sounds
	std::vector<SpellSample*> L8_list;
	int L8_count = 0;
	for (auto snd : sounds->sounds)
	{
		if (snd.GetType() != MapSound::SoundType::RANDOM)
			continue;
		L8_count++;
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L8_list.begin(), L8_list.end(), snd.GetSample());
		if (sid == L8_list.end())
			L8_list.push_back(snd.GetSample());
		if (L8_list.size() > 255)
		{
			// failed - too many unique sounds
			last_error = string_format("Saving DTA file: too many used sound (%d) in sounds #2 layer!", L8_list.size());
			fw.close();
			return(1);
		}
	}
	uint32_t L8_list_size = L8_list.size();

	// write unique sounds count
	fw.write((uint32_t)L8_list_size);

	// write unique sounds names list
	for (auto snd : L8_list)
	{
		// write zero-terminated names
		fw.write(snd->name, strlen(snd->name) + 1);
	}

	// write sound items count in map
	if (L8_list_size)
		fw.write((uint32_t)L8_count);
	if (L8_count > 255)
	{
		// too many sounds placed
		last_error = string_format("Saving DTA file: too many placed sound (%d) instances in sounds #2 layer!", L8_count);
		fw.close();
		return(1);
	}

	// write sound items in map
	for (auto snd : sounds->sounds)
	{
		if (snd.GetType() != MapSound::SoundType::RANDOM)
			continue;
		// check sprite presence in the list, eventually add new
		auto sid = std::find(L8_list.begin(), L8_list.end(), snd.GetSample());
		// make pnm id
		auto sndid = (sid - L8_list.begin());

		// write position (combined xy)
		auto mxy = snd.GetPosition();
		fw.write((uint16_t)ConvXY(mxy));

		// write sound id
		fw.write((uint8_t)sndid);
	}


	// write unknown termination (likely some other optional list, but dunno what is it)
	fw.write((uint32_t)0);

	// close file
	fw.close();

	// update map path
	map_path = path;

	return(0);
}

// save map DEF file
int SpellMap::SaveDEF(std::wstring path)
{
	last_error = "";

	// renumber unit IDs to be compatible with spellcross
	if (SortUnitIDs())
	{
		// failed
		last_error = string_format("Saving map DEF file: assigning units IDs failed! Most likely too many units or more than two SpecUnits.");
		return(1);
	}

	std::string mission_data = "MissionData {\n";

	// MissionMap()
	auto map_name = wstring2string(std::wstring(filesystem::path(map_path).stem()));
	mission_data += "    MissionMap(" + map_name + ")\n";

	// list of static enemy units
	for (auto unit : units)
	{
		std::string name = unit->name;
		if (name.empty())
			name = "-";
		mission_data += string_format("    AddUnit(%d,%d,%d,%d,%d,%s,%s)\n", unit->id, unit->unit->type_id, ConvXY(unit->coor), (std::max)(0, unit->experience_init - 1), unit->man, unit->behave.GetString().c_str(), name.c_str());
	}

	// place events:
	std::vector<SpellMapEventRec::EvtTypes> event_types = {
		SpellMapEventRec::EvtTypes::EVT_MISSION_START,
		SpellMapEventRec::EvtTypes::EVT_SEE_PLACE,
		SpellMapEventRec::EvtTypes::EVT_SEE_UNIT,
		SpellMapEventRec::EvtTypes::EVT_TRANSPORT_UNIT,
		SpellMapEventRec::EvtTypes::EVT_SAVE_UNIT,
		SpellMapEventRec::EvtTypes::EVT_DESTROY_UNIT,
		SpellMapEventRec::EvtTypes::EVT_DESTROY_OBJ,
		SpellMapEventRec::EvtTypes::EVT_DESTROY_ALL };

	// repeat for events and objectives separately:
	std::string event_data = "";
	int event_id = 1;
	for (int o = 0; o < 2; o++)
	{
		// for each event type:
		for (auto evt_type : event_types)
		{
			// for each event:
			for (auto evt : events->GetEvents())
			{
				if (evt->evt_type != evt_type || evt->is_objective == o)
					continue;
				auto [head_chunk, data_chunk] = evt->FormatDEFrecord(&event_id);
				mission_data += head_chunk;
				event_data += data_chunk;
			}
		}
	}

	// place start squares
	int num = 0;
	for (auto pos : start)
	{
		if (num >= 10)
		{
			mission_data += ")\n";
			num = 0;
		}
		if (!num)
			mission_data += "    AddStartSquare(";
		else
			mission_data += ",";
		mission_data += string_format("%d", ConvXY(pos));
		num++;
	}
	if (!start.empty())
		mission_data += ")\n";

	// place escape squares
	num = 0;
	for (auto pos : escape)
	{
		if (num >= 10)
		{
			mission_data += ")\n";
			num = 0;
		}
		if (!num)
			mission_data += "    AddEscapeSquare(";
		else
			mission_data += ",";
		mission_data += string_format("%d", ConvXY(pos));
		num++;
	}
	if (!escape.empty())
		mission_data += ")\n";

	// place target squares
	num = 0;
	for (auto pos : target)
	{
		if (num >= 10)
		{
			mission_data += ")\n";
			num = 0;
		}
		if (!num)
			mission_data += "    AddEscapeSquare(";
		else
			mission_data += ",";
		mission_data += string_format("%d", ConvXY(pos));
		num++;
	}
	if (!target.empty())
		mission_data += ")\n";

	// night mission flag
	if (params.is_night)
		mission_data += "    NightMission()\n";

	mission_data += "}\n\n";

	// generate mission parameters
	std::string mission_params = "MissionParameters {\n";
	mission_params += "    Time(t)\n"; // this is likely constant in all maps?
	// don't know what happens when empty resource is used (first map has non-existent resources)
	mission_params += string_format("    MissionText(%s)\n", params.mission_text.c_str());
	mission_params += string_format("    MissionStartText(%s)\n", params.start_text.c_str());
	mission_params += string_format("    MissionEndOKText(%s)\n", params.end_ok_text.c_str());
	mission_params += string_format("    MissionEndBadText(%s)\n", params.end_bad_text.c_str());
	mission_params += "}\n";

	// append event data
	std::string def_data = mission_data + event_data + mission_params;

	// try open file
	ofstream fw(path, ios::out | ios::trunc);
	if (!fw.is_open())
		return(1);

	// write DEF
	fw.write(def_data.c_str(), def_data.size());

	// close file
	fw.close();

	return(0);
}


