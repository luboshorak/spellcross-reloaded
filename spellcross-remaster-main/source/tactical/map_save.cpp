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


namespace scsave
{
	static constexpr uint32_t MAGIC = 0x56435353; // 'SSCV'
	static constexpr uint32_t VERSION = 9;

	template<typename T>
	inline void write(std::ostream& os, const T& v)
	{
		static_assert(std::is_trivially_copyable_v<T>, "scsave::write expects POD/trivial type");
		os.write(reinterpret_cast<const char*>(&v), sizeof(T));
	}

	template<typename T>
	inline bool read(std::istream& is, T& v)
	{
		static_assert(std::is_trivially_copyable_v<T>, "scsave::read expects POD/trivial type");
		is.read(reinterpret_cast<char*>(&v), sizeof(T));
		return bool(is);
	}

	inline void write_string(std::ostream& os, const std::string& s)
	{
		uint32_t n = (uint32_t)s.size();
		write(os, n);
		if (n) os.write(s.data(), n);
	}

	inline bool read_string(std::istream& is, std::string& s)
	{
		uint32_t n = 0;
		if (!read(is, n)) return false;
		s.assign(n, '\0');
		if (n) is.read(&s[0], n);
		return bool(is);
	}

	// JSON-ish: "key": "VALUE" (hlavika nen strict JSON kvli backslashm)
	inline bool ExtractQuotedField2(const std::string& text, const char* key, std::string& out)
	{
		std::string needle = std::string("\"") + key + "\"";
		size_t p = text.find(needle);
		if (p == std::string::npos) return false;

		p = text.find(':', p);
		if (p == std::string::npos) return false;

		p = text.find('"', p);
		if (p == std::string::npos) return false;
		p++;

		size_t e = text.find('"', p);
		if (e == std::string::npos) return false;

		out = text.substr(p, e - p);
		return true;
	}
}

// MapUnitType <-> string (MapUnitType je wrapper s GetString())
static std::string MapUnitTypeToString(MapUnitType& t)
{
	return t.GetString();
}
static MapUnitType MapUnitTypeFromString(const std::string& s)
{
	if (s == "Unknown")        return MapUnitType::Unknown;
	if (s == "PatrolUnit")     return MapUnitType::PatrolUnit;
	if (s == "WaitForContact") return MapUnitType::WaitForContact;
	if (s == "NormalUnit")     return MapUnitType::NormalUnit;
	if (s == "ToughDefence")   return MapUnitType::ToughDefence;
	if (s == "EnemyUnit")   return MapUnitType::EnemyUnit;
	if (s == "MissionUnit") return MapUnitType::MissionUnit;
	if (s == "ArmyUnit")    return MapUnitType::ArmyUnit;
	if (s == "SpecUnit")    return MapUnitType::SpecUnit;
	if (s == "VoluntUnit")  return MapUnitType::VoluntUnit;
	// SpecUnit1/SpecUnit2 fallback (pouv se v event exportu)
	if (s == "SpecUnit1" || s == "SpecUnit2") return MapUnitType::SpecUnit;
	return MapUnitType::Unknown;
}

struct ScsaveUnitLink
{
	int32_t parent_id = -1;
	int32_t child_id = -1;
	int32_t creator_event_idx = -1;
};

// jednotn zpis/ten MapUnit bez pointer
static void scsave_write_unit(std::ostream& os, SpellData* data, MapUnit* u, SpellMapEvents* evt_ctx)
{
	scsave::write(os, (int32_t)u->id);
	scsave::write(os, (int32_t)(u->unit ? u->unit->type_id : -1));

	scsave::write(os, (int32_t)u->coor.x);
	scsave::write(os, (int32_t)u->coor.y);

	scsave::write(os, (int32_t)u->experience);
	scsave::write(os, (int32_t)u->experience_level);
	scsave::write(os, (int32_t)u->man);
	scsave::write(os, (int32_t)u->wounded);
	scsave::write(os, (int32_t)u->damage_remainder);
	scsave::write(os, (uint8_t)(u->difficulty_adjusted ? 1 : 0));
	scsave::write(os, (int32_t)u->action_points);

	scsave::write(os, (int32_t)u->dig_level);
	scsave::write(os, (int32_t)u->dig_turns);
	scsave::write(os, (int32_t)u->idle_turns);
	// v7: complete morale/status state.
	scsave::write(os, (double)u->morale);
	scsave::write(os, (int32_t)u->panic_turns);
	scsave::write(os, (int32_t)u->paralyze_turns);
	scsave::write(os, (int32_t)u->freeze_turns);
	// v9: healing vulnerability survives save/Continue until own AP refill.
	scsave::write(os, (uint8_t)(u->healing ? 1 : 0));

	scsave::write(os, (uint8_t)u->is_active);
	scsave::write(os, (uint8_t)u->is_enemy);
	scsave::write(os, (uint8_t)u->hide);
	scsave::write(os, (uint8_t)u->was_moved);
	scsave::write(os, (uint8_t)u->is_event);
	scsave::write(os, (uint8_t)u->was_seen);
	scsave::write(os, (int32_t)u->is_visible);

	scsave::write(os, (uint8_t)u->radar_up);
	scsave::write(os, (int32_t)u->altitude);
	scsave::write(os, (int32_t)u->azimuth);
	scsave::write(os, (int32_t)u->azimuth_turret);
	scsave::write(os, (int32_t)u->frame);

	scsave::write_string(os, MapUnitTypeToString(u->spec_type));
	scsave::write_string(os, MapUnitTypeToString(u->behave));

	scsave::write(os, (int32_t)u->commander_id);
	scsave::write(os, (uint8_t)u->is_commander);
	// v2: strategic hierarchy metadata needed to preserve original formation
	// HUD marks and bonuses when a tactical battle save is resumed.
	scsave::write(os, (uint32_t)u->strategic_uid);
	scsave::write(os, (int32_t)u->formation_level);
	scsave::write(os, (int32_t)u->formation_attack_bonus);
	scsave::write(os, (int32_t)u->formation_defence_bonus);
	// v3: persistent hierarchy membership + commander-host level mask.
	scsave::write(os, (int32_t)u->formation_id);
	scsave::write(os, (uint8_t)u->formation_commander_mask);
	// v4: installed technology modifiers from strategic UPGRADES.DEF.
	scsave::write(os, (int32_t)u->upgrade_move_bonus);
	scsave::write(os, (int32_t)u->upgrade_defence_bonus);
	scsave::write(os, (int32_t)u->upgrade_attack_bonus);
	scsave::write(os, (int32_t)u->upgrade_attack_count_bonus);
	scsave::write(os, (int32_t)u->upgrade_range_bonus);

	scsave::write_string(os, std::string(u->name));

	int32_t parent_id = u->parent ? (int32_t)u->parent->id : -1;
	int32_t child_id = u->child ? (int32_t)u->child->id : -1;
	int32_t creator_evt = (u->creator_event && evt_ctx) ? evt_ctx->GetEventID(u->creator_event) : -1;

	scsave::write(os, parent_id);
	scsave::write(os, child_id);
	scsave::write(os, creator_evt);
}

static bool scsave_read_unit(std::istream& is, uint32_t version, SpellMap* map, SpellData* data, MapUnit*& out_u, ScsaveUnitLink& out_link)
{
	int32_t id = -1, type_id = -1;
	int32_t x = 0, y = 0;
	int32_t exp = 0, exp_lvl = 1, man = 1, wounded = 0, damage_remainder = 0, ap = 1;
	uint8_t difficulty_adjusted = 0;
	int32_t dig_lvl = 0, dig_turns = 0, idle_turns = 0;
	double morale = 100.0;
	int32_t panic_turns = 0, paralyze_turns = 0, freeze_turns = 0;
	uint8_t healing = 0;
	uint8_t is_active = 0, is_enemy = 0, hide = 0, was_moved = 0, is_event = 0, was_seen = 0;
	int32_t is_visible = 0;
	uint8_t radar_up = 0;
	int32_t altitude = 0, azim = 0, azim_tur = 0, frame = 0;
	std::string spec_s, beh_s;
	int32_t commander_id = 0;
	uint8_t is_commander = 0;
	uint32_t strategic_uid = 0;
	int32_t formation_level = 0;
	int32_t formation_attack_bonus = 0;
	int32_t formation_defence_bonus = 0;
	int32_t formation_id = 0;
	uint8_t formation_commander_mask = 0;
	int32_t upgrade_move_bonus = 0;
	int32_t upgrade_defence_bonus = 0;
	int32_t upgrade_attack_bonus = 0;
	int32_t upgrade_attack_count_bonus = 0;
	int32_t upgrade_range_bonus = 0;
	std::string name;

	if (!scsave::read(is, id) || !scsave::read(is, type_id)) return false;
	if (!scsave::read(is, x) || !scsave::read(is, y)) return false;

	if (!scsave::read(is, exp) || !scsave::read(is, exp_lvl) || !scsave::read(is, man) || !scsave::read(is, wounded)) return false;
	if (version >= 6)
	{
		if (!scsave::read(is, damage_remainder) || !scsave::read(is, difficulty_adjusted)) return false;
	}
	if (!scsave::read(is, ap)) return false;
	if (!scsave::read(is, dig_lvl) || !scsave::read(is, dig_turns) || !scsave::read(is, idle_turns)) return false;
	if (version >= 7)
	{
		if (!scsave::read(is, morale) || !scsave::read(is, panic_turns) ||
			!scsave::read(is, paralyze_turns) || !scsave::read(is, freeze_turns)) return false;
	}

	if (version >= 9 && !scsave::read(is, healing)) return false;

	if (!scsave::read(is, is_active) || !scsave::read(is, is_enemy) || !scsave::read(is, hide) || !scsave::read(is, was_moved) ||
		!scsave::read(is, is_event) || !scsave::read(is, was_seen) || !scsave::read(is, is_visible)) return false;

	if (!scsave::read(is, radar_up) || !scsave::read(is, altitude) || !scsave::read(is, azim) || !scsave::read(is, azim_tur) || !scsave::read(is, frame)) return false;

	if (!scsave::read_string(is, spec_s) || !scsave::read_string(is, beh_s)) return false;

	if (!scsave::read(is, commander_id) || !scsave::read(is, is_commander)) return false;
	if (version >= 2)
	{
		if (!scsave::read(is, strategic_uid) ||
			!scsave::read(is, formation_level) ||
			!scsave::read(is, formation_attack_bonus) ||
			!scsave::read(is, formation_defence_bonus)) return false;
	}
	if (version >= 3)
	{
		if (!scsave::read(is, formation_id) ||
			!scsave::read(is, formation_commander_mask)) return false;
	}
	else
	{
		// Best-effort compatibility for v1/v2 tactical saves.
		formation_id = commander_id;
		if (is_commander)
			formation_commander_mask = formation_level >= 3 ? 0x04 : formation_level == 2 ? 0x02 : 0x01;
	}
	if (version >= 4)
	{
		if (!scsave::read(is, upgrade_move_bonus) ||
			!scsave::read(is, upgrade_defence_bonus) ||
			!scsave::read(is, upgrade_attack_bonus) ||
			!scsave::read(is, upgrade_attack_count_bonus) ||
			!scsave::read(is, upgrade_range_bonus)) return false;
	}

	if (!scsave::read_string(is, name)) return false;

	int32_t parent_id = -1, child_id = -1, creator_evt = -1;
	if (!scsave::read(is, parent_id) || !scsave::read(is, child_id) || !scsave::read(is, creator_evt)) return false;

	MapUnit* u = new MapUnit(map);
	u->id = id;
	u->unit = (data && data->units) ? data->units->GetUnit(type_id) : NULL;

	u->coor.x = x; u->coor.y = y;

	u->experience = exp;
	u->experience_level = exp_lvl;
	u->man = man;
	u->wounded = wounded;
	u->damage_remainder = (std::clamp)((int)damage_remainder, 0, 999);
	u->difficulty_adjusted = (difficulty_adjusted != 0);
	u->action_points = ap;

	u->dig_level = dig_lvl;
	u->dig_turns = (std::max)(0, (int)dig_turns);
	u->idle_turns = (std::max)(0, (int)idle_turns);
	u->morale = (std::clamp)(morale, 0.0, 100.0);
	u->panic_turns = (std::clamp)((int)panic_turns, 0, 2);
	u->paralyze_turns = (std::max)(0, (int)paralyze_turns);
	u->freeze_turns = (std::max)(0, (int)freeze_turns);
	u->healing = healing != 0 && u->man > 0;

	u->is_active = is_active;
	u->is_enemy = is_enemy;
	u->hide = hide;
	u->was_moved = was_moved;
	u->is_event = is_event;
	u->was_seen = was_seen;
	u->is_visible = is_visible;

	u->radar_up = radar_up;
	u->altitude = altitude;
	u->azimuth = azim;
	u->azimuth_turret = azim_tur;
	u->frame = frame;

	// The save stores the deployed radar flag and frame, but not the transient
	// in_animation pointer. A deployed radar is drawn from gr_action's final
	// animation frame, not gr_base's folded static sprite. Reattach that
	// resource after a disk load without replaying the action or spending AP.
	// Keep the saved azimuth: while deployed it is already in the action
	// animation's coordinate system (OnHUDradarToggle).
	if (u->radar_up && u->unit && u->unit->isActionToggleRadar() &&
		u->unit->gr_action && u->unit->gr_action->anim.frames > 0)
	{
		u->in_animation = u->unit->gr_action;
		u->frame_stop = u->unit->action_fsu_frames > 0
			? (std::min)(u->unit->action_fsu_frames, u->in_animation->anim.frames)
			: u->in_animation->anim.frames;
		u->frame = u->frame_stop - 1;
	}

	u->spec_type = MapUnitTypeFromString(spec_s);
	u->behave = MapUnitTypeFromString(beh_s);

	u->commander_id = commander_id;
	u->is_commander = is_commander;
	u->strategic_uid = strategic_uid;
	u->formation_id = formation_id;
	u->formation_commander_mask = formation_commander_mask;
	u->formation_level = formation_level;
	u->formation_attack_bonus = formation_attack_bonus;
	u->formation_defence_bonus = formation_defence_bonus;
	u->upgrade_move_bonus = upgrade_move_bonus;
	u->upgrade_defence_bonus = upgrade_defence_bonus;
	u->upgrade_attack_bonus = upgrade_attack_bonus;
	u->upgrade_attack_count_bonus = upgrade_attack_count_bonus;
	u->upgrade_range_bonus = upgrade_range_bonus;

	// Pvodn kd (chybn):
	// std::memset(u->name, 0, sizeof(u->name));
	// std::strncpy(u->name, name.c_str(), sizeof(u->name) - 1);

	// Opraven kd pro std::string:
	u->name.clear();
	u->name = name;

	out_link.parent_id = parent_id;
	out_link.child_id = child_id;
	out_link.creator_event_idx = creator_evt;

	out_u = u;
	return true;
}


bool SpellMap::CanSavePausedBattle() const
{
	// The save format stores map state, while these phases also need live
	// movement, combat and AI queues to resume correctly.
	if (enemy_turn_running || panic_turn_running || group_move_active ||
		reaction_fire_active || !reaction_fire_queue.empty())
		return false;

	return std::none_of(units.begin(), units.end(), IsUnitBusy);
}

int SpellMap::SaveGameStateToFile(const std::wstring& path)
{
	spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
		"Tactical save requested; companies=%llu",
		static_cast<unsigned long long>(units.size()));
	if (!IsLoaded() || !saves)
		return 1;

	SpellMap::SavedState tmp;
	saves->Save(&tmp);

	std::ofstream f(std::filesystem::path(path), std::ios::out | std::ios::binary | std::ios::trunc);
	if (!f.good())
		return 2;

	// Header
	f << "{\n";
	f << "  \"format\": \"spellcross_map_editor_save\",\n";
	f << "  \"version\": " << scsave::VERSION << ",\n";
	f << "  \"map_path\": \"" << wstring2string(GetTopPath()) << "\",\n";
	f << "  \"note\": \"Binary payload follows after marker\",\n";
	f << "  \"payload\": \"__BINARY__\"\n";
	f << "}\n";
	f << "\n--PAYLOAD--\n";

	// Payload header
	scsave::write(f, scsave::MAGIC);
	scsave::write(f, scsave::VERSION);
	scsave::write(f, (int32_t)game_difficulty);

	// --- TILES ---
	{
		uint32_t n = (uint32_t)tmp.tiles.size();
		scsave::write(f, n);
		for (auto& t : tmp.tiles)
		{
			std::string l1 = (t.L1 ? std::string(t.L1->name) : "");
			std::string l2 = (t.L2 ? std::string(t.L2->name) : "");
			scsave::write_string(f, l1);
			scsave::write_string(f, l2);
			scsave::write(f, (int32_t)t.elev);
			scsave::write(f, (uint8_t)t.flags);
			scsave::write(f, (int32_t)t.hp);
		}
	}

	// --- UNITS ---
	{
		uint32_t n = (uint32_t)tmp.units.size();
		scsave::write(f, n);

		for (auto* u : tmp.units)
			scsave_write_unit(f, spelldata, u, tmp.events);

		int32_t sel_id = (tmp.sel_unit ? (int32_t)tmp.sel_unit->id : -1);
		scsave::write(f, sel_id);

		// EN group slots are persistent tactical state in the English original
		// (one group byte is stored on each unit).  Persist membership and which
		// slot is selected, but never serialize a transient in-progress move.
		scsave::write(f, (int32_t)active_group);
		for (int g = 1; g <= 8; ++g)
		{
			uint32_t gcnt = (uint32_t)group_units[g].size();
			scsave::write(f, gcnt);
			for (int id : group_units[g])
				scsave::write(f, (int32_t)id);
		}
	}

	// --- EVENTS ---
	{
		auto& evts = tmp.events->GetEvents();
		uint32_t ecnt = (uint32_t)evts.size();
		scsave::write(f, ecnt);

		for (auto* e : evts)
		{
			scsave::write(f, (int32_t)e->evt_type);
			scsave::write(f, (uint8_t)e->is_objective);
			scsave::write(f, (int32_t)e->probability);
			scsave::write(f, (uint8_t)e->is_done);
			scsave::write(f, (uint8_t)e->hide);
			scsave::write(f, (int32_t)e->trig_unit_id);
			scsave::write(f, (int32_t)e->position.x);
			scsave::write(f, (int32_t)e->position.y);

			scsave::write_string(f, e->video);

			// texts: SpellMapEventMessageRec { text, is_done }
			{
				uint32_t tcnt = (uint32_t)e->texts.size();
				scsave::write(f, tcnt);
				for (auto& msg : e->texts)
				{
					std::string text_name = msg.text ? msg.text->name : "";
					scsave::write_string(f, text_name);
					scsave::write(f, (uint8_t)(msg.is_done ? 1 : 0));
				}
			}

			// event units: SpellMapEventUnitRec { unit, is_placed }
			{
				uint32_t ucnt = (uint32_t)e->units.size();
				scsave::write(f, ucnt);
				for (auto& eu : e->units)
				{
					scsave::write(f, (uint8_t)(eu.is_placed ? 1 : 0));
					scsave_write_unit(f, spelldata, eu.unit, tmp.events);
				}
			}
		}
	}

	// --- UNITS_VIEW ---
	{
		uint32_t n = (uint32_t)tmp.units_view.size();
		scsave::write(f, n);
		for (auto v : tmp.units_view)
			scsave::write(f, (int32_t)v);
	}

	// --- ORIGINAL OTHER SIDE GROUP/ORDER STATE (v5+) ---
	{
		scsave::write(f, (uint8_t)(tmp.enemy_ai_groups_initialized ? 1 : 0));
		scsave::write(f, (int32_t)tmp.next_enemy_ai_group_id);
		uint32_t gcnt = (uint32_t)tmp.enemy_ai_groups.size();
		scsave::write(f, gcnt);
		for (const auto& g : tmp.enemy_ai_groups)
		{
			scsave::write(f, (int32_t)g.id);
			MapUnitType beh = g.behavior;
			scsave::write_string(f, MapUnitTypeToString(beh));
			scsave::write(f, (uint16_t)g.order);
			scsave::write(f, (int32_t)g.target_group_id);
			scsave::write(f, (int32_t)g.target_unit_id);
			scsave::write(f, (int32_t)g.target_point_index);
			scsave::write(f, (int32_t)g.target_pos.x);
			scsave::write(f, (int32_t)g.target_pos.y);
			scsave::write(f, (int32_t)g.leader_unit_id);
			scsave::write(f, (int32_t)g.strongest_unit_id);
			scsave::write(f, (int32_t)g.speed);
			scsave::write(f, (int32_t)g.strength);
			scsave::write(f, (uint8_t)(g.contacted ? 1 : 0));
			uint32_t ucnt = (uint32_t)g.unit_ids.size();
			scsave::write(f, ucnt);
			for (int uid : g.unit_ids) scsave::write(f, (int32_t)uid);
		}
	}

	f.close();
	return f.fail() ? 3 : 0;
}


static bool ExtractQuotedField(const std::string& text, const char* key, std::string& out)
{
	// hled: "key": "VALUE"
	std::string needle = std::string("\"") + key + "\"";
	size_t p = text.find(needle);
	if (p == std::string::npos) return false;

	p = text.find(':', p);
	if (p == std::string::npos) return false;

	// najdi prvn uvozovku po dvojtece
	p = text.find('"', p);
	if (p == std::string::npos) return false;
	p++;

	size_t e = text.find('"', p);
	if (e == std::string::npos) return false;

	out = text.substr(p, e - p);
	return true;
}

int SpellMap::LoadGameStateFromFile(const std::wstring& path)
{
	spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE", "Loading tactical save");
	// Loading a save from the main/strategic menu does not require a tactical
	// map to be active. Load() below constructs the Saves object.
	if (!spelldata)
	{
		last_error = "Original game resources are not initialized.";
		return 1;
	}

	std::ifstream f(std::filesystem::path(path), std::ios::in | std::ios::binary);
	if (!f.good())
	{
		last_error = "Cannot open save file.";
		return 2;
	}

	std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

	// header/payload split
	const std::string marker1 = "\n--PAYLOAD--\n";
	const std::string marker2 = "\r\n--PAYLOAD--\r\n";

	size_t mpos = all.find(marker1);
	size_t mlen = marker1.size();
	if (mpos == std::string::npos)
	{
		mpos = all.find(marker2);
		mlen = marker2.size();
	}

	std::string header = (mpos == std::string::npos) ? all : all.substr(0, mpos);
	std::string payload = (mpos == std::string::npos) ? std::string() : all.substr(mpos + mlen);

	std::string map_path_s;
	if (!scsave::ExtractQuotedField2(header, "map_path", map_path_s))
	{
		last_error = "Save header missing map_path.";
		return 3;
	}

	std::wstring map_path_w(map_path_s.begin(), map_path_s.end());
	// Older *.scsave files persist an absolute development/install path.
	// In a portable release the same map may be extracted under temp/COMMON
	// or live beside the configured original data. Do not rewrite the save:
	// recover the source map using its basename when the old path is gone.
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		const fs::path original(map_path_w);
		if (!fs::is_regular_file(original, ec))
		{
			const fs::path filename = original.filename();
			const fs::path root(spelldata->spell_data_root);
			const fs::path cwd = fs::current_path(ec);
			if (!filename.empty())
			{
				const std::vector<fs::path> folders = {
					cwd / "temp" / "COMMON",
					cwd / "temp",
					root,
					root / "COMMON",
					root / "DATA",
					root / "DATA" / "COMMON"
				};
				for (const auto& folder : folders)
				{
					ec.clear();
					const fs::path found = folder / filename;
					if (fs::is_regular_file(found, ec) && !ec)
					{
						map_path_w = found.wstring();
						break;
					}
				}
			}
		}
	}
	spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
		"Tactical load stage: reloading base map");
	if (Load(map_path_w, spelldata))
	{
		const std::string mapError = last_error;
		last_error = "Failed to load base map for tactical save: " + mapError;
		return 4;
	}
	spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
		"Tactical load stage: base map loaded");

	if (payload.empty())
	{
		last_error = "Save payload is empty.";
		return 5;
	}

	std::istringstream is(payload, std::ios::binary);

	uint32_t magic = 0, ver = 0;
	if (!scsave::read(is, magic) || !scsave::read(is, ver) || magic != scsave::MAGIC)
	{
		last_error = "Invalid save payload magic.";
		return 6;
	}
	if (ver < 1 || ver > scsave::VERSION)
	{
		last_error = "Unsupported save payload version.";
		return 7;
	}

	if (ver >= 6)
	{
		int32_t difficulty = (int32_t)GameDifficulty::NORMAL;
		if (!scsave::read(is, difficulty)) return 7;
		SetGameDifficulty((GameDifficulty)(std::clamp)((int)difficulty, 0, 2));
	}
	else
	{
		SetGameDifficulty(GameDifficulty::NORMAL);
	}

	SpellMap::SavedState tmp;
	int32_t loaded_active_group = 0;
	std::array<std::vector<int>, 9> loaded_group_units;

	// --- TILES ---
	{
		uint32_t n = 0;
		if (!scsave::read(is, n)) return 8;
		tmp.tiles.resize(n);

		for (uint32_t i = 0; i < n; i++)
		{
			std::string l1, l2;
			int32_t elev = 0, hp = 0;
			uint8_t flags = 0;

			if (!scsave::read_string(is, l1) || !scsave::read_string(is, l2)) return 9;
			if (!scsave::read(is, elev) || !scsave::read(is, flags) || !scsave::read(is, hp)) return 9;

			tmp.tiles[i].L1 = l1.empty() ? NULL : terrain->GetSprite(l1.c_str());
			tmp.tiles[i].L2 = l2.empty() ? NULL : terrain->GetSprite(l2.c_str());
			tmp.tiles[i].elev = elev;
			tmp.tiles[i].flags = flags;
			tmp.tiles[i].hp = hp;
		}
	}

	// --- UNITS ---
	{
		uint32_t n = 0;
		if (!scsave::read(is, n)) return 10;

		tmp.units.reserve(n);
		std::vector<ScsaveUnitLink> links;
		links.reserve(n);

		for (uint32_t i = 0; i < n; i++)
		{
			MapUnit* u = nullptr;
			ScsaveUnitLink lk;
			if (!scsave_read_unit(is, ver, this, spelldata, u, lk)) return 11;
			tmp.units.push_back(u);
			links.push_back(lk);
		}

		int32_t sel_id = -1;
		if (!scsave::read(is, sel_id)) return 12;

		if (ver >= 8)
		{
			if (!scsave::read(is, loaded_active_group)) return 12;
			for (int g = 1; g <= 8; ++g)
			{
				uint32_t gcnt = 0;
				if (!scsave::read(is, gcnt)) return 12;
				loaded_group_units[g].reserve(gcnt);
				for (uint32_t gi = 0; gi < gcnt; ++gi)
				{
					int32_t id = -1;
					if (!scsave::read(is, id)) return 12;
					loaded_group_units[g].push_back((int)id);
				}
			}
		}

		tmp.sel_unit = NULL;
		for (auto* u : tmp.units)
			if ((int32_t)u->id == sel_id)
				tmp.sel_unit = u;

		// events container (potebujeme kvli creator_event relinku)
		tmp.events = new SpellMapEvents(this);

		// --- EVENTS ---
		uint32_t ecnt = 0;
		if (!scsave::read(is, ecnt)) return 13;
		auto definitions = events->GetEvents();

		for (uint32_t ei = 0; ei < ecnt; ei++)
		{
			auto* e = new SpellMapEventRec(this);

			int32_t evt_type = 0, prob = 100, trig_uid = -1, px = 0, py = 0;
			uint8_t is_obj = 0, is_done = 0, hide = 0;

			if (!scsave::read(is, evt_type) ||
				!scsave::read(is, is_obj) ||
				!scsave::read(is, prob) ||
				!scsave::read(is, is_done) ||
				!scsave::read(is, hide) ||
				!scsave::read(is, trig_uid) ||
				!scsave::read(is, px) ||
				!scsave::read(is, py))
				return 14;

			e->evt_type = (SpellMapEventRec::EvtTypes)evt_type;
			e->is_objective = (is_obj != 0);
			e->probability = prob;
			e->is_done = (is_done != 0);
			e->objective_notified = (is_done != 0); // suppress re-notification for already done objectives
			e->hide = (hide != 0);
			e->trig_unit = NULL;
			e->trig_unit_id = trig_uid;
			e->position.x = px;
			e->position.y = py;

			// Saves omit objective labels. Load() above has read the original DEF;
			// recover its metadata without changing the saved completion state or
			// file format (including existing saves). CleanupEvents can remove
			// earlier events, so match objective identity rather than event index.
			if (e->is_objective)
			{
				auto definition = std::find_if(definitions.begin(), definitions.end(),
					[e](const SpellMapEventRec* candidate)
					{
						if (!candidate->is_objective || candidate->evt_type != e->evt_type)
							return false;
						if (e->evt_type == SpellMapEventRec::EVT_SEE_PLACE ||
							e->evt_type == SpellMapEventRec::EVT_DESTROY_OBJ)
							return candidate->position.x == e->position.x &&
								candidate->position.y == e->position.y;
						if (e->evt_type == SpellMapEventRec::EVT_DESTROY_UNIT)
							return candidate->trig_unit_id == e->trig_unit_id;
						// Save/Transport objectives can be relinked from DEF SpecUnit
						// IDs 48/49 to the campaign commander's runtime unit ID.
						return true;
					});
				if (definition != definitions.end())
				{
					e->label = (*definition)->label;
					e->type_name = (*definition)->type_name;
					definitions.erase(definition);
				}
			}

			if (!scsave::read_string(is, e->video)) return 14;

			// texts
			{
				uint32_t tcnt = 0;
				if (!scsave::read(is, tcnt)) return 14;
				e->texts.clear();
				for (uint32_t ti = 0; ti < tcnt; ti++)
				{
					std::string text_name;
					uint8_t done = 0;
					if (!scsave::read_string(is, text_name) || !scsave::read(is, done)) return 14;

					SpellTextRec* txt = text_name.empty() ? NULL : spelldata->texts->GetText(text_name.c_str());
					if (txt)
					{
						e->texts.emplace_back(txt);
						e->texts.back().is_done = (done != 0);
					}
				}
			}

			// event units
			{
				uint32_t ucnt = 0;
				if (!scsave::read(is, ucnt)) return 14;

				e->units.clear();
				for (uint32_t ui = 0; ui < ucnt; ui++)
				{
					uint8_t placed = 0;
					if (!scsave::read(is, placed)) return 15;

					MapUnit* eu = nullptr;
					ScsaveUnitLink dummy;
					if (!scsave_read_unit(is, ver, this, spelldata, eu, dummy)) return 15;

					// push event unit record
					SpellMapEventUnitRec rec;
					rec.unit = eu;
					rec.is_placed = (placed != 0);
					e->units.push_back(rec);

					eu->creator_event = e;
					eu->is_event = true;
				}
			}

			tmp.events->AddEvent(e);
		}

		// relink parent/child + creator_event u hlavnch tmp.units
		for (size_t i = 0; i < tmp.units.size(); i++)
		{
			auto* u = tmp.units[i];
			if (links[i].parent_id >= 0) u->parent = tmp.GetUnit(links[i].parent_id);
			if (links[i].child_id >= 0) u->child = tmp.GetUnit(links[i].child_id);
			if (links[i].creator_event_idx >= 0) u->creator_event = tmp.events->GetEvent(links[i].creator_event_idx);
		}
	}

	// --- UNITS_VIEW ---
	{
		uint32_t n = 0;
		if (!scsave::read(is, n)) return 16;
		tmp.units_view.resize(n);
		for (uint32_t i = 0; i < n; i++)
		{
			int32_t v = 0;
			if (!scsave::read(is, v)) return 16;
			tmp.units_view[i] = v;
		}
	}

	// --- ORIGINAL OTHER SIDE GROUP/ORDER STATE (v5+) ---
	if (ver >= 5)
	{
		uint8_t initialized = 0;
		int32_t next_id = 1;
		uint32_t gcnt = 0;
		if (!scsave::read(is, initialized) || !scsave::read(is, next_id) || !scsave::read(is, gcnt)) return 17;
		tmp.enemy_ai_groups.clear();
		tmp.enemy_ai_groups.reserve(gcnt);
		for (uint32_t gi = 0; gi < gcnt; ++gi)
		{
			AITacticalGroup g;
			int32_t id = 0, tg = -1, tu = -1, tp = -1, tx = -1, ty = -1;
			int32_t leader = -1, strongest = -1, speed = 0, strength = 0;
			uint16_t order = 0;
			uint8_t contacted = 0;
			std::string behavior;
			if (!scsave::read(is, id) || !scsave::read_string(is, behavior) || !scsave::read(is, order) ||
				!scsave::read(is, tg) || !scsave::read(is, tu) || !scsave::read(is, tp) ||
				!scsave::read(is, tx) || !scsave::read(is, ty) || !scsave::read(is, leader) ||
				!scsave::read(is, strongest) || !scsave::read(is, speed) || !scsave::read(is, strength) ||
				!scsave::read(is, contacted)) return 17;
			g.id = id;
			g.behavior = MapUnitTypeFromString(behavior);
			g.order = (order <= (uint16_t)AIGroupOrder::KAMIKAZE_MOVE_ATTACK) ? (AIGroupOrder)order : AIGroupOrder::NONE;
			g.target_group_id = tg; g.target_unit_id = tu; g.target_point_index = tp;
			g.target_pos = MapXY(tx, ty);
			g.leader_unit_id = leader; g.strongest_unit_id = strongest;
			g.speed = speed; g.strength = strength; g.contacted = (contacted != 0);
			uint32_t ucnt = 0;
			if (!scsave::read(is, ucnt)) return 17;
			g.unit_ids.reserve(ucnt);
			for (uint32_t ui = 0; ui < ucnt; ++ui)
			{
				int32_t uid = -1; if (!scsave::read(is, uid)) return 17; g.unit_ids.push_back(uid);
			}
			tmp.enemy_ai_groups.push_back(std::move(g));
		}
		tmp.next_enemy_ai_group_id = (std::max)(1, (int)next_id);
		tmp.enemy_ai_groups_initialized = (initialized != 0);
	}
	else
	{
		tmp.enemy_ai_groups.clear();
		tmp.next_enemy_ai_group_id = 1;
		tmp.enemy_ai_groups_initialized = false;
	}

	// apply saved state into current map
	spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
		"Tactical load stage: restoring units=%llu",
		static_cast<unsigned long long>(tmp.units.size()));
	int r = saves->Load(&tmp);
	if (r)
	{
		last_error = "Failed to apply loaded state.";
		return 20;
	}
	spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
		"Tactical load stage: restored state applied");
	if(ver < 6)
		ApplyDifficultyEnemyExperience();

	// --- Enter game mode from loaded save ---
	// The base map Load() above may or may not have reset game_mode (Close() does not
	// touch it, but game_mode could already be 1 from a previous session).
	// Always re-initialize game mode state regardless of the current value.
	{
		game_mode = 1;

		// ensure player units are ready
		for (auto* u : units)
		{
			if (!u) continue;
			u->in_placement = false;
			u->was_moved = true;
			if (!u->is_enemy)
				u->ActivateUnit();
		}

		// refresh selection/range state
		unit_selection_mod = true;
		if (unit_selection)
			spellcross_map_detail::g_attack_map_dirty_for = unit_selection;

		// rebuild event trigger links from loaded state
		// NOTE: Do NOT call events->ResetEvents() here!
		// ResetEvents() resets is_done/is_placed/hide flags which would destroy
		// the loaded save progress. We only need to relink trigger unit pointers.
		events->RelinkUnits();

		// rebuild unit ranges for the selected unit so the player can act immediately
		// Force-resume ranging worker (in case halted state leaked from Saves::Load)
		ResumeUnitRanging(true);
		if (unit_selection)
		{
			unit_range->FindRange(unit_selection);
			unit_range->WaitIdle();
			unit_view->CalcAttackRange(unit_selection, true);
		}
	}

	// Restore EN group membership only after SavedState has installed the live
	// tactical unit objects.  Old saves simply start with group mode off.
    quick_group_action_ids.clear();
	StopGroupMoveCommand(false);
	active_group = 0;
	box_group_active = false;
	box_group_units.clear();
	for (auto& g : group_units)
		g.clear();
	if (ver >= 8)
	{
		for (int g = 1; g <= 8; ++g)
		{
			for (int id : loaded_group_units[g])
			{
				MapUnit* u = GetUnit(id);
				if (!u || u->is_enemy || u->isDead())
					continue;
				RemoveUnitFromAllGroups(id);
				group_units[g].push_back(id);
			}
		}
		if (loaded_active_group >= 1 && loaded_active_group <= 8)
			active_group = loaded_active_group;
	}

	return 0;
}


// ----------------------------------------------------------------------------
// Map State Save
// ----------------------------------------------------------------------------
SpellMap::SavedState::SavedState()
{
	events = NULL;
	sel_unit = NULL;
}
SpellMap::SavedState::~SavedState()
{
	Clear();
}
// clear save position
void SpellMap::SavedState::Clear()
{
	for (auto& unit : units)
		delete unit;
	units.clear();
	units_view.clear();
	enemy_ai_groups.clear();
    ai_alliance_contacts.clear();
	next_enemy_ai_group_id = 1;
	enemy_ai_groups_initialized = false;
	mission_losses = MissionLossStats{};
	tactical_round = 0;
	sel_unit = NULL;
	tiles.clear();
	if (events)
	{
		events->ClearEvents();
		delete events;
		events = NULL;
	}
}
// get unit by its id
MapUnit* SpellMap::SavedState::GetUnit(int id)
{
	for (auto& unit : units)
		if (unit->id == id)
			return(unit);
	return(NULL);
}

SpellMap::Saves::Saves(SpellMap* parent)
{
	map = parent;
	max_saves = 0;
}
SpellMap::Saves::~Saves()
{
	for (auto& save : saves)
		delete save;
	saves.clear();
}
// clear saves, set saves count
int SpellMap::Saves::Clear(int count)
{
	for (auto& save : saves)
		delete save;
	saves.clear();
	max_saves = (std::max)(0, count);
	return(0);
}
void SpellMap::Saves::SetLimit(int count)
{
	max_saves = (std::max)(0, count);
}
// how many times can we save?
int SpellMap::Saves::canSave()
{
	return (std::max)(0, max_saves - (int)saves.size());
}
// can load state?
int SpellMap::Saves::canLoad()
{
	return(!saves.empty());
}

// save state to list
int SpellMap::Saves::Save(SpellMap::SavedState* slot)
{
	SpellMap::SavedState* save = slot;
	if (!save)
	{
		// add save slot if not provided explicitely
		saves.push_back(new SpellMap::SavedState());
		save = saves.back();
	}

	// Snapshot must not race a view/range worker and must not re-lock
	// the map when copying its already-owned event list.
	map->HaltUnitRanging(true);
	map->LockMap();

	// copy destructible tiles
	save->tiles = map->tiles;

	// make blank copy of units (no linking to events)
	save->sel_unit = NULL;
	for (auto& unit : map->units)
	{
		MapUnit* copy = new MapUnit(*unit, false);
		save->units.push_back(copy);
		// store selected unit
		if (map->GetSelectedUnit() == unit)
			save->sel_unit = copy;
	}

	// make blank copy of events
	save->events = new SpellMapEvents(map);
	for (auto& evt : map->events->GetEvents())
		save->events->AddEventAlreadyLocked(new SpellMapEventRec(evt));

	// relink inter-units links and links units-events
	for (int uid = 0; uid < map->units.size(); uid++)
	{
		MapUnit* orig = map->units[uid];
		MapUnit* copy = save->units[uid];

		// relink parent/child unit to new list
		if (orig->parent)
			copy->parent = save->GetUnit(orig->parent->id);
		if (orig->child)
			copy->child = save->GetUnit(orig->child->id);

		// relink events links to new events list
		if (orig->creator_event)
			copy->creator_event = save->events->GetEvent(map->events->GetEventID(orig->creator_event));
	}

	// save units view
	map->unit_view->ResultLock(true);
	save->units_view = map->unit_view->view;
	map->unit_view->ResultLock(false);

	// Other Side group/order state is part of the tactical position.
	save->enemy_ai_groups = map->enemy_ai_groups;
    save->ai_alliance_contacts = map->ai_alliance_contacts;
    // v8 persists a representative, not the cohort vector. Reconcile the
    // copied snapshot (never the live orders) so a surviving cohort can be
    // reconstructed even if its old representative died before this save.
    const auto alliance = map->BuildAllianceClusters();
    for (auto& group : save->enemy_ai_groups)
    {
        if (spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(group.order)) &&
            !map->ReconcileAllianceTarget(group, alliance))
        {
            // No surviving cohort: do not serialize a stale anchor that
            // could bind an unrelated current company on disk restore.
            map->SetAllianceRepresentative(group, -1);
            group.alliance_target_members.clear();
        }
    }
	save->next_enemy_ai_group_id = map->next_enemy_ai_group_id;
	save->enemy_ai_groups_initialized = map->enemy_ai_groups_initialized;
	// The statistics page must reflect the restored tactical timeline.
	save->mission_losses = map->m_mission_losses;
	save->tactical_round = map->m_tactical_round;

	map->ReleaseMap();
	map->ResumeUnitRanging(false);

	return(0);
}

// load save position (by default last one)
int SpellMap::Saves::LoadByID(int index)
{
	// select save slot
	int save_id = saves.size() - 1;
	if (index >= 0)
		save_id = index;
	if (save_id < 0 || save_id >= saves.size())
		return(1); // out of range
	SpellMap::SavedState* save = saves[save_id];

	// load slot 
	return(Load(save));
}
// load saved position from explicit slot (by default last one)
int SpellMap::Saves::Load(SpellMap::SavedState* save)
{
	if (!save)
	{
		// get last save slot of not provided
		if (canLoad())
			save = saves.back();
		else
			return(1);
	}

	// The saved position replaces tiles, units and event objects. Stop both
	// worker threads BEFORE acquiring the map mutex: they may still refer to
	// the old unit/event pointers. HaltUnitRanging waits for in-flight tasks.
	map->HaltUnitRanging(true);
	map->LockMap();

	// discard stale runtime queues tied to previous event instances
	map->unit_view->ClearEvents(true);
	map->event_list.clear();

	// replace tiles
	map->tiles = save->tiles;

	// replace events	
	map->events->ClearEventsAlreadyLocked();
	for (auto& evt : save->events->GetEvents())
		map->events->AddEventAlreadyLocked(new SpellMapEventRec(evt));

	// replace units
	map->RemoveAllUnits();
	for (auto& unit : save->units)
	{
		MapUnit* copy = new MapUnit(*unit, false);
		// Bulk restore already owns the recursive map mutex and has paused
		// range workers. Calling AddUnit() would stop/resume workers for each
		// individual company, exposing incomplete restored state. Populate the
		// roster directly; rebuild formations only after relinking all units.
		map->units.push_back(copy);
		if (unit == save->sel_unit)
			map->SelectUnit(copy);
	}

	// relink inter-units links and links units-events
	for (int uid = 0; uid < save->units.size(); uid++)
	{
		MapUnit* copy = map->units[uid];
		MapUnit* orig = save->units[uid];

		// relink parent/child unit to new list
		if (orig->parent)
			copy->parent = map->GetUnit(orig->parent->id);
		if (orig->child)
			copy->child = map->GetUnit(orig->child->id);

		// relink events links to new events list
		if (orig->creator_event)
			copy->creator_event = map->events->GetEvent(save->events->GetEventID(orig->creator_event));
	}

	// deselect event
	map->SelectEvent(NULL);

	// relink event units
	map->events->RelinkUnitsAlreadyLocked();

	// restore already-triggered but not yet fully processed events
	for (auto* evt : map->events->GetEvents())
	{
		if (!evt) continue;
		if (!evt->is_done) continue;
		if (evt->hide) continue;
		if (!evt->isDone())
			map->event_list.push_back(evt);
	}

	// resort units to tiles
	map->SortUnits();

	// update units view
	map->unit_view->ResultLock(true);
	map->unit_view->view = save->units_view;
	map->unit_view->view_mem = save->units_view;
	map->unit_view->ResultLock(false);
	map->unit_view->PrepareUnitsViewMask();

	// restore persistent Other Side tactical orders
	map->enemy_ai_groups = save->enemy_ai_groups;
    // In-memory tactical snapshots retain contact history; disk v8 has no
    // such fields and starts with an empty ledger, refreshed by next sight.
    map->ai_alliance_contacts = save->ai_alliance_contacts;
    map->ai_scout_claimed_members.clear();
    map->ai_last_observer_id = -1;
    map->ai_last_observer_position.Clear();
	map->next_enemy_ai_group_id = save->next_enemy_ai_group_id;
	map->enemy_ai_groups_initialized = save->enemy_ai_groups_initialized;
	map->m_mission_losses = save->mission_losses;
	map->SetTacticalRound(save->tactical_round);
	if (map->enemy_ai_groups_initialized)
	{
		map->PruneEnemyAIGroups();
		map->AttachUnassignedEnemyUnits();
		map->RefreshEnemyAIGroupStats();
        // Disk v8 has only the anchor. Bootstrap immediately after relinking
        // all companies, before gameplay can destroy that representative.
        const auto alliance = map->BuildAllianceClusters();
        for (auto& group : map->enemy_ai_groups)
            map->ReconcileAllianceTarget(group, alliance);
	}
	else
	{
		map->enemy_ai_groups.clear();
		map->next_enemy_ai_group_id = 1;
	}

	// AddUnit() normally recalculates formations in game mode. After bulk
	// restore, do that once, only when the complete roster has been relinked.
	if (map->isGameMode())
		map->RecalculateTacticalFormations();

	map->ReleaseMap();
	// Finish the scoped worker pause after the map state is fully committed.
	map->ResumeUnitRanging(false);

	return(0);
}

// save initial state (used when entering game mode)
int SpellMap::Saves::SaveInitial()
{
	initial.Clear();
	return(Save(&initial));
}

// restore initial state (used when leaving game mode)
int SpellMap::Saves::LoadInitial()
{
	return(Load(&initial));
}





