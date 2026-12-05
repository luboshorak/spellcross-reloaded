//=============================================================================
// Spellcross MAP related routines: Loading, saving, rendering, editting.
// 
// This code is part of Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#include "map.h"
#include "night_palette.h"
#include "pnm_frame_rules.h"
#include "runtime_diagnostics.h"
#include "unit_health_display.h"
#include "destructible_health.h"
#include "tactical_zoom.h"
#include "tactical_range_input.h"
#include "tactical_navigation_rules.h"
#include "tactical_movement_presentation.h"
#include "tactical_background_action_rules.h"
#include "tactical_ai_group_rules.h"
#include "tactical_ai_target_rules.h"
#include "tactical_reaction_fire_rules.h"
#include "predator_blast_rules.h"
#include "strategic_formation_bonus_rules.h"
#include "display_settings.h"
#include "advanced_rendering.h"
#include "render_perf.h"
#include "render_rows.h"
#include "legacy_rgb.h"
#include "gpu_postprocess.h"
#include "spellcross.h"
#include "native_pak/campaign.hpp"
#include <memory>
#include "fs_archive.h"
#include "fsu_archive.h"
#include "spell_units.h"
#include "sprites.h"
#include "other.h"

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


namespace
{
    // Tile sight and retained contact are independent (EN EXE 0x90cc4).
    static int ReadPlayerTileVisibility(SpellMap* map, SpellMap::ViewRange* view,
        const MapUnit* unit)
    {
        if (!map || !view || !unit ||
            unit->coor.x < 0 || unit->coor.y < 0 ||
            unit->coor.x >= map->x_size || unit->coor.y >= map->y_size)
            return -1;
        const int idx = map->ConvXY(unit->coor.x, unit->coor.y);
        view->ResultLock(true);
        const int visibility = idx >= 0 && static_cast<size_t>(idx) < view->view.size()
            ? view->view[idx] : -1;
        view->ResultLock(false);
        return visibility;
    }

    static void MarkObservedUnit(MapUnit* unit)
    {
        if (unit->is_visible < 2)
            unit->was_moved = true;
        unit->is_visible = 2;
        unit->was_seen = true;
        unit->attack_contact_restore = -1;
    }

    // A moving enemy must not leak its new position. Reconcile also at
    // faction boundaries (0x4deb3, 0x54381), preserving discovery history.
    static void UpdateEnemyVisibilityFromPlayerView(SpellMap* map,
        SpellMap::ViewRange* view, MapUnit* enemy, int* new_contact)
    {
        if (!map || !view || !enemy)
            return;
        const int sight = ReadPlayerTileVisibility(map, view, enemy);
        if (sight == 2 && !enemy->hide && !enemy->isDead())
        {
            if (new_contact && spellcross_tactical::IsNewEnemyContact(enemy->is_visible))
                *new_contact = 1;
            MarkObservedUnit(enemy);
        }
        else
        {
            const int contact = spellcross_tactical::ReconciledEnemyContact(
                enemy->was_seen != 0, false);
            if (enemy->is_visible != contact)
                enemy->was_moved = true;
            enemy->is_visible = contact;
            enemy->attack_contact_restore = -1;
        }
    }

    static void FinishTemporaryEnemyReveal(SpellMap* map, SpellMap::ViewRange* view,
        MapUnit* enemy)
    {
        if (!enemy || enemy->attack_contact_restore < 0)
            return;
        const int old_contact = enemy->attack_contact_restore;
        enemy->attack_contact_restore = -1;
        if (ReadPlayerTileVisibility(map, view, enemy) == 2 && !enemy->hide && !enemy->isDead())
            MarkObservedUnit(enemy);
        else
        {
            enemy->is_visible = old_contact;
            enemy->was_moved = true;
        }
    }

    static void ReconcileEnemyContactsAtPhaseBoundary(SpellMap* map,
        SpellMap::ViewRange* view)
    {
        if (!view)
            return;
        view->WaitIdle();
        view->ClearUnitsView(SpellMap::ViewRange::ClearMode::HIDE, true);
        view->AddUnitsView();
        view->WaitIdle();
        for (auto* enemy : map->units)
            if (enemy && enemy->is_enemy)
                UpdateEnemyVisibilityFromPlayerView(map, view, enemy, nullptr);
    }

} // namespace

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

// A click can follow a selection change before the next tactical Tick.
// The pointer-driven chooser must use both range maps for the new unit.
static MapUnit* g_attack_map_dirty_for = nullptr;
static MapUnit* g_move_range_dirty_for = nullptr;

//=============================================================================
// Map scroller class
//=============================================================================
// map scroller
TScroll::TScroll()
{
	Reset();
}
// update surface size
void TScroll::SetSurface(int xx, int yy)
{
	xsize = xx;
	ysize = yy;
}
tuple<int, int> TScroll::GetSurface()
{
	return tuple(xsize, ysize);
}
// reset scroller to default
void TScroll::Reset()
{
	xref = 0;
	yref = 0;
	// scroll position
	dx = 0;
	dy = 0;
	// selection size
	size = 1;
	// scroll state
	state = 0;
	// no change
	modified = 0;
	moved = false;
}
// set absolute position
void TScroll::SetPos(int x, int y)
{
	dx = x;
	dy = y;
	xref = x;
	yref = y;
	state = 0;
	modified = true;
}
// Scroll the camera without replacing the cursor position. Edge scrolling
// runs while the physical pointer is stationary, so SetPos() is not suitable.
void TScroll::PanBy(int offset_x, int offset_y)
{
	if (!offset_x && !offset_y)
		return;
	dx += offset_x;
	dy += offset_y;
	modified = true;
}
// set cursor ref. position (callwed on mouse down event)
void TScroll::SetRef(int x, int y)
{
	xref = x;
	yref = y;
	// shift active
	state = 1;
	moved = false;
}
// cursor moved to new position
void TScroll::Move(int x, int y)
{
	if (state)
	{
		// calculate scroll shift
		dx -= (x - xref);
		dy -= (y - yref);
	}
	// set new ref position
	xref = x;
	yref = y;
	// something changed
	modified = 1;
	moved = true;
}
// cursor to idle state (mouse leave or up)
int TScroll::Idle()
{
	state = 0;
	modified = 0;

	int was_moved = moved;
	moved = false;
	return(was_moved);
}
// check if there was any change in cursor 
bool TScroll::wasModified()
{
	return(modified);
}
// check if there was any change in cursor and commit the change will be processed
bool TScroll::Commit()
{
	bool mod = modified;
	modified = 0;
	return(mod);
}
// limit scroll to valid range
tuple<int, int> TScroll::CheckScroll(int x_limit, int y_limit)
{
	if (dx >= x_limit)
		dx = x_limit/* - 1*/;
	if (dx < 0)
		dx = 0;
	if (dy >= y_limit)
		dy = y_limit/* - 1*/;
	if (dy < 0)
		dy = 0;
	return { dx, dy };
}
// limit scroll to valid range (min,max)
tuple<int, int> TScroll::CheckScroll(int x_min, int y_min, int x_limit, int y_limit)
{
	if (dx >= x_limit)
		dx = x_limit/* - 1*/;
	if (dx < x_min)
		dx = x_min;
	if (dy >= y_limit)
		dy = y_limit/* - 1*/;
	if (dy < y_min)
		dy = y_min;
	return { dx, dy };
}
// return scroll position
tuple<int, int> TScroll::GetScroll()
{
	return { dx,dy };
}
// return cursor position relative to selection
tuple<int, int> TScroll::GetCursor()
{
	return { xref,yref };
}
// get selction region size
int TScroll::GetSize()
{
	return(size);
}
// resize selection size by delta
int TScroll::ResizeSelection(int delta)
{
	// change selection size
	size += delta;
	if (size < 1)
		size = 1;
	if (size > MAX_SEL_SIZE)
		size = MAX_SEL_SIZE;
	// something changed
	modified = 1;
	// return new size
	return(size);
}


//=============================================================================
// class MapSprite - Map layer 1/2 records
//=============================================================================
MapSprite::~MapSprite()
{
}
MapSprite::MapSprite()
{
	L1 = NULL;
	L2 = NULL;
	elev = 0;
	hp = 0;
	flags = 0;
	is_target = false;
	hit_pnm = NULL;
	hit_pnm_frame = 0;
}

/*MapSprite::MapSprite(Sprite* sprite)
{
	Set(sprite);
}*/

void MapSprite::SetL1(Sprite* sprite, int elev)
{
	L1 = sprite;
	if (elev >= 0)
		this->elev = elev;
	if (L1 && L1->destructible)
	{
		// init hit points
		int max_hp = L1->destructible->hp;
		if (L1->two_stage_desctruct && L1->is_destructed)
		{
			// Existing damaged wall sprites are still solid and targetable.
			// The old random range sometimes returned exactly 0 HP, leaving
			// a visible wall that subsequent DamageTarget() refused to hit.
			const int halfHp = (std::max)(1, max_hp / 2);
			hp = (std::max)(1, (std::max)((10 * max_hp) / 100, rand() % halfHp));
		}
		else if (L1->is_destructed)
			hp = 0;
		else
			hp = max_hp;
	}
}
void MapSprite::SetL2(Sprite* sprite, int flags)
{
	L2 = sprite;
	if (flags >= 0)
		this->flags = flags;
	if (L2 && L2->destructible)
	{
		// init hit points
		int max_hp = L2->destructible->hp;
		if (L2->two_stage_desctruct && L2->is_destructed)
			hp = (std::max)((10 * max_hp) / 100, rand() % (max_hp / 2));
		else if (L2->is_destructed)
			hp = 0;
		else
			hp = max_hp;
	}
}

int MapSprite::UpdateDestructible()
{
	Sprite** tile = NULL;
	if (L1 && L1->destructible)
		tile = &L1;
	else if (L2 && L2->destructible)
		tile = &L2;
	if (!tile)
		return(false);

	// Cache the original wall class before switching to its damaged sprite.
	// The alternate sprite does not have to carry the same two-stage flag.
	// At zero HP it must still be removed, even if this very shot crossed
	// both the half-damage threshold and the destruction threshold.
	const bool wasTwoStageWall = (*tile)->two_stage_desctruct;
	// An already-damaged wall can have two_stage_desctruct=false: the
	// alternate sprite points back to its intact two-stage source.
	const bool isDamagedWall = (*tile)->is_destructed && (*tile)->destructible_alt &&
		(*tile)->destructible_alt->two_stage_desctruct;
	if (wasTwoStageWall && 2 * hp < (*tile)->destructible->hp && !(*tile)->is_destructed && (*tile)->destructible_alt)
	{
		// half destruct tile
		*tile = (*tile)->destructible_alt;
	}

	if (spellcross_tactical::ShouldFinishDestruction(hp, true, (*tile)->is_destructed) &&
		(wasTwoStageWall || isDamagedWall || (*tile)->two_stage_desctruct))
	{
		// total destroy of wall
		*tile = NULL;
		flags = 0x00;
		return(true);
	}

	if (spellcross_tactical::ShouldFinishDestruction(hp, false, (*tile)->is_destructed) && (*tile)->destructible_alt)
	{
		// destroy of single destruct level object (bridge, non-walls)
		*tile = (*tile)->destructible_alt;

		// convert bridge class to water
		if (flags == 0x70)
			flags = 0x60;
		// ###todo: destroy stuff around?

		return(true);
	}

	return(false);
}

Sprite* MapSprite::GetDestructible()
{
	Sprite* destr = NULL;
	if (L1 && L1->destructible)
		destr = L1;
	else if (L2 && L2->destructible)
		destr = L2;
	return(destr);
}

int MapSprite::isDestructible()
{
	auto destr = GetDestructible();
	if (!destr)
		return(false);
	return(true);
}

int MapSprite::isTarget()
{
	auto destr = GetDestructible();
	if (!destr)
		return(false);
	return(destr->is_target);
}

int MapSprite::GetMaxHP()
{
	auto* destr = GetDestructible();
	if (!destr)
		return(0);
	return(destr->destructible->hp);
}

int MapSprite::PlayHit()
{
	SpellSound* snd = NULL;
	if (L1 && L1->destructible && L1->destructible->sound_hit)
		snd = new SpellSound(*L1->destructible->sound_hit);
	else if (L2 && L2->destructible && L2->destructible->sound_hit)
		snd = new SpellSound(*L2->destructible->sound_hit);
	if (snd)
		snd->Play(true);
	return(0);
}

int MapSprite::PlayDestruct()
{
	SpellSound* snd = NULL;
	if (L1 && L1->destructible && L1->destructible->sound_destruct)
		snd = new SpellSound(*L1->destructible->sound_destruct);
	else if (L2 && L2->destructible && L2->destructible->sound_destruct)
		snd = new SpellSound(*L2->destructible->sound_destruct);
	if (snd)
		snd->Play(true);
	return(0);
}

//=============================================================================
// class MapLayer3 - Map layer 3 record (ANM animations)
//=============================================================================
MapLayer3::MapLayer3(AnimL1* anm, int x_pos, int y_pos, int frame_ofs, int frame_limit)
{
	this->anim = anm;
	this->x_pos = x_pos;
	this->y_pos = y_pos;
	this->frame_ofs = 0;
	this->frame_limit = 0;
	this->in_placement = false;
	if (anm)
	{
		this->frame_ofs = (std::min)(frame_ofs, (int)anm->frames.size() - 1);
		this->frame_limit = (std::min)(frame_limit, (int)anm->frames.size() - 1);
	}
}
MapLayer3::~MapLayer3()
{
	anim = NULL;
}
// compare two records
bool MapLayer3::Compare(MapLayer3* anm)
{
	if (!anm)
		return(false);
	return(anm->x_pos == x_pos && anm->y_pos == y_pos && anm->anim == anim);
}

//=============================================================================
// class MapLayer4 - Map layer 4 record (PNM animations)
//=============================================================================
MapLayer4::MapLayer4(AnimPNM* pnm, int x_pos, int y_pos, int x_ofs, int y_ofs, int frame_ofs, int frame_limit)
{
	this->anim = pnm;
	this->x_pos = x_pos;
	this->y_pos = y_pos;
	this->x_ofs = x_ofs;
	this->y_ofs = y_ofs;
	this->in_placement = false;
	this->frame_ofs = 0;
	this->frame_limit = 0;
	if (pnm)
	{
		this->frame_limit = pnm_frame_rules::limit(frame_limit, pnm->frames.size());
		this->frame_ofs = pnm_frame_rules::normalize(frame_ofs, this->frame_limit);
	}
}
MapLayer4::~MapLayer4()
{
	anim = NULL;
}
// compare two records
bool MapLayer4::Compare(MapLayer4* pnm)
{
	if (!pnm)
		return(false);
	return(pnm->x_pos == x_pos && pnm->y_pos == y_pos && pnm->x_ofs == x_ofs && pnm->y_ofs == y_ofs && pnm->anim == anim);
}

//=============================================================================
// class Map
//=============================================================================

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
    if(spelldata->IsNativePak()){
        const auto logical=spelldata->NativeCampaignPath(std::filesystem::path(map_path_w).filename().string());
        if(logical.empty()){last_error="Tactical save mission is absent from the selected PAK dataset.";return 4;}
        map_path_w=logical;
    }else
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
			g_attack_map_dirty_for = unit_selection;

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

SpellMap::~SpellMap()
{
	// cleanup heap allocated stuff
	Close();
}

// lock map access (use whenever changing any map stuff because of async render)
int SpellMap::LockMap()
{
	map_lock.lock();
	return(0);
}
// release map access
int SpellMap::ReleaseMap()
{
	map_lock.unlock();
	return(0);
}

// halt unit move, view, attack range async calculator (call whenever changing map arrays or e.g. changing unit parameters)
//  optional clear_tasks=true will remove any pending tasks
void SpellMap::HaltUnitRanging(bool clear_tasks)
{
	if (unit_view)
		unit_view->Halt(clear_tasks);
	if (unit_range)
		unit_range->Halt(clear_tasks);
}

// resume halted ranging, optional resume=false will restore previous state before HaltUnitRanging()
void SpellMap::ResumeUnitRanging(bool resume)
{
	if (unit_view)
		unit_view->Resume(resume);
	if (unit_range)
		unit_range->Resume(resume);
}

// switch game mode
int SpellMap::SetGameMode(int new_mode)
{
	int old_state = game_mode;

	if (old_state != new_mode)
	{
        quick_group_action_ids.clear();
		StopGroupMoveCommand(true);
		active_group = 0;
		box_group_active = false;
		box_group_units.clear();
		for (auto& g : group_units)
			g.clear();
	}

	game_mode = new_mode;

	// entering game mode: ensure we are not in any editor "placement" state
	if (game_mode && !old_state)
	{
		// A new tactical session starts with no interrupted defensive-fire flow.
		reaction_fire_queue.clear();
		reaction_fire_active = false;
		reaction_fire_restore_selection = nullptr;

		HaltUnitRanging(true);
		LockMap();
		for (auto* u : units)
		{
			// placement dragging must never be possible in game mode
			u->in_placement = false;

			// All units begin the tactical battle with a full AP pool.  In the
			// original game any AP left at the end of a side's active phase remains
			// available for defensive fire during the opponent's movement.
			if (!u->is_enemy)
				u->ActivateUnit();
			u->ResetAP();

			// force view/range refresh
			u->was_moved = true;
		}
		// refresh selection/range maps
		unit_selection_mod = true;
		g_attack_map_dirty_for = unit_selection;

		ReleaseMap();
		ResumeUnitRanging(false);
		// Stand-alone missions already have Alliance companies at this point.
		// Campaign deployment queues them until FinishDeployment(), so a second
		// pass is required there (issue #171).
		ApplyDifficultyEnemyExperience();
		// Re-link objective trigger units (TransportUnit/SaveUnit/DestroyUnit etc.)
		events->ResetEvents();

		// If DEF objective references SpecUnit IDs (48/49), but runtime spec unit IDs differ,
		// remap objectives to actual SpecUnit(s) present on map.
		{
			std::vector<MapUnit*> spec;
			for (auto* u : units)
				if (u && !u->is_enemy && u->spec_type == MapUnitType::Values::SpecUnit)
					spec.push_back(u);

			if (!spec.empty())
			{
				bool changed = false;

				for (auto* e : events->GetEvents())
				{
					if (!e || !e->is_objective) continue;
					if (!e->isTransportSave()) continue; // SaveUnit / TransportUnit only
					if (e->trig_unit) continue;          // already linked OK

					// Typical Spellcross: SpecUnit objectives refer to unit ids 48/49
					if (e->trig_unit_id == 48)
					{
						e->trig_unit_id = spec[0]->id;
						changed = true;
					}
					else if (e->trig_unit_id == 49 && spec.size() > 1)
					{
						e->trig_unit_id = spec[1]->id;
						changed = true;
					}
					else if (e->trig_unit_id >= 0)
					{
						// fallback: if still not linked, bind to first specunit
						e->trig_unit_id = spec[0]->id;
						changed = true;
					}
				}

				if (changed)
					events->ResetEvents();
			}
		}

	}

	// leaving game mode: nothing special right now
	return(old_state);
}

// game mode
void SpellMap::SetDeploymentMode(bool on)
{
    if (deployment_mode == on) return;
    deployment_mode = on;
    deployment_blink_visible = true;
    if (!on)
        deployment_preview_unit = nullptr;
    InvalidateHUDbuttons();
}

bool SpellMap::IsDeploymentMode() const
{
    return deployment_mode;
}

int SpellMap::isGameMode()
{
	return(game_mode);
}


void SpellMap::SetGameDifficulty(GameDifficulty difficulty)
{
	int d = (std::clamp)((int)difficulty, (int)GameDifficulty::EASY, (int)GameDifficulty::HARD);
	// The English original presents only two entries.  Its selector returns
	// 0/1 and SPELCROS.EXE increments that value before storing it, therefore
	// the actual engine modes exposed there are Normal(1) and Hard(2).
	if(spelldata && spelldata->units && spelldata->units->IsEnglish() && d == (int)GameDifficulty::EASY)
		d = (int)GameDifficulty::NORMAL;
	game_difficulty = (GameDifficulty)d;
	if(saves)
		saves->SetLimit(GetTacticalSaveLimit());
}

int SpellMap::GetTacticalSaveLimit() const
{
	switch(game_difficulty)
	{
	case GameDifficulty::EASY: return 12;
	case GameDifficulty::HARD: return 6;
	case GameDifficulty::NORMAL:
	default: return 10;
	}
}

void SpellMap::AdjustEnemyExperienceForDifficulty(MapUnit* enemy)
{
	if(!enemy || !enemy->is_enemy || enemy->difficulty_adjusted)
		return;

	int rank_sum = 0;
	int rank_count = 0;
	for(auto* u : units)
	{
		if(!u || u->is_enemy || u->isDead() || !u->isActive()) continue;
		rank_sum += (std::clamp)(u->experience_level - 1, 0, 11);
		rank_count++;
	}
	if(rank_count <= 0)
		return;

	const int average_rank = rank_sum / rank_count;
	int base_rank = average_rank;
	if(game_difficulty == GameDifficulty::EASY)
		base_rank -= 1;
	else if(game_difficulty == GameDifficulty::HARD)
		base_rank += 2;
	// DOS clamps the adjusted average to 0..12 and then generates
	// base + random(0..2), capped at base+1.  The restoration currently has
	// twelve playable bonus levels (rank 0..11), so retain the original
	// distribution but clamp the representable result to rank 11.
	base_rank = (std::clamp)(base_rank, 0, 12);

	int candidate_rank = base_rank + (std::rand() % 3);
	candidate_rank = (std::min)(candidate_rank, base_rank + 1);
	candidate_rank = (std::clamp)(candidate_rank, 0, 11);
	const int candidate_level = candidate_rank + 1;
	if(enemy->experience_level < candidate_level)
		enemy->InitExperience(candidate_level);
	enemy->difficulty_adjusted = true;
}

void SpellMap::ApplyDifficultyEnemyExperience()
{
	for(auto* u : units)
		AdjustEnemyExperienceForDifficulty(u);
}

void SpellMap::FinalizeEnemyDifficultyAfterDeployment()
{
	// Do not adjust a cancelled/partial deployment, or reroll a resumed battle.
	// The per-unit difficulty_adjusted flag keeps scripted veterans intact and
	// prevents a second random roll for already adjusted enemies.
	if(!game_mode || deployment_mode)
		return;
	ApplyDifficultyEnemyExperience();
}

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
    if(spelldata&&spelldata->IsNativePak()){
        try{
            auto& p=*spelldata->NativeProvider();
            const auto& r=p.scoped_resource("COMMON.FS",std::filesystem::path(path).filename().string());
            return LoadNative(p,r.id,spelldata);
        }catch(const std::exception& e){Close();last_error=e.what();return 1;}
    }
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


    return FinishMapLoad(def,spelldata);
}

int SpellMap::LoadNative(sc::native_pak::Provider& provider,const std::string& mission_id,SpellData* game)
{
    using namespace sc::native_pak;
    last_error.clear();
    Close();
    try{
        if(!game||!game->sounds||!game->units||!game->texts)
            fail("Native map requires initialized engine resources");
        const auto& mission=provider.resource(mission_id);
        std::unique_ptr<SpellDEF> def;
        const sc::native_pak::Resource* map_record=&mission;
        if(!mission.payload.ends_with("/map.json")){
            def=std::make_unique<SpellDEF>(decode_script(parse_bytes(provider.payload(mission.id))));
            std::unique_ptr<SpellDefSection> mission_data(def->GetSection("MissionData"));
            if(!mission_data||!mission_data->Size())fail("Missing native MissionData");
            std::string map_name;
            for(auto* cmd:mission_data->GetData())if(cmd->name=="MissionMap"){
                if(!map_name.empty()||cmd->parameters->size()!=1)fail("Invalid native MissionMap");
                map_name=cmd->parameters->front();
            }
            if(map_name.empty()||map_name.find_first_of("/\\:")!=std::string::npos)fail("Invalid native mission map name");
            auto split=mission.name.rfind("::");
            if(split==std::string::npos)fail("Unscoped native mission record");
            if(!key(map_name).ends_with(".DTA")&&!key(map_name).ends_with(".MAP"))map_name+=".DTA";
            map_record=&provider.scoped_resource(mission.name.substr(0,split),map_name);
        }
        const auto& map_resource=*map_record;
        const auto m=load_map(provider,map_resource.id);
        x_size=static_cast<int>(m.width);y_size=static_cast<int>(m.height);
        std::memset(terrain_name,0,sizeof(terrain_name));
        std::memcpy(terrain_name,m.terrain.data(),m.terrain.size());
        terrain=game->GetTerrain(terrain_name);
        if(!terrain)fail("Native map references missing terrain: "+m.terrain);
        spelldata=game;
        // Logical identifiers for diagnostics and retail navigation rules;
        // these paths are not written to disk by the native loader.
        map_path=std::filesystem::path(leaf(map_resource.name)).wstring();
        def_path=def?std::filesystem::path(leaf(mission.name)).wstring():std::wstring{};
        m_retail_nav_padding=spellcross_tactical::IsOriginalMissionMapStem(
            std::filesystem::path(map_path).stem().string());
        auto sprite_list=[&](const std::vector<std::string>& names){
            std::vector<Sprite*> result;result.reserve(names.size());
            for(const auto& name:names){
                auto* sprite=terrain->GetSprite(name.c_str());
                if(!sprite)fail("Native map references missing sprite: "+name);
                result.push_back(sprite);
            }
            return result;
        };
        auto ground=sprite_list(m.ground_sprites),objects=sprite_list(m.object_sprites);
        tiles.resize(m.cells.size());L1_flags.resize(m.cells.size());
        for(std::size_t i=0;i<m.cells.size();++i){
            const auto& c=m.cells[i];
            // Match the existing signed 16-bit DTA elevation shift.
            const int elevation=c.elevation<8?int(c.elevation):int(c.elevation)-16;
            tiles[i].SetL1(ground.at(c.ground),elevation);
            tiles[i].SetL2(c.object?objects.at(c.object-1):nullptr,c.flags);
        }
        SyncL1flags();
        std::vector<AnimL1*> anms;
        for(const auto& name:m.anm.resources){
            auto* animation=terrain->GetANM(name.c_str());
            if(!animation)fail("Native map references missing ANM: "+name);
            anms.push_back(animation);
        }
        for(const auto& a:m.anm.placements)
            L3.emplace_back(anms.at(a.resource),a.x,a.y,a.frame_offset,a.frame_limit);
        std::vector<AnimPNM*> pnms;
        for(const auto& name:m.pnm.resources){
            auto* animation=terrain->GetPNM(name.c_str());
            if(!animation)fail("Native map references missing PNM: "+name);
            pnms.push_back(animation);
        }
        for(const auto& a:m.pnm.placements)
            L4.emplace_back(pnms.at(a.resource),a.x,a.y,a.x_offset,a.y_offset,a.frame_offset,a.frame_limit);
        counter_attack_post_enemy.clear();counter_attack_post_player.clear();
        for(auto tile:m.enemy_posts)counter_attack_post_enemy.emplace_back(tile%m.width,tile/m.width);
        for(auto tile:m.player_posts)counter_attack_post_player.emplace_back(tile%m.width,tile/m.width);
        sounds=new MapSounds(game,x_size,y_size);
        auto add_sounds=[&](const SoundLayer& layer,MapSound::SoundType type){
            std::vector<SpellSample*> samples;
            for(const auto& name:layer.resources){
                auto* sample=game->sounds->GetSample(name.c_str());
                if(!sample&&game->sounds->GetSamplesCount()>0)fail("Native map references missing sample: "+name);
                samples.push_back(sample);
            }
            for(const auto& s:layer.placements)
                sounds->sounds.emplace_back(MapXY(s.tile%m.width,s.tile/m.width),samples.at(s.resource),type);
        };
        add_sounds(m.loop_sounds,MapSound::SoundType::LOOP);
        sounds->InitSounds();sounds->UpdateMaps();
        add_sounds(m.random_sounds,MapSound::SoundType::RANDOM);
        return FinishMapLoad(def.release(),game);
    }catch(const std::exception& e){
        last_error=std::string("Native tactical map: ")+e.what();
        Close();return 1;
    }
}

int SpellMap::FinishMapLoad(SpellDEF* def,SpellData* spelldata)
{
    std::unique_ptr<SpellDEF> owned_definition(def);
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
	/* definition owned by FinishMapLoad */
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
						/* definition owned by FinishMapLoad */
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
						/* definition owned by FinishMapLoad */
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
						/* definition owned by FinishMapLoad */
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
					/* definition owned by FinishMapLoad */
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
					/* definition owned by FinishMapLoad */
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
					/* definition owned by FinishMapLoad */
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
					/* definition owned by FinishMapLoad */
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
					/* definition owned by FinishMapLoad */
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
					/* definition owned by FinishMapLoad */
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
				/* definition owned by FinishMapLoad */
				Close();
				return(1);
			}
		}
		// parse mission parameters
		SpellDefSection* mission_params = def->GetSection("MissionParameters");
		if (!mission_params)
		{
			last_error = string_format("MissionParameters section not found in map DEF file!");
			/* definition owned by FinishMapLoad */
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
						/* definition owned by FinishMapLoad */
						Close();
						return(1);
					}
					*cmd_dest[k] = cmd->parameters->at(0);
					if (!spelldata->texts->GetText(*cmd_dest[k]))
					{
						// resource not found - ignore because first mission has invalid record...
						// Intentionally tolerate missing retail mission outcome text.
					}
				}
			}
		}
		delete mission_params;

		/* definition owned by FinishMapLoad */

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

void SpellMap::RelinkUnit(MapUnit* u, MapXY oldPos, MapXY newPos)
{
	if (!u || !oldPos.IsSelected() || !newPos.IsSelected())
		return;

	int oldIdx = ConvXY(oldPos);
	int newIdx = ConvXY(newPos);

	if (oldIdx == newIdx)
		return;

	// --- remove from old tile list ---
	MapUnit** pp = &Lunit[oldIdx];
	while (*pp)
	{
		if (*pp == u)
		{
			*pp = u->next;
			break;
		}
		pp = &((*pp)->next);
	}

	// --- insert to new tile list (front) ---
	u->next = Lunit[newIdx];
	Lunit[newIdx] = u;

	// update logical coord too
	u->coor = newPos;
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


// convert x,y to combined tile position
int SpellMap::ConvXY(int x, int y)
{
	if (x >= 0 && y >= 0 && x < x_size && y < y_size)
		return(x + y * x_size);
	return(-1);
}
int SpellMap::ConvXY(MapXY* mxy)
{
	return(ConvXY(mxy->x, mxy->y));
}
int SpellMap::ConvXY(MapXY& mxy)
{
	return(ConvXY(&mxy));
}



// check any unit was moved and eventually clear moved flags
int SpellMap::UnitsMoved(int clear)
{
	// scan units for placement changes and clear the move flags
	LockMap();
	int moved = false;
	for (auto& unit : units)
	{
		if (unit->was_moved)
			moved = true;
		if (clear)
			unit->was_moved = false;
	}
	if (!isGameMode())
	{
		for (auto& evt : events->GetEvents())
		{
			for (auto& unit : evt->units)
			{
				if (unit.unit->was_moved)
					moved = true;
				if (clear)
					unit.unit->was_moved = false;
			}
		}
	}
	ReleaseMap();
	return(moved);
}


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


// invalidate current units view map to force recalculation (actual calculation is done while rendering for now)
void SpellMap::InvalidateUnitsView()
{
	LockMap();
	for (auto& unit : units)
		unit->was_moved = true;
	if (!isGameMode())
	{
		for (auto& evt : events->GetEvents())
			for (auto& unit : evt->units)
				unit.unit->was_moved = true;
	}
	ReleaseMap();
}

// this sorts units list for proper render order, call after load or units changes
void SpellMap::SortUnits()
{
	HaltUnitRanging();

	// clear units layer array
	Lunit.assign(x_size * y_size, NULL);

	// make full list of visible units
	auto units_list = units;
	units_list.reserve(100);
	if (!isGameMode())
	{
		// in editor mode show event units too!
		for (auto& evt : events->GetEvents())
			for (auto& unit : evt->units)
				units_list.push_back(unit.unit);
	}

	// clear render chain pointers
	for (auto& unit : units_list)
	{
		unit->next = NULL;
		unit->assigned = 0;
	}

	// --- sort render order, ie. first unit pointer to layer array, next unit pointer to unit record themselves	
	for (int ut = 0; ut < 2; ut++)
	{
		for (auto& new_unit : units_list)
		{
			// int first pass go for air units only because they have to go first
			int allowed = 1;
			if (ut == 0)
				allowed = new_unit->unit->isAir();

			// just in case of unit placement outside
			if (new_unit->coor.x < 0 || new_unit->coor.y < 0 || new_unit->coor.x >= x_size || new_unit->coor.y >= y_size)
				continue;

			if (allowed && !new_unit->assigned)
			{
				// not assigned air unit:
				MapUnit** lay = &Lunit[ConvXY(new_unit->coor)];
				if (!*lay)
				{
					// first unit at this position, so place it to layer array
					*lay = new_unit;
				}
				else
				{
					// not first unit at position, so search last unit at this position and append it
					MapUnit* next_unit = *lay;
					while (next_unit->next)
					{
						// used, go to next
						next_unit = next_unit->next;
					}
					// got first free unit it, append new one
					next_unit->next = new_unit;
				}
				new_unit->assigned = 1;
			}
		}
	}

	//unit_selection = NULL;

	ResumeUnitRanging(false);
}





// get total size (in pixels) of map
tuple<int, int> SpellMap::GetMapSurfaceSize()
{
	return tuple(pic_x_size, pic_y_size);
}

// call whenever scroll or screen changes
// it allocates render buffer and fixes scroller limits
int SpellMap::RenderPrepare(TScroll* scroll)
{
	if (!IsLoaded())
		return(1);
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// get surface size
	tie(surf_x, surf_y) = scroll->GetSurface();
	/*surf_x = bmp.GetWidth();
	surf_y = bmp.GetHeight();*/

	// reinit of surface changed (this is only needed when map is smaller than screen)
	if (pic && (surf_x != last_surf_x || surf_y != last_surf_y))
	{
		delete[] pic;
		pic = NULL;
		pic_y_buffer.clear();
	}

	// remember last surface size
	last_surf_x = surf_x;
	last_surf_y = surf_y;

	// allocate maximum indexed image memory for entire map	
	if (!pic)
	{
		// new render buffer size
		pic_x_size = (std::max)((x_size) * 80 + 40, surf_x);
		pic_y_size = (std::max)(MSYOFS + 60 + 47 + (y_size) * 24 + MSYOFS, surf_y);
		// allocate it
		pic = new uint8_t[pic_x_size * pic_y_size];
		// buffer end for range checking
		pic_end = &pic[pic_x_size * pic_y_size];
		// surface modified flag (used mainly for rearranging HUD buttons)
		surf_modified = true;
		// make y buffer
		pic_y_buffer.assign(pic_x_size, -1);
	}
	if (!pic)
		return(1);

	// limit scroller to valid range
	// Both the player group mover and enemy pathfinder may legally use the
	// entire DTA tile grid. In tactical mode the old hard-coded camera inset
	// (left 120, top 250, right 240, bottom 400 pixels) made edge tiles
	// unreachable by scrolling, leaving live units able to walk and fight
	// beyond the visible viewport. Keep the normal viewport-to-map limits for
	// every mode instead of imposing a separate invisible battlefield border.
	const int scroll_x_max = (std::max)(0, pic_x_size - surf_x);
	const int scroll_y_max = (std::max)(0, pic_y_size - surf_y);
	scroll->CheckScroll(0, 0, scroll_x_max, scroll_y_max);

	// top-left visible portion of buffer (surface origin)	
	auto [x_pos, y_pos] = scroll->GetScroll();
	surf_x_origin = (x_pos >= 80 ? (80) : (0)) + (x_pos % 80);
	surf_y_origin = (y_pos / 48 <= MSYOFST ? (y_pos / 48) * 48 : MSYOFST * 48) + (y_pos % 48);

	// tiles to draw
	xs_size = surf_x / 80 + 3;
	ys_size = surf_y / 24 + 12;
	// scroll offset in tiles
	auto [dx, dy] = scroll->GetScroll();
	xs_ofs = dx / 80 - 1;
	ys_ofs = dy / 48 - MSYOFST;
	if (xs_ofs < 0)
		xs_ofs = 0;
	if (ys_ofs < 0)
		ys_ofs = 0;
	if (xs_ofs + xs_size > x_size)
		xs_size = x_size - xs_ofs;
	if (ys_ofs + ys_size > y_size)
		ys_size = y_size - ys_ofs;

	return(0);
}
// return true if surface was modified in last RenderPrepare()
int SpellMap::isRenderSurfModified()
{
	return(surf_modified);
}
// call to commit surface modified flag
int SpellMap::CommitRenderSurfModified()
{
	int temp = surf_modified;
	surf_modified = false;
	return(temp);
}

// returns currently visible tiles positions
vector<MapXY> SpellMap::GetVisibleTiles()
{
	vector<MapXY> list;
	list.reserve(x_size * y_size);
	for (int y = ys_ofs; y < ys_ofs + ys_size; y++)
		for (int x = xs_ofs; x < xs_ofs + xs_size; x++)
			list.emplace_back(x, y);
	list.shrink_to_fit();
	return(list);
}


// get random sound of visible map portion, return left-right volume
MapSound* SpellMap::GetRandomSound(double* left, double* right)
{
	if (!sounds)
		return(NULL);
	// make list of candidates
	vector<MapSound*> list;
	list.reserve(sounds->sounds.size());
	for (auto& sound : sounds->sounds)
	{
		if (sound.GetType() != MapSound::SoundType::RANDOM)
			continue;
		auto pos = sound.GetPosition();
		if (pos.x >= xs_ofs && pos.x < xs_ofs + xs_size && pos.y >= ys_ofs && pos.y < ys_ofs + ys_size)
			list.push_back(&sound);
	}
	if (list.empty())
		return(NULL);

	// get random sound
	auto sound = list[rand() % list.size()];
	auto pos = sound->GetPosition();

	// relative sound position normalized to +-1.0
	double pos_x = (double)(pos.x - (xs_ofs + xs_size / 2)) / (double)xs_size * 2.0;
	double pos_y = (double)(pos.y - (ys_ofs + ys_size / 2)) / (double)ys_size * 2.0;
	double dist = sqrt(pos_x * pos_x + pos_y * pos_y);

	// calc panning
	double volume = (std::max)((std::min)(2.0 - 2.0 * dist * 0.7071, 1.0), 0.0);
	volume = volume * volume;
	double l_vol = (pos_x < 0.0) ? (1.0) : (1.0 - pos_x);
	double r_vol = (pos_x > 0.0) ? (1.0) : (1.0 + pos_x);
	l_vol = (std::min)((std::max)(l_vol * l_vol * volume, 0.0), 1.0);
	r_vol = (std::min)((std::max)(r_vol * r_vol * volume, 0.0), 1.0);

	if (left)
		*left = l_vol;
	if (right)
		*right = r_vol;

	return(sound);
}

// make sound loops
MapSounds::MapSounds(SpellData* spell_data, int x_size, int y_size)
{
	m_spell_data = spell_data;
	this->x_size = x_size;
	this->y_size = y_size;
}
MapSounds::~MapSounds()
{
	ClearSounds();
}
// clear looping sounds (call whenever modifying lists)
void MapSounds::ClearSounds()
{
	for (auto& snd : list)
		if (snd)
			snd->Stop();

	// Audio callbacks normally acknowledge CTRL_STOP immediately.  Do not let
	// a wedged audio backend turn map/application shutdown into an infinite
	// wait with every window already gone.  Use one bounded grace period for
	// all loops, then deliberately keep any still-running SpellSound allocated
	// so its callback cannot dereference freed memory.  The OS will reclaim it
	// at process exit; during runtime this path is only reached if audio is
	// already non-responsive.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	for (auto& snd : list)
	{
		if (!snd)
			continue;

		while (!snd->isDone() && std::chrono::steady_clock::now() < deadline)
			this_thread::sleep_for(std::chrono::milliseconds(1));

		if (snd->isDone())
			delete snd;
		// else: intentionally leak the still-running callback owner; see above.
		snd = nullptr;
	}
	list.clear();
}
// Silence the tactical battlefield while its window is hidden (main menu,
// strategic map, or pause). Keep the original L7 loop definitions and volume
// maps intact; UpdateVolumes() will restart audible loops when play resumes.
void MapSounds::StopLoops()
{
	for (auto* snd : list)
		if (snd && !snd->isDone())
			snd->Stop();
}

// initialize looping sounds (call after modifying lists)
//  make one SpellSound per unique looping sample
int MapSounds::InitSounds()
{
	ClearSounds();
	for (auto& snd : sounds)
	{
		// loop sounds only
		if (!snd.isLoop())
			continue;
		// skip if already in the list
		bool found = false;
		for (auto& item : list)
			if (item->GetSample() == snd.GetSample())
			{
				found = true;
				break;
			}
		if (found)
			continue;
		// make new sound; null samples are expected when optional SAMPLES.FS is disabled
		if (!snd.GetSample())
			continue;
		auto sound = new SpellSound(m_spell_data->sounds->channels, snd.GetSample());
		list.push_back(sound);
	}
	return(0);
}

// makes map of volumes per sound for ech tile of map, call whenever sounds are repositioned
int MapSounds::UpdateMaps()
{
	// loose old maps
	for (auto& snd : maps)
		snd.clear();
	maps.clear();

	// make new maps
	for (auto& snd : list)
		maps.emplace_back(x_size * y_size, 0);

	// build volume maps for each sound
	for (int sid = 0; sid < list.size(); sid++)
	{
		auto& map = maps[sid];
		auto name = list[sid]->GetSample()->name;
		for (auto& snd : sounds)
		{
			if (strcmp(snd.GetName(), name) != 0)
				continue;
			auto snd_pos = snd.GetPosition();
			for (int y = 0; y < y_size; y++)
			{
				for (int x = 0; x < x_size; x++)
				{
					double dist = MapXY(x, y).Distance(snd_pos);
					double w = (dist < 7.0) ? (1.0) : (std::max)(1.0 - 0.1 * (dist - 7.0), 0.0);
					int16_t w_int = (int16_t)(100.0 * w * w);
					map[x + y * x_size] = (std::max)((int16_t)map[x + y * x_size], w_int);
				}
			}
		}
	}

	return(0);
}

// calculate volume <left,right> of given loop sound for given position in map
tuple<double, double> MapSounds::GetViewVolume(int index, int xs_ofs, int ys_ofs, int xs_size, int ys_size)
{
	if (index >= maps.size())
		return tuple(0.0, 0.0);
	auto map = maps[index];

	// get mean sound position (w. average by volume)
	MapXY pos(0, 0);
	int count = 0;
	for (int y = ys_ofs; y < ys_ofs + ys_size; y++)
		for (int x = xs_ofs; x < xs_ofs + xs_size; x++)
		{
			int w = (int)map[x + y * x_size];
			pos.x += w * x;
			pos.y += w * y;
			count += w;
		}
	if (!count)
		return tuple(0.0, 0.0);
	pos.x /= count;
	pos.y /= count;

	// relative sound position normalized to +-1.0
	double pos_x = (double)(pos.x - (xs_ofs + xs_size / 2)) / (double)xs_size * 2.0;
	double pos_y = (double)(pos.y - (ys_ofs + ys_size / 2)) / (double)ys_size * 2.0;
	double dist = sqrt(pos_x * pos_x + pos_y * pos_y);

	// calc panning
	double volume = (std::max)((std::min)(2.0 - 2.0 * dist * 0.7071, 1.0), 0.0);
	volume = volume * volume;
	double l_vol = (pos_x < 0.0) ? (1.0) : (1.0 - pos_x);
	double r_vol = (pos_x > 0.0) ? (1.0) : (1.0 + pos_x);
	l_vol = (std::min)((std::max)(l_vol * l_vol * volume, 0.0), 1.0);
	r_vol = (std::min)((std::max)(r_vol * r_vol * volume, 0.0), 1.0);

	// cutoff limit
	if (l_vol < 0.001 && r_vol < 0.001)
		return tuple(0.0, 0.0);

	return tuple(l_vol, r_vol);
}

// start/stop/update volumes of loop ambient sounds
int MapSounds::UpdateVolumes(int xs_ofs, int ys_ofs, int xs_size, int ys_size)
{
	for (int k = 0; k < list.size(); k++)
	{
		auto snd = list[k];

		auto [left_vol, right_vol] = GetViewVolume(k, xs_ofs, ys_ofs, xs_size, ys_size);
		snd->SetPanning(left_vol, right_vol);

		if (left_vol > 0.0 && right_vol > 0.0)
		{
			if (snd->isDone())
				snd->Play(false, true);
		}
		else
		{
			if (!snd->isDone())
				snd->Stop();
		}
	}
	return(0);
}



//-------------------------------------------------------------------------------------------------
// Copy buffer stuff
//-------------------------------------------------------------------------------------------------

// set buffer content to object
int SpellMap::SetBuffer(SpellObject* obj)
{
	if (!obj)
		return(1);

	// try obtain data of object
	ClearBuffer();
	LockMap();
	int res = obj->GetObjectData(&copy_buf.pos, &copy_buf.tiles, &copy_buf.pnms);
	ReleaseMap();
	return(res);
}

// set buffer content to sprite
int SpellMap::SetBuffer(Sprite* spr)
{
	if (!spr)
		return(1);

	ClearBuffer();
	LockMap();
	copy_buf.pos.push_back(MapXY(0, 0));
	MapSprite tile;
	if (spr->land_type)
	{
		// is L1 sprite
		tile.L1 = spr;
	}
	else
	{
		// is L2 sprite
		tile.L2 = spr;
	}
	tile.elev = 0;
	tile.flags = spr->GetMapFlags();
	copy_buf.tiles.push_back(tile);
	ReleaseMap();

	return(0);
}

// set buffer content to ANM
int SpellMap::SetBuffer(AnimL1* anm)
{
	if (!anm)
		return(1);

	ClearBuffer();
	LockMap();

	copy_buf.pos.push_back(MapXY(0, 0));
	MapSprite tile;
	copy_buf.tiles.push_back(tile);
	MapLayer3 new_anm;
	new_anm.anim = anm;
	new_anm.frame_limit = anm->frames.size();
	new_anm.frame_ofs = rand() % new_anm.frame_limit;
	copy_buf.anms.push_back(new_anm);
	ReleaseMap();
	return(0);
}

// set buffer content to PNM
int SpellMap::SetBuffer(AnimPNM* pnm, int x_ofs, int y_ofs)
{
	if (!pnm || pnm->frames.empty())
		return(1);

	ClearBuffer();
	LockMap();
	copy_buf.pos.push_back(MapXY(0, 0));
	MapSprite tile;
	copy_buf.tiles.push_back(tile);
	MapLayer4 new_pnm;
	new_pnm.anim = pnm;
	new_pnm.x_ofs = x_ofs;
	new_pnm.y_ofs = y_ofs;
	new_pnm.frame_limit = pnm->frames.size();
	new_pnm.frame_ofs = rand() % new_pnm.frame_limit;
	copy_buf.pnms.push_back(new_pnm);
	ReleaseMap();

	return(0);
}

// set buffer with tool, eventually cycle objects of the tool (or randomize for multi-tile selection)
int SpellMap::SetBuffer(SpellTool& tool, int cycle)
{
	ClearBuffer();

	if (!tool.isActive())
		return(1);
	if (!tool.isTool())
		return(1);

	// get selection tiles
	auto rsel = GetRelSelection();
	if (rsel.size() > 1)
		cycle = 0;

	// select sprites (priority) or objects
	auto tool_sprites = terrain->GetToolSprites(tool);
	auto tool_objects = terrain->GetToolObjects(tool);
	int tool_items_count = tool_sprites.size();
	if (!tool_items_count)
		tool_items_count = tool_objects.size();
	if (!tool_items_count)
		return(1);

	// cycle tool items
	static int tool_item_id = 0;
	tool_item_id += cycle;
	if (cycle > 0 && tool_item_id >= tool_items_count)
		tool_item_id = 0;
	if (cycle < 0 && tool_item_id < 0)
		tool_item_id = tool_items_count - 1;
	if (cycle == 0)
		tool_item_id = rand() % tool_items_count;

	// no sprites, use objects?
	if (tool_sprites.empty())
		return(SetBuffer(tool_objects[tool_item_id]));

	// sprites mode
	LockMap();
	for (auto& pos : rsel)
	{
		if (rsel.size() > 1)
			tool_item_id = rand() % tool_items_count;
		auto tool_sprite = tool_sprites[tool_item_id];

		copy_buf.pos.push_back(pos);
		MapSprite tile;
		if (tool_sprite->land_type == 0)
			tile.L2 = tool_sprite;
		else
			tile.L1 = tool_sprite;
		tile.flags = tool_sprite->GetMapFlags();
		tile.elev = 0;
		copy_buf.tiles.push_back(tile);
	}
	ReleaseMap();

	return(0);
}

// copy map data for copy&paste actions
void SpellMap::CopyBuffer(std::vector<MapXY>& posxy, SpellMap::Layers layers)
{
	ClearBuffer();

	if (posxy.empty())
		return;

	LockMap();

	// find base elevation
	int elev = 1 << 30;
	MapXY ref(1 << 30, 1 << 30);
	for (int k = 0; k < posxy.size(); k++)
	{
		ref.x = (std::min)(posxy[k].x, ref.x);
		ref.y = (std::min)(posxy[k].y, ref.y);
		int xy = ConvXY(posxy[k]);
		MapSprite sprite = tiles[xy];
		elev = (std::min)(sprite.elev, elev);
	}
	// reference position is cursor
	ref = posxy[0];
	// ref tile is on even tile
	bool y_is_even = !(ref.y & 1);


	// store tile list	
	MapXY ref2(1 << 30, 1 << 30);
	for (int k = 0; k < posxy.size(); k++)
	{
		// relative tile positions
		MapXY pos;
		pos.x = posxy[k].x - ref.x;
		pos.y = posxy[k].y - ref.y;
		if (!y_is_even && (posxy[k].y & 1))
			pos.x--; // aligning zig-zag tile x-offsets
		copy_buf.pos.push_back(pos);
		ref2.x = (std::min)(pos.x, ref2.x);
		ref2.y = (std::min)(pos.y, ref2.y);

		int xy = ConvXY(posxy[k]);
		MapSprite sprite = tiles[xy];
		sprite.elev -= elev;
		if (!layers.lay1)
		{
			// no terrain layer
			sprite.L1 = NULL;
		}
		if (!layers.lay2)
		{
			// no objects layer
			sprite.L2 = NULL;
		}
		if (!sprite.L1 && !sprite.L2)
			sprite.flags = 0x00;
		copy_buf.tiles.push_back(sprite);

		MapLayer3 tile_anm = MapLayer3(NULL, pos.x, pos.y);
		if (layers.anm)
		{
			for (auto& anm : L3)
			{
				if (anm.x_pos == posxy[k].x && anm.y_pos == posxy[k].y)
				{
					// some ANM found at target pos
					tile_anm = anm;
					break;
				}
			}
		}
		copy_buf.anms.push_back(tile_anm);

		MapLayer4 tile_pnm = MapLayer4(NULL, pos.x, pos.y);
		if (layers.pnm)
		{
			for (auto& pnm : L4)
			{
				if (pnm.x_pos == posxy[k].x && pnm.y_pos == posxy[k].y)
				{
					// some ANM found at target pos
					tile_pnm = pnm;
					break;
				}
			}
		}
		copy_buf.pnms.push_back(tile_pnm);


	}
	// align from 0,0 (lazy solution)
	for (int k = 0; k < copy_buf.pos.size(); k++)
	{
		copy_buf.pos[k].x -= ref2.x;
		copy_buf.anms[k].x_pos -= ref2.x;
		copy_buf.pnms[k].x_pos -= ref2.x;
	}

	ReleaseMap();
}

// cut map objects layer map data for copy&paste actions
void SpellMap::CutBuffer(std::vector<MapXY>& posxy, SpellMap::Layers layers)
{
	layers.anm = false;
	layers.pnm = false;
	layers.lay1 = false;
	CopyBuffer(posxy, layers);
	if (layers.lay2)
		DeleteSelObjects(posxy, layers);
}

// clear copy buffer
void SpellMap::ClearBuffer()
{
	LockMap();
	copy_buf.pos.clear();
	copy_buf.tiles.clear();
	copy_buf.anms.clear();
	copy_buf.pnms.clear();
	ReleaseMap();
}

// paste from copy buffer
void SpellMap::PasteBuffer(std::vector<MapSprite>& tiles, std::vector<MapLayer3>& anms, std::vector<MapLayer4>& pnms, std::vector<MapXY>& start, std::vector<MapXY>& escape, std::vector<MapXY>& target, MapXY& posxy)
{
	if (copy_buf.pos.empty() || !posxy.IsSelected())
		return;

	LockMap();
	HaltUnitRanging(true);

	MapXY sel = posxy;
	// center of object
	int ref_x = 0;
	int ref_y = 0;
	for (const auto& pos : copy_buf.pos)
	{
		ref_x += pos.x;
		ref_y += pos.y;
	}
	ref_x /= copy_buf.pos.size();
	ref_y /= copy_buf.pos.size();
	//ref_y = (ref_y/2)*2;
	ref_x += ((ref_y & 1) && (sel.y & 1)) ? 1 : 0;

	sel = sel - MapXY(ref_x, ref_y);

	for (int k = 0; k < copy_buf.pos.size(); k++)
	{
		MapXY pos = copy_buf.pos[k];
		int x = sel.x + pos.x + (((sel.y & 1) && (pos.y & 1)) ? -1 : 0);
		int y = sel.y + pos.y;
		int mxy = ConvXY(x, y);
		if (x >= 0 && y >= 0 && x < x_size && y < y_size)
		{
			auto& tile = copy_buf.tiles[k];
			if (tile.L2 == start_sprite)
			{
				std::vector<MapXY> sspos = { MapXY(x,y) };
				PlaceStartEscape(sspos, start, escape, target, SpellMap::SPEC_TILE_START);
			}
			else if (tile.L2 == escape_sprite)
			{
				std::vector<MapXY> sspos = { MapXY(x,y) };
				PlaceStartEscape(sspos, start, escape, target, SpellMap::SPEC_TILE_ESCAPE);
			}
			else if (tile.L2 == target_sprite)
			{
				std::vector<MapXY> sspos = { MapXY(x,y) };
				PlaceStartEscape(sspos, start, escape, target, SpellMap::SPEC_TILE_TARGET);
			}
			else
			{
				// terrain and objects layers
				if (tile.L1 && !tile.L2 && !tiles[mxy].L2)
					tiles[mxy].flags = tile.flags;
				if (tile.L1)
				{
					tiles[mxy].L1 = tile.L1;
					tiles[mxy].elev += tile.elev;
				}
				if (tile.L2)
				{
					tiles[mxy].L2 = tile.L2;
					tiles[mxy].flags = tile.flags;
				}
			}
			if (k < copy_buf.anms.size())
			{
				// ANM layer
				auto new_anm = copy_buf.anms[k];
				if (new_anm.frame_limit)
					new_anm.frame_ofs = std::rand() % new_anm.frame_limit;
				new_anm.x_pos = x;
				new_anm.y_pos = y;
				// remove existing tile
				for (int m = 0; m < anms.size(); m++)
					if (anms[m].x_pos == x && anms[m].y_pos == y)
					{
						anms.erase(anms.begin() + m);
						break;
					}
				// place new one
				if (new_anm.anim)
					anms.push_back(new_anm);
			}
			if (k < copy_buf.pnms.size())
			{
				// PNM layer
				auto new_pnm = copy_buf.pnms[k];
				if (new_pnm.frame_limit)
					new_pnm.frame_ofs = std::rand() % new_pnm.frame_limit;
				new_pnm.x_pos = x;
				new_pnm.y_pos = y;
				// remove existing tile
				for (int m = 0; m < pnms.size(); m++)
					if (pnms[m].x_pos == x && pnms[m].y_pos == y)
					{
						pnms.erase(pnms.begin() + m);
						break;
					}
				// place new one
				if (new_pnm.anim)
					pnms.push_back(new_pnm);
			}
		}
	}


	ResumeUnitRanging(false);
	ReleaseMap();
}

// has copy buffer something in it?
bool SpellMap::isCopyBufferFull()
{
	return(copy_buf.pos.size() && copy_buf.tiles.size());
}


// delete selected objects from map
int SpellMap::DeleteSelObjects(std::vector<MapXY>& posxy, SpellMap::Layers layers)
{
	LockMap();
	HaltUnitRanging(true);
	int removed = 0;
	for (auto& pos : posxy)
	{
		if (!pos.IsSelected())
			continue;
		auto& tile = tiles[ConvXY(pos)];
		if (tile.L2 && layers.lay2)
		{
			tile.L2 = 0;
			tile.flags = 0x00;
			removed++;
		}
		if (layers.anm)
			removed += ~RemoveANM(&pos);
		if (layers.pnm)
			removed += ~RemovePNM(&pos);
	}
	ResumeUnitRanging(false);
	ReleaseMap();
	return(removed);
}

// paste random sprites from a list
int SpellMap::PasteRandSprites(std::vector<MapSprite>& tiles, std::vector<MapXY>& posxy, std::vector<Sprite*>& sprites, bool force_rand = false)
{
	if (sprites.empty())
		return(1);

	LockMap();
	HaltUnitRanging(true);

	// regenerate random sprite ids?
	static std::vector<int> rand_list = {};
	auto max_rnd = std::max_element(rand_list.begin(), rand_list.end());
	if (rand_list.size() != posxy.size() || rand_list.empty() || *max_rnd >= sprites.size() || force_rand)
	{
		rand_list.assign(posxy.size(), 0);
		std::generate(rand_list.begin(), rand_list.end(), [sprites]() {return rand() % sprites.size(); });
	}

	// for each selection:
	for (int k = 0; k < posxy.size(); k++)
	{
		MapXY pos = msel[k];
		if (pos.x < 0 || pos.y < 0 || pos.x >= x_size || pos.y >= y_size)
			continue;

		auto mpos = ConvXY(pos);
		auto sid = rand_list[k];
		auto sprite = sprites[sid];
		if (!sprite->land_type)
			tiles[mpos].L2 = sprite;
		else
			tiles[mpos].L1 = sprite;
	}

	ResumeUnitRanging(false);
	ReleaseMap();
	return(0);
}


// update map persistent selection by list of selected tiles
void SpellMap::SelectTiles(vector<MapXY> tiles, int mode)
{
	// modify selection array
	for (int k = 0; k < tiles.size(); k++)
	{
		if (mode == SELECT_ADD)
			select[ConvXY(tiles[k])] = 1;
		else if (mode == SELECT_CLEAR)
			select[ConvXY(tiles[k])] = 0;
		else if (mode == SELECT_XOR)
			select[ConvXY(tiles[k])] ^= 1;
	}
}
// (de)select all tiles in visible map range (ignores borders where are mostly some texture mismatches)
void SpellMap::SelectTiles(int mode)
{
	for (int y = 0; y < y_size; y++)
		for (int x = 0; x < x_size; x++)
			if (mode == SELECT_ADD && TileIsVisible(x, y))
				select[ConvXY(x, y)] = 1;
			else if (mode == SELECT_CLEAR)
				select[ConvXY(x, y)] = 0;
}
// return list of persistent selections
vector<MapXY> SpellMap::GetPersistSelections()
{
	vector<MapXY> list;
	for (int y = 0; y < y_size; y++)
		for (int x = 0; x < x_size; x++)
		{
			if (select[ConvXY(x, y)])
			{
				MapXY pxy(x, y);
				list.push_back(pxy);
			}
		}
	return(list);
}




// analyze map selection
vector<MapXY>& SpellMap::GetSelections(TScroll* scroll)
{
	int m, n, i, j;

	// default scroller
	if (!scroll)
		scroll = &scroller;

	// check & fix surface and scroll ranges
	if (!RenderPrepare(scroll))
	{
		// default no selection
		MapXY selxy = sel;

		if (scroll->Commit())
		{
			// no select found yet
			selxy.x = -1;
			selxy.y = -1;

			// get scroll position
			auto [dx, dy] = scroll->GetScroll();
			// get cursor position relative to scroll
			auto [xref, yref] = scroll->GetCursor();

			const int smooth = 1;

			// ###todo: this whole thing is just awful and should be reworked! Here should not be direct access to sprite data - move to Sprite class.
			//          also it is ineffective. Should be more analytical to reduce search range.
			// find selection tiles
			for (m = 0; m < ys_size; m++)
			{
				if (m + ys_ofs * 2 >= y_size)
					break;
				for (n = 0; n < xs_size; n++)
				{
					if (n + xs_ofs >= x_size)
						break;
					// --- for every valid tile ---

					// get map tile
					auto* tile = &tiles[(m + ys_ofs * 2) * x_size + n + xs_ofs];
					Sprite* sid = tile->L1;
					int sof = tile->elev;

					// get dimensions for current tile slope
					char sn = sid->name[2]; /* tile slope */
					int so = sid->y_ofs; /* vertical offset */
					int sx = spelldata->special.solid[sn - 'A'].x_size;
					int sy = spelldata->special.solid[sn - 'A'].y_size;


					// pixel coordinates of search rect
					int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
					int ymn = -((dy / 48 <= MSYOFST ? (dy / 48) * 48 : MSYOFST * 48) + (dy % 48) * smooth);
					int xmn = mxx - ((dx >= 80 ? (80) : (0)) + (dx % 80) * smooth);
					if (sn == 'C' || sn == 'D' || sn == 'M' || sn == 'B')
						ymn += (m * 24 - sy + 47 - sof * 18 + MSYOFS + 50);
					else if (sn == 'L' || sn == 'F')
						ymn += (m * 24 - sy + 29 - sof * 18 + MSYOFS + 50);
					else
						ymn += (m * 24 - sof * 18 + MSYOFS + 50);

					// now decide which tile is selected in search rect
					if (yref != -1 && yref > ymn && yref < ymn + sy &&
						xref != -1 && xref > xmn && xref < xmn + sx)
					{
						// we are somewhere in the expected tile area - check if we are in tile polygons
						// tile data
						unsigned char* seld = spelldata->special.solid[sn - 'A'].data.data();
						int sla = 0;
						for (i = 0; i < sy; i++)
						{
							unsigned char oo = *((unsigned int*)seld); seld += 4;
							unsigned char nn = *((unsigned int*)seld); seld += 4;
							if (nn == 0)
								continue;
							if ((yref - ymn) == i && (xref - xmn) >= oo && (xref - xmn) < (oo + nn) &&
								seld[xref - xmn - oo] != 0)
							{
								sla = 1;
								break;
							}
							seld += nn;
						}

						// some valid?
						if (sla)
						{
							// yaha, remember which one and leave
							selxy.x = n + xs_ofs;
							selxy.y = m + ys_ofs * 2;
							goto seldone;
						}
					}
				}
			}
		seldone:

			// store selection
			sel = selxy;

			// first multiselect item is always central
			msel.clear();
			msel.push_back(selxy);

			// find multiselect tiles:
			if (selxy.IsSelected())
			{
				// selection size
				int size = scroll->GetSize();
				int minref = -(size - 1) / 2;

				for (j = 0; j < size; j++)
				{
					for (i = 0; i < size; i++)
					{
						// this point
						MapXY pxy;
						pxy.x = (selxy.x * 2 + ((selxy.y % 2) ? 0 : 1) + minref + i + minref + j) >> 1;
						pxy.y = selxy.y + minref + j - (minref + i);

						// skip point if center point
						if (pxy.x == selxy.x && pxy.y == selxy.y)
							continue;

						// put new point to list
						if (pxy.x < x_size && pxy.x >= 0 && pxy.y < y_size && pxy.y >= 0)
							msel.push_back(pxy);
					}
				}
			}

		}
	}

	return(msel);
}
// get selector tiles relative to center
std::vector<MapXY> SpellMap::GetRelSelection(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// first multiselect item is always central
	std::vector<MapXY> list;
	MapXY selxy = { 100,100 };
	list.push_back(selxy - selxy);

	// selection size
	int size = scroll->GetSize();
	int minref = -(size - 1) / 2;
	for (int j = 0; j < size; j++)
	{
		for (int i = 0; i < size; i++)
		{
			// this point
			MapXY pxy;
			pxy.x = (selxy.x * 2 + ((selxy.y % 2) ? 0 : 1) + minref + i + minref + j) >> 1;
			pxy.y = selxy.y + minref + j - (minref + i);

			// skip point if center point
			if (pxy.x == selxy.x && pxy.y == selxy.y)
				continue;

			// put new point to list
			list.push_back(pxy - selxy);
		}
	}
	return(list);
}

// clear last selection (when leaving valid map area)
void SpellMap::ClearSelections()
{
	msel.clear();
}
// get center selection
MapXY SpellMap::GetSelection(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	vector<MapXY>& sel = GetSelections(scroll);
	if (sel.size())
		return(sel[0]);
	else
		return(MapXY());
}


// get selection elevation
int SpellMap::GetElevation(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);
	if (sel.IsSelected())
	{
		return((tiles[ConvXY(sel)].elev));
	}
	else
		return(0);
}
// get L1 terrain tile name
const char* SpellMap::GetL1tileName(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);

	if (sel.IsSelected())
	{
		// return tile name
		return(tiles[ConvXY(sel)].L1->name.c_str());
	}
	else
		return(NULL);
}

// get L2 object tile name
const char* SpellMap::GetL2tileName(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);

	if (sel.IsSelected() && tiles[ConvXY(sel)].L2)
	{
		// return tile name
		return(tiles[ConvXY(sel)].L2->name.c_str());
	}
	else
		return(NULL);
}

// get map flag array's object height
int SpellMap::GetFlagHeight(MapXY* sel)
{
	return((tiles[ConvXY(sel)].flags >> 4) & 0x0F);
}
// get map flag array's flag part
int SpellMap::GetFlagFlag(MapXY* sel)
{
	return((tiles[ConvXY(sel)].flags) & 0x0F);
}
// get flags for given tile (###todo: decode what those flags actually means?)
tuple<int, int, int> SpellMap::GetTileFlags(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);

	if (sel.IsSelected())
	{
		// return tile name
		return { GetFlagFlag(&sel), GetFlagHeight(&sel), tiles[ConvXY(sel)].flags };
	}
	else
		return { 0,0,0 };
}
// return vector of sprites matching the given selection
vector<Sprite*> SpellMap::GetL1sprites(vector<MapXY>& selection)
{
	vector<Sprite*> list;
	for (int k = 0; k < selection.size(); k++)
	{
		Sprite* spr = NULL;
		if (selection[k].IsSelected())
			spr = tiles[ConvXY(selection[k])].L1;
		list.push_back(spr);
	}
	return(list);
}
// return vector of sprites matching the given selection
vector<Sprite*> SpellMap::GetL2sprites(vector<MapXY>& selection)
{
	vector<Sprite*> list;
	for (int k = 0; k < selection.size(); k++)
	{
		Sprite* spr = NULL;
		if (selection[k].IsSelected())
			spr = tiles[ConvXY(selection[k])].L2;
		list.push_back(spr);
	}
	return(list);
}
// return vector of PNM matching the given selection
vector<MapLayer4> SpellMap::GetPNMs(vector<MapXY>& selection)
{
	vector<MapLayer4> list;
	for (auto& pos : selection)
	{
		for (auto& pnm : L4)
			if (pnm.x_pos == pos.x && pnm.y_pos == pos.y)
			{
				list.push_back(pnm);
				break;
			}
	}
	return(list);
}
// return vector of L1/2 flags matching the given selection
vector<uint8_t> SpellMap::GetFlags(vector<MapXY>& selection)
{
	vector<uint8_t> list;
	for (int k = 0; k < selection.size(); k++)
	{
		uint8_t spr = 0x00;
		if (selection[k].IsSelected())
			spr = tiles[ConvXY(selection[k])].flags;
		list.push_back(spr);
	}
	return(list);
}
// return tile flags of the given selection
int SpellMap::GetFlags(MapXY selection)
{
	if (!selection.IsSelected() || selection.x >= x_size || selection.y >= y_size)
		return(0x00);
	return(tiles[ConvXY(selection)].flags);
}
// set tile flags
void SpellMap::SetFlags(MapXY selection, int flags)
{
	if (!selection.IsSelected() || selection.x >= x_size || selection.y >= y_size)
		return;
	tiles[ConvXY(selection)].flags = flags;
}
// set tile flags to multiple tiles
void SpellMap::SetFlags(std::vector<MapXY> selections, int flags)
{
	for (auto& pos : selections)
		SetFlags(pos, flags);
}


// edit map tile sprite (either terrain layer or objects layer) and try update tile flags
int SpellMap::EditTileSprite(Sprite* spr, MapXY* pos)
{
	if (!spr)
		return(1);

	// default position?
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (!posxy.IsSelected())
		return(1);

	LockMap();
	auto& tile = tiles[mxy];
	if (spr->land_type)
	{
		// terrain layer
		tile.L1 = spr;
		if (!tile.L2)
			tile.flags = spr->GetMapFlags();
	}
	else
	{
		// objects layer
		tile.L2 = spr;
		tile.flags = spr->GetMapFlags();
	}
	ReleaseMap();

	return(0);
}

// get map tile at position or current cursor if no explicit position given
MapSprite* SpellMap::GetTile(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (mxy < 0)
		return(NULL);
	return(&tiles[mxy]);
}
// check presence of object at position or current cursor if no explicit position given
MapSprite* SpellMap::CheckObj(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (mxy < 0)
		return(NULL);
	if (tiles[mxy].L2)
		return(&tiles[mxy]);
	return(NULL);
}
// remove object sprite at position or current cursor if no explicit position given
int SpellMap::RemoveObj(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (mxy < 0)
		return(1);
	LockMap();
	if (tiles[mxy].L2)
		tiles[mxy].flags = 0x00;
	tiles[mxy].L2 = NULL;
	ReleaseMap();
	return(0);
}

// get pointer to ANM sprite at position or current cursor if no explicit position given
MapLayer3* SpellMap::CheckANM(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (auto& anm : L3)
		if (anm.x_pos == posxy.x && anm.y_pos == posxy.y)
			return(&anm);
	return(NULL);
}
// remove ANM sprite at position or current cursor if no explicit position given
int SpellMap::RemoveANM(MapXY* pos)
{
	LockMap();
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (int k = 0; k < L3.size(); k++)
		if (L3[k].x_pos == posxy.x && L3[k].y_pos == posxy.y)
		{
			L3.erase(L3.begin() + k);
			ReleaseMap();
			return(0);
		}
	ReleaseMap();
	return(1);
}
// place or replace ANM at pos or current cursor if no explicit position given
int SpellMap::PlaceANM(MapXY* pos, AnimL1* anm)
{
	if (!anm)
		return(1);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	if (!pos->IsSelected())
		return(1);

	// remove eventual old anm
	RemoveANM(pos);

	// add new ANM
	LockMap();
	L3.emplace_back(anm, posxy.x, posxy.y, rand() % anm->frames.size(), anm->frames.size());
	ReleaseMap();

	return(0);
}
// try select ANM
void SpellMap::SelectANM(MapLayer3* anm)
{
	LockMap();
	if (!anm && anm_selection)
		anm_selection->in_placement = false;
	anm_selection = NULL;
	for (auto& item : L3)
		if (&item == anm)
			anm_selection = anm;
	ReleaseMap();
}
// get selected ANM
MapLayer3* SpellMap::SelectedANM()
{
	LockMap();
	for (auto& anm : L3)
		if (&anm == anm_selection)
		{
			ReleaseMap();
			return(anm_selection);
		}
	anm_selection = NULL;
	ReleaseMap();
	return(anm_selection);
}
// move ANM to new position
int SpellMap::MoveANM(MapLayer3* anm, MapXY pos)
{
	if (!anm)
		return(1);
	if (!pos.IsSelected())
		return(1);

	// do not allow overlap with other PNM
	for (auto& item : L3)
		if (item.x_pos == pos.x && item.y_pos == pos.y)
			return(1);

	LockMap();
	anm->x_pos = pos.x;
	anm->y_pos = pos.y;
	ReleaseMap();
	return(0);
}


// get pointer to PNM animation at position or current cursor if no explicit position given
MapLayer4* SpellMap::CheckPNM(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (auto& pnm : L4)
		if (pnm.x_pos == posxy.x && pnm.y_pos == posxy.y)
			return(&pnm);
	return(NULL);
}
// remove PNM animation at position or current cursor if no explicit position given
int SpellMap::RemovePNM(MapXY* pos)
{
	LockMap();
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (int k = 0; k < L4.size(); k++)
		if (L4[k].x_pos == posxy.x && L4[k].y_pos == posxy.y)
		{
			pnm_selection = NULL;
			L4.erase(L4.begin() + k);
			ReleaseMap();
			return(0);
		}
	ReleaseMap();
	return(1);
}
// place or replace PNM at pos or current cursor if no explicit position given
int SpellMap::PlacePNM(MapXY* pos, AnimPNM* pnm, int x_ofs, int y_ofs)
{
	if (!pnm)
		return(1);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	if (!pos->IsSelected())
		return(1);

	// remove eventual old PNM
	RemovePNM(pos);

	// add new PNM
	LockMap();
	L4.emplace_back(pnm, posxy.x, posxy.y, x_ofs, y_ofs, rand() % pnm->frames.size(), pnm->frames.size());
	ReleaseMap();

	return(0);
}
// try select PNM
void SpellMap::SelectPNM(MapLayer4* pnm)
{
	LockMap();
	if (!pnm && pnm_selection)
		pnm_selection->in_placement = false;
	pnm_selection = NULL;
	for (auto& item : L4)
		if (&item == pnm)
			pnm_selection = pnm;
	ReleaseMap();
}
// get selected PNM
MapLayer4* SpellMap::SelectedPNM()
{
	LockMap();
	for (auto& pnm : L4)
		if (&pnm == pnm_selection)
		{
			ReleaseMap();
			return(pnm_selection);
		}
	pnm_selection = NULL;
	ReleaseMap();
	return(pnm_selection);
}
// move PNM to new position
int SpellMap::MovePNM(MapLayer4* pnm, MapXY pos)
{
	if (!pnm)
		return(1);
	if (!pos.IsSelected())
		return(1);

	// do not allow overlap with other PNM
	for (auto& item : L4)
		if (item.x_pos == pos.x && item.y_pos == pos.y)
			return(1);

	LockMap();
	pnm->x_pos = pos.x;
	pnm->y_pos = pos.y;
	ReleaseMap();
	return(0);
}


// check presence of sound at pos or current cursor if no explicit position given
MapSound* SpellMap::CheckSound(MapXY* pos, MapSound::SoundType type)
{
	if (!sounds)
		return(NULL);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (auto& snd : sounds->sounds)
		if (snd.GetPosition() == posxy && (snd.GetType() == type || type == MapSound::SoundType::BOTH))
			return(&snd);
	return(NULL);
}
// try select sound
void SpellMap::SoundSelect(MapSound* sound)
{
	if (!sounds)
		return;
	LockMap();
	if (!sound && sound_selection)
		sound_selection->in_placement = false;
	sound_selection = NULL;
	for (auto& snd : sounds->sounds)
		if (&snd == sound)
			sound_selection = sound;
	ReleaseMap();
}
// get selected sound
MapSound* SpellMap::SoundSelected()
{
	if (!sounds)
		return(NULL);
	LockMap();
	for (auto& snd : sounds->sounds)
		if (&snd == sound_selection)
		{
			ReleaseMap();
			return(sound_selection);
		}
	sound_selection = NULL;
	ReleaseMap();
	return(sound_selection);
}
// move sound to new position
int SpellMap::SoundMove(MapSound* sound, MapXY pos, bool remap)
{
	if (!sounds)
		return(1);
	if (!sound)
		return(1);

	// do not allow overlap with other sound
	for (auto& snd : sounds->sounds)
		if (snd.GetPosition() == pos)
			return(1);

	LockMap();
	if (remap)
	{
		//###todo: add sounds lock?
		sounds->ClearSounds();
	}
	sound->SetPosition(pos);
	if (remap)
	{
		sounds->InitSounds();
		sounds->UpdateMaps();
	}
	ReleaseMap();
	return(0);
}
// remove map sound
int SpellMap::SoundRemove(MapXY* pos)
{
	if (!sounds)
		return(1);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;

	LockMap();
	//###todo: add sounds lock?
	sounds->ClearSounds();
	for (int k = 0; k < sounds->sounds.size(); k++)
		if (sounds->sounds[k].GetPosition() == posxy)
		{
			if (&sounds->sounds[k] == sound_selection)
				sound_selection = NULL;
			sounds->sounds.erase(sounds->sounds.begin() + k);
			break;
		}
	sounds->InitSounds();
	sounds->UpdateMaps();
	ReleaseMap();
	return(0);
}
// edit sound at position
int SpellMap::SoundEdit(SpellSample* new_sound, MapSound::SoundType type, MapXY* pos)
{
	if (!sounds)
		return(1);
	LockMap();
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto snd = CheckSound(&posxy);
	if (snd)
	{
		//###todo: add sounds lock?
		sounds->ClearSounds();
		if (new_sound)
			snd->SetSample(new_sound);
		if (type != MapSound::SoundType::BOTH)
			snd->SetType(type);
		sounds->InitSounds();
		sounds->UpdateMaps();
	}
	ReleaseMap();
	return(0);
}
// add new sound at position
MapSound* SpellMap::SoundAdd(SpellSample* new_sound, MapSound::SoundType type, MapXY* pos)
{
	if (!sounds)
		return(NULL);
	if (!new_sound)
		return(NULL);

	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	LockMap();
	//###todo: add sounds lock?
	sounds->ClearSounds();
	auto snd = CheckSound(&posxy);
	if (snd)
		SoundRemove(&posxy);
	sounds->sounds.emplace_back(posxy, new_sound, type);
	sounds->InitSounds();
	sounds->UpdateMaps();
	ReleaseMap();
	return(&sounds->sounds.back());
}



// get rect portion of last rendered buffer (indexed map color)
int SpellMap::GetRender(uint8_t* buf, int x_size, int y_size, int x_pos, int y_pos)
{
	if (!buf || x_size <= 0 || y_size <= 0)
		return 1;
	std::memset(buf, 0, static_cast<size_t>(x_size) * y_size);
	if (screen_pixels.empty() || screen_surface_width <= 0)
		return 1;

	const int first_x = (std::max)(0, x_pos);
	const int last_x = (std::min)(screen_surface_width, x_pos + x_size);
	if (first_x >= last_x)
		return 0;
	for (int y = 0; y < y_size; ++y)
	{
		const int source_y = y + y_pos;
		if (source_y < 0 || source_y >= hud_surface_height)
			continue;
		std::memcpy(&buf[static_cast<size_t>(y) * x_size + first_x - x_pos],
			&screen_pixels[static_cast<size_t>(source_y) * screen_surface_width + first_x],
			last_x - first_x);
	}
	return 0;
}

// configure map elements visibility
void SpellMap::SetRender(bool wL1, bool wL2, bool wL3, bool wL4, bool wSTCI, bool wUnits, bool wSound, bool wSoundLoop, bool wEvents, bool highlight_obj)
{
	this->wL1 = wL1;
	this->wL2 = wL2;
	this->wL3 = wL3;
	this->wL4 = wL4;
	this->wSTCI = wSTCI;
	this->wUnits = wUnits;
	this->wSound = wSound;
	this->wSoundLoop = wSoundLoop;
	this->wEvents = wEvents;
	this->wHighlight_obj = highlight_obj;
}

// set gamma correction for rendering
void SpellMap::SetGamma(double value)
{
    gamma = std::clamp(value, 0.5, 2.0);
    spellcross_display::SetGamma(gamma);
    // Other in-game gamma controls share the same persisted display settings.
    last_gamma = 0.0;
}
double SpellMap::GetGamma()
{
    return spellcross_display::Current().gamma;
}

// render frame
int SpellMap::Render(wxBitmap& bmp, TScroll* scroll, SpellTool* tool, std::function<void(void)> hud_buttons_cb, int zoom_percent, int display_scale_percent)
{
    auto& perf=spellcross_perf::Current();
    const bool profiling=perf.enabled && !scroll;
    const auto perfStart=profiling?spellcross_perf::Clock::now():spellcross_perf::Stamp{};
	if (!bmp.IsOk() || bmp.GetWidth() <= 0 || bmp.GetHeight() <= 0)
		return 1;
	int i;
	int m, n;

	// default scroller
	if (!scroll)
		scroll = &scroller;

	// rescale scroller surface if needed
	zoom_percent = std::clamp(zoom_percent, 50, 300);
    // Render terrain + HUD to a logical (unscaled) indexed surface. Expand
    // final RGB pixels by nearest-neighbour when writing the physical bitmap:
    // no bilinear filtering and no change in authored tile/HUD coordinates.
    display_scale_percent = display_scale_percent == 125 ? 125 : 100;
    const int physical_width = bmp.GetWidth();
    const int physical_height = bmp.GetHeight();
    const int screen_width = (physical_width * 100 + display_scale_percent - 1) / display_scale_percent;
    const int screen_height = (physical_height * 100 + display_scale_percent - 1) / display_scale_percent;
	scroll->SetSurface(spellcross_tactical::MapExtent(screen_width, zoom_percent),
		spellcross_tactical::MapExtent(screen_height, zoom_percent));

	// skip if invalid pointer
	if (!IsLoaded())
		return(1);

	// prepare scroll & buffer
	if (RenderPrepare(scroll))
		return(1);

	// Tactical MOVE overlays share one async cache with enemy/panic/reaction
	// movement. A background task can evict the selected unit's range without
	// changing the selection or firing another mouse event. Heal that stale
	// preview when it is actually visible, BEFORE LockMap()/ResultLock() below:
	// FindRange() can wait for the worker and must never run under those locks.
	if (viewingUnitMoveRange() && unit_selection && !unit_selection->isMoving() &&
		!enemy_turn_running && !panic_turn_running &&
		!reaction_fire_active && reaction_fire_queue.empty())
		RefreshSelectedMovePreview();

	// find selection tiles
	auto msel = GetSelections(scroll);
	MapXY cursor;
	if (msel.size() && msel[0].IsSelected())
		cursor = msel[0];

	// clear used surface range
	for (int y = 0; y < (std::min)(surf_y, pic_y_size - surf_y_origin); y++)
	{
		uint8_t* src = &pic[surf_x_origin + (surf_y_origin + y) * pic_x_size];
		std::memset((void*)src, MAP_BACK_COLOR, (std::min)(surf_x, pic_x_size - surf_x_origin));
	}


	// check unit on cursor
	MapUnit* cursor_unit = GetCursorUnit(scroll);

	// lock stuff while rendering	
	LockMap();
	unit_range->ResultLock(true);
	unit_view->ResultLock(true);
	// The shared worker can last have published an AI or reaction unit. Only
	// colour MOVE tiles when the completed range still matches this unit's AP
	// and position. Both results are protected by the range result lock here.
	m_render_move_range_current = unit_range->HasCachedMoveRangeLocked(unit_selection);

    // Tactical rendering does not edit the map. Avoid copying entire terrain,
    // object and marker layers on every camera frame. Only the map editor
    // needs copies for its mutable clipboard preview, under the same lock.
    const bool editorPreview = !isGameMode();
    std::vector<MapSprite> previewTiles;
    std::vector<MapLayer3> previewL3;
    std::vector<MapLayer4> previewL4;
    std::vector<MapXY> previewStart;
    std::vector<MapXY> previewEscape;
    std::vector<MapXY> previewTargets;
    if (editorPreview)
    {
        previewTiles = this->tiles;
        previewL3 = this->L3;
        previewL4 = this->L4;
        previewStart = this->start;
        previewEscape = this->escape;
        previewTargets = this->target;
    }
    auto& tiles = editorPreview ? previewTiles : this->tiles;
    auto& L3 = editorPreview ? previewL3 : this->L3;
    auto& L4 = editorPreview ? previewL4 : this->L4;
    auto& start = editorPreview ? previewStart : this->start;
    auto& escape = editorPreview ? previewEscape : this->escape;
    auto& targets = editorPreview ? previewTargets : this->target;

	// edit tool pre-processing:	// edit tool pre-processing:
	/*if(msel.size() && tool && tool->isObject())
	{
		// object tool selected (house, etc.)
		auto obj = tool->GetObject();
		// place object's tiles to L1
		obj->PlaceMapTiles(tiles,x_size,y_size,msel[0]);
	}*/
	/*if(msel.size() && tool && tool->isTool())
	{
		// tool selected (trees, etc.)
		auto tool_sprites = terrain->GetToolSprites(*tool);
		PasteRandSprites(tiles, msel, tool_sprites);
	}*/

	// clipboard layers override:
	if (editorPreview && msel.size())
	{
		// Apply paste previews only to editor-owned copies, never live game data.
		PasteBuffer(tiles, L3, L4, start, escape, targets, msel[0]);
	}

	// Before battle reveal ONLY the valid START tiles where a company can
	// actually be placed. All other terrain, objects, effects and units stay
	// black. Do not mutate the real fog-of-war view: the battle will calculate
	// it normally once the player finishes deploying.
	std::vector<uint8_t> deployment_allowed;
	if (deployment_mode)
	{
		deployment_allowed.assign(static_cast<size_t>(x_size) * y_size, 0);
		for (const MapXY& pos : start)
			if (pos.x >= 0 && pos.x < x_size && pos.y >= 0 && pos.y < y_size)
				deployment_allowed[static_cast<size_t>(ConvXY(pos.x, pos.y))] = 1;
	}
	const auto deployment_tile_hidden = [&](int index) -> bool {
		return deployment_mode &&
			(index < 0 || static_cast<size_t>(index) >= deployment_allowed.size() ||
			 !deployment_allowed[static_cast<size_t>(index)]);
	};

	int use_view_mask = !deployment_mode && !show_map_cheat && (game_mode || units_view_debug_mode);

	// FIX: v game mode se renderuje jen to, co je ve view masce.
	// U nkterch map je view mask po startu przdn (vude 0) => ern obrazovka + HUD.
	// Pokud je maska przdn, doasn vypneme maskovn a mapu normln vykreslme.
	if (use_view_mask && unit_view)
	{
		bool any_visible = false;
		for (size_t k = 0; k < unit_view->view.size(); k++)
		{
			if (unit_view->view[k] != 0)
			{
				any_visible = true;
				break;
			}
		}
		if (!any_visible)
			use_view_mask = 0;
	}

	MapUnit* unit = GetSelectedUnit();

    // Experimental lighting is strictly presentation-only. Never inspect a
    // hidden neighbour or company for visual lighting. Deployment, editor,
    // range filters and dialog dimming keep the original rendering.
    const auto& renderSettings = spellcross_display::Current();
    const bool normalTactical = !editorPreview && wL1 && !render_filter && !default_filter &&
        !viewingUnitMoveRange() && !viewingUnitAttackRange() &&
        (use_view_mask || show_map_cheat || deployment_mode);
    const bool baseLighting = normalTactical && renderSettings.advanced_rendering && renderSettings.lighting_intensity>0;
    const bool directionalShadows = normalTactical && !params.is_night &&
        renderSettings.directional_shadows && renderSettings.shadow_strength>0;
    const int lightingGrade=baseLighting?renderSettings.lighting_intensity:0;
    const int ambientStrength=normalTactical&&renderSettings.ambient_occlusion?renderSettings.ambient_intensity:0;
    const bool rgbLighting = baseLighting || directionalShadows || ambientStrength;
    const int materialStrength=spellcross_enhanced::TextureStrength(zoom_percent,display_scale_percent)*
        renderSettings.material_intensity/100;
    const bool materialDetail = normalTactical && renderSettings.procedural_materials && materialStrength>0;
    const bool animatedWater=normalTactical&&renderSettings.animated_water&&renderSettings.water_intensity>0;
    const int waterStrength=animatedWater?renderSettings.water_intensity:0;
    const bool stockWaterPalette=spellcross_enhanced::StockWaterPalette(terrain->pal);
    const int waterPhase=animatedWater?static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            spellcross_perf::Clock::now().time_since_epoch()).count()/35%128):0;
    const int atmosphere=normalTactical&&renderSettings.atmosphere_intensity>0?renderSettings.atmosphere:0;
    const int atmosphereIntensity=atmosphere?renderSettings.atmosphere_intensity:0;
    const bool weatherV2=atmosphere&&renderSettings.atmosphere_v2;
    const bool postprocess=normalTactical&&(renderSettings.post_bloom||renderSettings.post_contrast||renderSettings.post_vignette||renderSettings.post_grain);
    const bool foregroundMask=weatherV2||postprocess;
    const bool visibleCasters=directionalShadows||ambientStrength||foregroundMask;
    const int atmospherePhase=atmosphere?static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            spellcross_perf::Clock::now().time_since_epoch()).count()/35%65536):0;
    const bool enhancedGround = rgbLighting || materialDetail || animatedWater || atmosphere || postprocess;
    const bool explicitFilter = normalTactical && renderSettings.tactical_filter!=spellcross_filters::Legacy;
    const bool newFilters = normalTactical && (explicitFilter ||
        renderSettings.tactical_dedither || renderSettings.tactical_sharpen>0);
    // The selected scaling kernel replaces (rather than stacks with) the
    // old procedural edge reconstruction. Legacy mode keeps that option.
    const bool spriteUpscale = normalTactical && !explicitFilter &&
        renderSettings.procedural_upscaling && zoom_percent * display_scale_percent > 10000;
    bool gpuCandidate=false;
#ifdef _WIN32
    gpuCandidate=renderSettings.gpu_acceleration && normalTactical &&
        (enhancedGround||spriteUpscale||newFilters) && spellcross_gpu::Supports(renderSettings.tactical_filter);
#endif
    if(profiling)
    {
        perf.pendingProfile={physical_width,physical_height,zoom_percent,display_scale_percent,
            int(renderSettings.smooth_scaling),renderSettings.tactical_filter,
            int(renderSettings.tactical_dedither),renderSettings.tactical_sharpen,
            int(renderSettings.advanced_rendering),int(renderSettings.procedural_materials),
            int(renderSettings.procedural_upscaling),int(rgbLighting),int(materialDetail),
            int(spriteUpscale),int(newFilters),int(normalTactical),int(params.is_night),
            int(renderSettings.gpu_acceleration),0,renderSettings.lighting_intensity,
            int(renderSettings.directional_shadows),renderSettings.shadow_strength,int(directionalShadows),
            int(renderSettings.original_shadows),int(renderSettings.material_v2),renderSettings.material_intensity,
            int(renderSettings.animated_water),renderSettings.water_intensity,
            renderSettings.shadow_direction,renderSettings.shadow_length,renderSettings.shadow_softness,
            int(renderSettings.contact_shadows),renderSettings.atmosphere,renderSettings.atmosphere_intensity,
            int(renderSettings.ambient_occlusion),renderSettings.ambient_intensity,renderSettings.ambient_radius,
            int(renderSettings.atmosphere_v2),renderSettings.post_bloom,renderSettings.post_contrast,
            renderSettings.post_vignette,renderSettings.post_grain};
        perf.pendingReadback=0;
    }
    static thread_local spellcross_enhanced::GroundSurface groundLight;
    static thread_local spellcross_enhanced::SurfaceCache surfaceCache;
    // The projected world origin, not the scratch-buffer origin, anchors HD detail.
    const auto [textureWorldX, textureWorldY] = scroll->GetScroll();
    if (enhancedGround)
        groundLight.Reset(surf_x, surf_y, surf_x_origin, surf_y_origin,foregroundMask);
    const auto litTile = [&](int index) {
        if (deployment_mode) return !deployment_tile_hidden(index);
        return !use_view_mask || unit_view->view[index] >= 2;
    };
    const auto visibleElevation = [&](int x, int y, int fallback) {
        if (x < 0 || x >= x_size || y < 0 || y >= y_size) return fallback;
        const int index = ConvXY(x, y);
        return litTile(index) ? static_cast<int>(tiles[index].elev) : fallback;
    };

	// --- Render Layer 1 - ground sprites ---
	for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			int mxy = ConvXY(n + xs_ofs, m + ys_ofs * 2);

			// select view area
			uint8_t* fil = GetUnitRangeFilter(n + xs_ofs, m + ys_ofs * 2);

			// game mode view range
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;

			// apply optional filter mask
			if (filter[mxy])
				fil = filter[mxy];

			// get sprite parameters			
			Sprite* sid = tiles[mxy].L1;
			char sn = sid->name[2];
			int sof = tiles[mxy].elev;

			// override sprite by plain one?
			if (!wL1)
			{
				// try get class glyph
				sid = terrain->GetTileGlyph(sid);
				// use blank one of not found
				if (!sid)
					sid = &spelldata->special.grid[sn - 'A'];
			}

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;
            // Always retain the exact original indexed ground for compositing.
            sid->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
            if (enhancedGround && !fil && litTile(mxy))
            {
                const int tx = n + xs_ofs, ty = m + ys_ofs * 2;
                spellcross_enhanced::GroundLight light;
                if(baseLighting)
                {
                light.relief = spellcross_enhanced::Relief(
                    visibleElevation(tx - 1, ty, sof), visibleElevation(tx + 1, ty, sof),
                    visibleElevation(tx, ty - 2, sof), visibleElevation(tx, ty + 2, sof), sof);
                light.worldX = tx * 80 + ((ty & 1) ? 0 : 40);
                light.worldY = ty * 24 - sof * 18;
                light.object = renderSettings.contact_shadows && wL2 && tiles[mxy].L2 != nullptr;
                if (renderSettings.contact_shadows && wUnits)
                    for (MapUnit* visible = Lunit[mxy]; visible; visible = visible->next)
                    {
                        if ((deployment_mode && visible->is_enemy) ||
                            (use_view_mask && visible->is_visible < 2) ||
                            visible->hide || visible->isMoving() || !visible->unit)
                            continue;
                        if (visible->unit->isAir()) light.air = true;
                        else light.company = true;
                    }
                }
                const auto flags = sid->GetFlags();
                const bool flaggedWater=(flags&(Sprite::IS_WATER|Sprite::IS_FORD))!=0;
                // Retail game assets do not necessarily include editor context
                // flags. Actual T11/DEVAST water art is in MT/RK families;
                // require cycling pixels to distinguish dry variants.
                const bool stockWater=(animatedWater||foregroundMask)&&stockWaterPalette&&sid->land_type==1&&
                    spellcross_enhanced::StockWaterFamily(sid->name)&&
                    spellcross_enhanced::ContainsWaterCycle(sid->data,sid->y_size);
                const bool waterTile=flaggedWater||stockWater;
                using Material = spellcross_enhanced::Material;
                Material material = Material::Earth;
                if (flags & Sprite::IS_WOOD_BRIDGE) material = Material::Wood;
                else if (flags & (Sprite::IS_ROAD | Sprite::IS_BRIDGE)) material = Material::Road;
                else if (flags & (Sprite::IS_WATER | Sprite::IS_FORD | Sprite::IS_SWAPM | Sprite::IS_MUD))
                    material = Material::Wet;
                else if (flags & (Sprite::IS_CLIFF | Sprite::IS_RIDGE | Sprite::IS_HIGHLAND | Sprite::IS_BROKEN))
                    material = Material::Stone;
                else if (flags & Sprite::IS_SAND) material = Material::Sand;
                else if (flags & (Sprite::IS_GRASS | Sprite::IS_DGRASS)) material = Material::Grass;
                // Retain V2's original lighting even when the new materials
                // are switched off (or on): separate options are independent.
                const bool smoothMaterial = (flags &
                    (Sprite::IS_WATER | Sprite::IS_ROAD | Sprite::IS_BRIDGE |
                     Sprite::IS_WOOD_BRIDGE | Sprite::IS_FORD)) != 0;
                groundLight.Mark(sid->data, sid->y_size, sid->y_ofs,
                    mxx, myy, &light, smoothMaterial, material,baseLighting,&surfaceCache,lightingGrade,
                    (animatedWater||foregroundMask) && waterTile,
                    animatedWater&&renderSettings.water_v2&&stockWater);
            }
            else if (enhancedGround)
                groundLight.Mark(sid->data, sid->y_size, sid->y_ofs,
                    mxx, myy, nullptr, false);
		}
	}

	// render 3D terrain mesh overlay (for debug only)
	/*for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			// get sprite parameters
			Sprite* sid = L1[(m + ys_ofs * 2) * x_size + n + xs_ofs];
			int sof = elev[(m + ys_ofs * 2) * x_size + n + xs_ofs];

			// render sprite
			int mxx = n * 80 + ((m & 1 != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;

			sid->RenderTileWires(pic, pic_end, mxx, myy, pic_x_size, 252);
		}
	}*/


    // All subsequent opaque indexed writes remove ground ownership at the
    // original rasterizer, even for an identical palette index. Keep the
    // existing depth order, fog checks and original bitmap unchanged.
    // Collect projected silhouettes during the same visible foreground draws.
    const spellcross_enhanced::GroundOcclusionScope groundCoverage(
        enhancedGround ? &groundLight : nullptr, pic, pic_x_size,
        editorPreview || renderSettings.original_shadows,
        directionalShadows?renderSettings.shadow_strength:0,
        renderSettings.shadow_direction,renderSettings.shadow_length,renderSettings.shadow_softness,
        ambientStrength,renderSettings.ambient_radius,foregroundMask);

	// --- Render Layer 3 - ANM animations ---
	if (wL3)
	{
		for (i = 0; i < L3.size(); i++)
		{
			MapLayer3* anm = &L3[i];

			// skip if not in visible area
			if (anm->x_pos < xs_ofs || anm->x_pos >= (xs_ofs + xs_size) || anm->y_pos < ys_ofs * 2 || anm->y_pos >= (ys_ofs * 2 + ys_size))
				continue;
			MapXY pos = MapXY(anm->x_pos, anm->y_pos);
			int mxy = ConvXY(pos);

			// game mode view range
			uint8_t* fil = GetUnitRangeFilter(anm->x_pos, anm->y_pos);
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;
			else if (!use_view_mask && !anm->Compare(anm_selection) && cursor == pos && wHighlight_obj)
				fil = terrain->filter.goldpal; // highlight animation
			else if (!use_view_mask && anm->Compare(anm_selection) && sel_blink_state)
				fil = terrain->filter.goldpal; // highlight animation

			// L1 elevation
			int sof = tiles[mxy].elev;

			// get sprite
			Sprite* frame = anm->anim->frames[anm->frame_ofs];

			// render sprite
			int mxx = (anm->x_pos - xs_ofs) * 80 + ((((anm->y_pos - ys_ofs * 2) & 1) != 0) ? 0 : 40);
			int myy = (anm->y_pos - ys_ofs * 2) * 24 - sof * 18 + MSYOFS + 50;
			frame->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}

	// --- Render special tiles - START/ESCAPE/TARGET---
	if (wSTCI)
	{
		// for each special sprite type
		vector<MapXY>* spec[] = { &start, &escape, &targets };
		Sprite* spec_sprite[] = { start_sprite, escape_sprite, target_sprite };
		// During placement only the START crosses are meaningful;
		// ESCAPE/TARGET markers belong to the battle that starts afterwards.
		for (int sid = 0; sid < (deployment_mode ? 1 : 3); sid++)
		{
			if (!spec_sprite[sid])
				continue;

			for (i = 0; i < spec[sid]->size(); i++)
			{
				MapXY* pos = &(*spec[sid])[i];

				// skip if not in visible area
				if (pos->x < xs_ofs || pos->x >= (xs_ofs + xs_size) || pos->y < ys_ofs * 2 || pos->y >= (ys_ofs * 2 + ys_size))
					continue;
				int mxy = ConvXY(pos->x, pos->y);

                // Retail goal squares are objectives, NOT fog-of-war
                // discoveries: display the red cross even before terrain is
                // explored. This also feeds the full-map minimap renderer.
                // START markers and all terrain/unit fog rules stay intact.
                uint8_t* fil = GetUnitRangeFilter(pos->x, pos->y);
                if (deployment_tile_hidden(mxy))
                    continue;
                if (use_view_mask && sid == 0 && unit_view->view[mxy] == 0)
                    continue;
                if (use_view_mask && sid != 0)
                    fil = default_filter;
                else if (use_view_mask && unit_view->view[mxy] == 1)
                    fil = terrain->filter.darkpal;

				// L1 elevation
				int y_elev = tiles[mxy].elev;

				// render sprite
				int mxx = (pos->x - xs_ofs) * 80 + ((((pos->y - ys_ofs * 2) & 1) != 0) ? 0 : 40);
				int myy = (pos->y - ys_ofs * 2) * 24 - y_elev * 18 + MSYOFS + 50;
				const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
			spec_sprite[sid]->Render(pic, pic_end, mxx, myy, pic_x_size, fil);

			}
		}
	}


	// --- Render selection tiles (persistent ones) ---
	for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			int x_pos = n + xs_ofs;
			int y_pos = m + ys_ofs * 2;
			int mxy = ConvXY(x_pos, y_pos);

			// Suppress selection overlays on non-deployment terrain too.
			if (deployment_tile_hidden(mxy))
				continue;
			// skip if not selected
			if (!select[mxy])
				continue;

			// remap tile colors
			uint8_t fil[256];
			fil[193] = 230;

			// get tile
			Sprite* spr = tiles[mxy].L1;
			int sof = tiles[mxy].elev;
			// override by selector
			spr = &spelldata->special.select[spr->GetSlope() - 'A'];

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;
			const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
			spr->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}

	// --- Render cursor selection tiles ---
	if (msel.size() && msel[0].IsSelected())
	{
		for (i = 0; i < msel.size(); i++)
		{
			n = msel[i].x - xs_ofs;
			m = msel[i].y - ys_ofs * 2;

			if (n < 0 || m < 0 || (m + ys_ofs * 2) >= y_size || (n + xs_ofs) >= x_size)
				continue;
			int mxy = ConvXY(n + xs_ofs, m + ys_ofs * 2);

			// game mode view range
			uint8_t* fil = GetUnitRangeFilter(n + xs_ofs, m + ys_ofs * 2);
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;

			// get map tile
			Sprite* sid = tiles[mxy].L1;
			int sof = tiles[mxy].elev;

			// get sprite
			char sn = sid->name[2];

			// override sprite by selector
			sid = &spelldata->special.select[sn - 'A'];

			// draw selection sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;
			const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
			sid->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}



	// --- Render Layer 4 - PNM animations ---
	if (wL4)
	{
		for (i = 0; i < L4.size(); i++)
		{
			MapLayer4* pnm = &L4[i];

			// skip if not in visible area
			if (pnm->x_pos < xs_ofs || pnm->x_pos >= (xs_ofs + xs_size) || pnm->y_pos < ys_ofs * 2 || pnm->y_pos >= (ys_ofs * 2 + ys_size))
				continue;
			MapXY pos = MapXY(pnm->x_pos, pnm->y_pos);
			int mxy = ConvXY(pos);

			// game mode view range
			uint8_t* fil = GetUnitRangeFilter(pnm->x_pos, pnm->y_pos);
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;
			else if (!use_view_mask && pos == cursor && wHighlight_obj)
				fil = terrain->filter.goldpal; // highlight animation
			else if (!use_view_mask && pnm->Compare(pnm_selection) && sel_blink_state)
				fil = terrain->filter.goldpal; // highlight selected animation



			// L1 elevation
			int y_elev = tiles[mxy].elev;

			// get sprite
			Sprite* frame = pnm->anim ? pnm_frame_rules::get(pnm->anim->frames, pnm->frame_ofs) : nullptr;
			if (!frame)
				continue;

			// render sprite
			int mxx = (pnm->x_pos - xs_ofs) * 80 + pnm->x_ofs + ((((pnm->y_pos - ys_ofs * 2) & 1) != 0) ? 0 : 40);
			int myy = (pnm->y_pos - ys_ofs * 2) * 24 + pnm->y_ofs - y_elev * 18 + MSYOFS + 50;
			frame->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}



	// --- Render Layer 2 - Objects ---
	// --- Redner Units ---
	MapXY attack_pos;
	MapXY target_pos;
	MapUnit* attacker = NULL;
	SpellUnitRec* target = NULL;
	for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			MapXY pos = MapXY(n + xs_ofs, m + ys_ofs * 2);
			int mxy = ConvXY(pos);

			// select view area
			uint8_t* filter = GetUnitRangeFilter(n + xs_ofs, m + ys_ofs * 2);

			// tile selected
			int is_selected = (msel.size() && msel[0].IsSelected() && msel[0].x - xs_ofs == n && msel[0].y - ys_ofs * 2 == m);

			// first unit to render
			MapUnit* unit = Lunit[mxy];
			// L1 tile
			MapSprite* tile = &tiles[mxy];
			Sprite* sid = tile->L1;
			int sof = tile->elev;
			char slope = sid->name[2];
			// L2 tile
			Sprite* sid2 = tile->L2;

			// game mode view range
			int hide_units = use_view_mask && unit_view->view[mxy] < 1;
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (hide_units)
				filter = terrain->filter.darkpal;

			// render origin
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50/* + sid->y_ofs*/;

			// 3 pass render: 1) air units, 2) objects, 3) rest of units
			for (int pass = 0; pass < 3; pass++)
			{
				// units render:
				while (wUnits && unit && !hide_units)
				{
					// Pre-battle placement does not reveal enemy/scenario troops
					// hidden behind the normal tactical fog of war.
					if (deployment_mode && unit->is_enemy)
					{
						unit = unit->next;
						continue;
					}
					if ((pass == 0 && unit->unit->isAir()) || pass == 2)
					{
						if (unit->is_visible < 2 && use_view_mask)
						{
							unit = unit->next;
							continue;
						}

						// render unit
						uint8_t* filter_unit = render_filter;
						if (cursor_unit == unit && !use_view_mask)
							filter_unit = terrain->filter.goldpal;
                        int unit_x = mxx, unit_y = myy;
                        // The sprite alone moves between tiles. Coordinates, hit tests,
                        // AP, terrain occupancy and LOS remain at the committed tile.
                        if (unit->move_state == MapUnit::MOVE_STATE::MOVE &&
                            unit->move_presentation_phase > 0 &&
                            unit->move_step < unit->move_nodes.size())
                        {
                            const auto next = unit->move_nodes[unit->move_step].pos;
                            const int dst = ConvXY(next.x, next.y);
                            if (dst >= 0 && dst < static_cast<int>(tiles.size()) && tiles[dst].L1)
                            {
                                const auto [sx, sy] = GetPosOrigin(unit->coor);
                                const auto [dx, dy] = GetPosOrigin(next);
                                unit_x += spellcross_tactical::movement::Offset(dx-sx, unit->move_presentation_phase);
                                unit_y += spellcross_tactical::movement::Offset(dy-sy, unit->move_presentation_phase);
                            }
                        }
                        int top_y_ofs;
                        {
                            const spellcross_enhanced::ShadowCasterScope caster(
                                unit_y+sid->y_ofs+sid->y_size/2,
                                visibleCasters&&litTile(mxy)&&!filter&&!filter_unit,!unit->unit->isAir());
                            top_y_ofs = unit->Render(terrain, pic, pic_end, unit_x, unit_y, pic_x_size, filter_unit, filter, sid, w_unit_hud);
                        }

						// store attack-target positions in buffer (for projectile trajectory calculation)
						if (unit->isAttacker())
						{
							attacker = unit;
							attack_pos = MapXY(mxx + unit->attack_fire_x_org, myy + unit->attack_fire_y_org + sid->y_ofs - attacker->unit->isAir() * SpellUnitRec::AIR_UNIT_FLY_HEIGHT);
						}
						if (unit->isTarget())
						{
							target = unit->unit;
							target_pos = MapXY(mxx + 40, myy + sid->y_ofs + sid->y_size / 2 - target->isAir() * SpellUnitRec::AIR_UNIT_FLY_HEIGHT);
						}

						// render fire PNM animation
						if (unit->attack_state == MapUnit::ATTACK_STATE::FLIGHT && unit->attack_fire_pnm)
						{
							auto* pnm = unit->attack_fire_pnm;
							auto* frame = pnm->frames[unit->attack_fire_frame];
							int org_x = mxx + unit->attack_fire_x_org - (pnm->x_max + pnm->x_min) / 2;
							int org_y = myy + unit->attack_fire_y_org - (pnm->y_max + pnm->y_min) / 2;
							frame->Render(pic, pic_end, org_x, org_y, pic_x_size, filter);
						}

						// render hit PNM animation
						if (unit->attack_state == MapUnit::ATTACK_STATE::HIT && unit->attack_hit_pnm)
						{
							auto* frame = unit->attack_hit_pnm->frames[unit->attack_hit_frame];
							frame->Render(pic, pic_end, mxx, myy, pic_x_size, filter);
						}

						// render selection pointer for selected unit
						if (unit_selection && unit_selection == unit)
						{
							Sprite* frame = pnm_sipka.anim ? pnm_frame_rules::get(pnm_sipka.anim->frames, pnm_sipka.frame_ofs) : nullptr;
							if (frame)
                            {
                                const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
								frame->Render(pic, pic_end, unit_x, unit_y + top_y_ofs - pnm_sipka.anim->y_max - 8, pic_x_size, filter);
                            }
						}
					}
					else
						break;
					// go to next unit at this position
					unit = unit->next;
				}

				// object render:
				if (wL2 && pass == 1 && sid2)
				{
					auto filt = filter;
					if (!use_view_mask && cursor == pos && wHighlight_obj)
						filt = terrain->filter.goldpal;
					const spellcross_enhanced::ForegroundLayerScope scenery(spellcross_enhanced::PixelLayer::Scenery);
                    const spellcross_enhanced::ShadowCasterScope caster(
                        myy+sid->y_ofs+sid->y_size/2,
                        visibleCasters&&litTile(mxy)&&!filt);
					sid2->Render(pic, pic_end, mxx, myy + sid->y_ofs, pic_x_size, filt);
				}

				// render tile/object hit PNM animation
				if (wL2 && pass == 2 && tile->hit_pnm)
				{
					auto* frame = tile->hit_pnm->frames[tile->hit_pnm_frame];
					frame->Render(pic, pic_end, mxx, myy, pic_x_size, filter);
				}

				// mark target tile position
				if (tile->is_target)
					target_pos = MapXY(mxx + 40, myy + sid->y_ofs + sid->y_size / 2);
			}
		}
	}

	// render projectile
	if (attacker && attacker->attack_state == MapUnit::ATTACK_STATE::FLIGHT && attack_pos.IsSelected() && target_pos.IsSelected() && attacker->unit && attacker->unit->hasProjectile(target))
	{
		// NOTE: do not use 'unit' here (it is the tile-loop iterator and may be NULL).
		double angle = attacker->unit_angle;
		if (attacker->unit->projectile)
		{
			auto* glyph = attacker->unit->projectile->GetGlyph(angle);
			if (glyph)
			{
				int dx = target_pos.x - attack_pos.x;
				int dy = target_pos.y - attack_pos.y;
				int denom = (attacker->attack_proj_delay > 0) ? attacker->attack_proj_delay : 1;
				int mxx = attack_pos.x + dx * attacker->attack_proj_step / denom - glyph->x_size / 2;
				int myy = attack_pos.y + dy * attacker->attack_proj_step / denom - glyph->y_size / 2;
				glyph->Render(pic, pic_end, pic_x_size, mxx, myy);
			}
		}
	}



	// show debug order lines
	/*for(int k = 0; k < (int)dbg_ord.size()-1; k++)
	{
		MapXY mxy = dbg_ord[k];
		MapXY nxy = dbg_ord[k+1];

		// skip if not in visible area
		if(mxy.x < xs_ofs || mxy.x >= (xs_ofs + xs_size) || mxy.y < ys_ofs * 2 || mxy.y >= (ys_ofs * 2 + ys_size))
			continue;
		if(nxy.x < xs_ofs || nxy.x >= (xs_ofs + xs_size) || nxy.y < ys_ofs * 2 || nxy.y >= (ys_ofs * 2 + ys_size))
			continue;

		// L1 elevation
		Sprite* mspr = tiles[ConvXY(mxy)].L1;
		int m_y_elev = tiles[ConvXY(mxy)].elev;
		Sprite* nspr = tiles[ConvXY(nxy)].L1;
		int n_y_elev = tiles[ConvXY(nxy)].elev;

		// line ends
		int mxx = (mxy.x - xs_ofs)*80 + ((((mxy.y - ys_ofs*2) & 1) != 0) ? 0 : 40) + mspr->x_size/2;
		int myy = (mxy.y - ys_ofs * 2) * 24 - m_y_elev*18 + MSYOFS + 50 + mspr->y_ofs + mspr->y_size/2;
		int nxx = (nxy.x - xs_ofs)*80 + ((((nxy.y - ys_ofs*2) & 1) != 0) ? 0 : 40) + nspr->x_size/2;
		int nyy = (nxy.y - ys_ofs * 2) * 24 - n_y_elev*18 + MSYOFS + 50 + nspr->y_ofs + nspr->y_size/2;

		plot_line(pic, pic_end, 0, 0, pic_x_size, 252, mxx,myy, nxx,nyy);
	}*/


	// --- Redner Layer 7+8 sound marks ---
	terrain->font->SetFilter(terrain->filter.darker);
	for (auto& sound : sounds->sounds)
	{
		if (!(sound.GetType() == MapSound::SoundType::LOOP && wSoundLoop || sound.GetType() == MapSound::SoundType::RANDOM && wSound))
			continue;
		auto pos = sound.GetPosition();

		// skip if not in visible area
		if (pos.x < xs_ofs || pos.x >= (xs_ofs + xs_size) || pos.y < ys_ofs * 2 || pos.y >= (ys_ofs * 2 + ys_size))
			continue;
		int mxy = ConvXY(pos);

		// get tile
		Sprite* spr = tiles[mxy].L1;
		int sof = tiles[mxy].elev;

		// render sprite
		n = pos.x - xs_ofs;
		m = pos.y - ys_ofs * 2;
		int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
		int myy = m * 24 - sof * 18 + MSYOFS + 50;

		bool blink = (&sound == sound_selection) & sel_blink_state;

		int color = (blink) ? 214 : 252;
		string glyph = "\x1F";
		if (sound.GetType() == MapSound::SoundType::LOOP)
		{
			glyph += " \x1E";
			color = (!blink) ? 214 : 252;//217;
		}

		terrain->font->Render(pic, pic_end, pic_x_size, mxx, myy + spr->y_ofs - 7, 80, spr->y_size, glyph, color, 254, SpellFont::SOLID);
		string hstr = string(sound.GetName());
		terrain->font->Render(pic, pic_end, pic_x_size, mxx, myy + spr->y_ofs + 7, 80, spr->y_size, hstr, color, 254, SpellFont::SOLID);
	}




	// --- Events:
	if (wEvents)
	{
		terrain->font->SetFilter(terrain->filter.darker);
		terrain->font7->SetFilter(terrain->filter.darker);

		// render event-unit connection lines:
		for (auto& evt : events->GetEvents())
		{
			if (!evt->hasPosition())
				continue;
			auto ev_pos = evt->GetPosition();

			// event position in surface
			Sprite* spr = tiles[ConvXY(ev_pos)].L1;
			auto [mxx, myy] = GetSurfPos(ev_pos);
			mxx += 40;
			myy += spr->y_ofs + spr->y_size / 2;

			for (auto& unit : evt->units)
			{
				// unit position in surface
				Sprite* spr = tiles[ConvXY(unit.unit->coor)].L1;
				auto [mxx2, myy2] = GetSurfPos(unit.unit->coor);
				mxx2 += 40;
				myy2 += spr->y_ofs + spr->y_size / 2;
				if (unit.unit->unit->isAir())
					myy2 -= SpellUnitRec::AIR_UNIT_FLY_HEIGHT;

				int is_selected = (cursor_unit == unit.unit || evt == GetSelectEvent());

				const struct { int x; int y; int color; } ofs[] = { {0,0,252},{0,1,253},{0,-1,253},{1,0,253},{-1,0,253} };
				for (int k = (is_selected * 4); k >= 0; k--)
					plot_line(pic, pic_end, 0, 0, pic_x_size, ofs[k].color, mxx + ofs[k].x, myy + ofs[k].y, mxx2 + ofs[k].x, myy2 + ofs[k].y);
			}
		}

		auto start_evts = events->GetMissionStartEvent();

		// render event marks:
		events->ListerClear();
		while (true)
		{
			// get some events at the same position
			auto list = events->ListerGet();
			if (list.empty())
				break;

			// skip if not in visible area
			MapXY pos = list[0]->GetPosition();
			int mxy = ConvXY(pos);
			if (pos.x < xs_ofs || pos.x >= (xs_ofs + xs_size) || pos.y < ys_ofs * 2 || pos.y >= (ys_ofs * 2 + ys_size))
				continue;

			// get tile
			Sprite* spr = tiles[mxy].L1;
			int sof = tiles[mxy].elev;
			n = pos.x - xs_ofs;
			m = pos.y - ys_ofs * 2;
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50 + spr->y_ofs;

			std::vector<string> labels;
			std::vector<int> colors;
			for (auto& evt : list)
			{
				std::string label = "\x1C";
				if (evt->is_objective)
					label += "\x17";
				label += evt->type_name;
				if (evt->probability != 100)
					label += string_format("(%d%%)", evt->probability);
				if (!evt->units.empty())
					label += "\x1A";
				if (!evt->texts.empty())
					label += "\x1B";
				if (!evt->video.empty())
					label += "\x16";
				labels.push_back(label);
				bool is_selected = (GetSelectEvent() == evt && !evt->in_placement);
				int color = (is_selected && sel_blink_state) ? 214 : 252;
				colors.push_back(color);
			}

			terrain->font->Render(pic, pic_end, pic_x_size, mxx, myy, 80, spr->y_size, labels, colors, 254, SpellFont::SOLID);
			int myy2 = myy;
			if (labels.size())
				myy2 = terrain->font->GetNextY();

			// append MissionStarts
			auto ms_list = events->ListerGetMissionStart(pos);
			for (auto& unit : ms_list)
			{
				// make label on top of unit
				auto evt = unit->unit->creator_event;
				if (!evt)
					continue;
				string label = "?" + evt->type_name;
				if (evt->probability != 100)
					label += string_format("(%d%%)", evt->probability);
				int y_ofs = (unit->unit->unit->isAir()) ? (myy - SpellUnitRec::AIR_UNIT_FLY_HEIGHT) : myy2;
				terrain->font7->Render(pic, pic_end, pic_x_size, mxx, y_ofs, 80, 10, label, 252, 254, SpellFont::SOLID);
			}

		}

		// render rest of MissionStarts
		auto ms_list = events->ListerGetMissionStart();
		for (auto& unit : ms_list)
		{
			// make label on top of unit
			auto evt = unit->unit->creator_event;
			if (!evt)
				continue;

			// skip if not in visible area
			MapXY pos = unit->unit->coor;
			int mxy = ConvXY(pos);
			if (pos.x < xs_ofs || pos.x >= (xs_ofs + xs_size) || pos.y < ys_ofs * 2 || pos.y >= (ys_ofs * 2 + ys_size))
				continue;

			// get tile
			Sprite* spr = tiles[mxy].L1;
			int sof = tiles[mxy].elev;
			n = pos.x - xs_ofs;
			m = pos.y - ys_ofs * 2;
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50 + spr->y_ofs;

			string label = "?" + evt->type_name;
			if (evt->probability != 100)
				label += string_format("(%d%%)", evt->probability);
			int y_ofs = (unit->unit->unit->isAir()) ? (-SpellUnitRec::AIR_UNIT_FLY_HEIGHT) : 0;
			terrain->font7->Render(pic, pic_end, pic_x_size, mxx, myy + y_ofs, 80, spr->y_size, label, 252, 254, SpellFont::SOLID);
		}




		/*for(m = 0; m < ys_size; m++)
		{
			if(m + ys_ofs * 2 >= y_size)
				break;
			for(n = 0; n < xs_size; n++)
			{
				if(n + xs_ofs >= x_size)
					break;
				int x_pos = n + xs_ofs;
				int y_pos = m + ys_ofs*2;
				int mxy = ConvXY(x_pos,y_pos);

				// get tile
				Sprite* spr = tiles[mxy].L1;
				int sof = tiles[mxy].elev;
				int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
				int myy = m * 24 - sof * 18 + MSYOFS + 50 + spr->y_ofs;

				if(events->CheckEvent(mxy))
				{
					vector<string> labels;
					auto list = events->GetEvents(mxy);
					int is_selected = false;
					for(auto & evt : list)
					{
						labels.push_back("\x1C" + evt->type_name);
						if(evt->probability != 100)
							labels.back() += string_format("(%d%%)",evt->probability);
						if(!evt->units.empty())
							labels.back() += "\x1A";
						if(!evt->texts.empty())
							labels.back() += "\x1B";
						is_selected |= (GetSelectEvent() == evt && !evt->in_placement);
					}

					int color = (is_selected && sel_blink_state)?214:252;
					terrain->font->Render(pic,pic_end,pic_x_size,mxx,myy,80,spr->y_size,labels,color,254,SpellFont::SOLID);
				}
				else
				{
					// show events associated to units (MissionStart and SeeUnit):

					auto unit = Lunit[mxy];
					while(unit)
					{
						if(unit->map_event && unit->map_event->isMissionStart())
						{
							// found matching MissionStart() event:
							auto evt = unit->map_event;
							int is_selected = (evt == GetSelectEvent());

							// make label on top of unit
							string label = "?" + evt->type_name;
							if(evt->probability != 100)
								label += string_format("(%d%%)",evt->probability);
							//label += "\x1A";

							// plot it
							int y_ofs = (unit->unit->isAir())?(-SpellUnitRec::AIR_UNIT_FLY_HEIGHT):0;
							int color = (is_selected && sel_blink_state)?214:252;
							terrain->font7->Render(pic,pic_end,pic_x_size,mxx,myy + y_ofs,80,spr->y_size,label,color,254,SpellFont::SOLID);
						}
						else if(unit->trig_event && unit->trig_event->isSeeUnit())
						{
							// SeeUnit() event:
							auto evt = unit->trig_event;
							int is_selected = (evt == GetSelectEvent());

							// make label on top of unit
							string label = "\x1C" + evt->type_name;
							if(evt->probability != 100)
								label += string_format("(%d%%)",evt->probability);
							if(!evt->units.empty())
								label += "\x1A";
							if(!evt->texts.empty())
								label += "\x1B";

							// plot it
							int y_ofs = (unit->unit->isAir())?(-SpellUnitRec::AIR_UNIT_FLY_HEIGHT):0;
							int color = (is_selected && sel_blink_state)?214:252;
							terrain->font->Render(pic,pic_end,pic_x_size,mxx,myy + y_ofs,80,spr->y_size,label,color,254,SpellFont::SOLID);
						}

						unit = unit->next;
					}
				}



			}
		}*/
	}






	// DEBUG: render mean elevations (for units view range)
	/*for(m = 0; m < ys_size; m++)
	{
		if(m + ys_ofs * 2 >= y_size)
			break;
		for(n = 0; n < xs_size; n++)
		{
			if(n + xs_ofs >= x_size)
				break;
			int x_pos = n + xs_ofs;
			int y_pos = m + ys_ofs*2;
			int mxy = ConvXY(x_pos,y_pos);

			// get view height map elevation
			auto [vx, vy, vz] = GetUnitsViewTileCenter(x_pos, y_pos);
			auto [tile_id, vh] = GetUnitsViewMask(vx, vy);
			string hstr = string_format("%d",vh);

			// get tile
			Sprite* spr = L1[mxy];
			int sof = elev[mxy];

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;

			terrain->font7->Render(pic, pic_end, pic_x_size, mxx, myy + spr->y_ofs, 80, spr->y_size, hstr, 252, 254, SpellFont::DIAG);
		}
	}*/

	// Debug: render remaining ap/fire	
	/*for(m = 0; m < ys_size; m++)
	{
		if(m + ys_ofs * 2 >= y_size)
			break;
		for(n = 0; n < xs_size; n++)
		{
			if(n + xs_ofs >= x_size)
				break;
			int x_pos = n + xs_ofs;
			int y_pos = m + ys_ofs*2;
			int mxy = ConvXY(x_pos,y_pos);

			if(!GetUnitRangeFilter(mxy))
				continue;

			// get view height map elevation
			int ap_left = unit_ap_left[mxy];
			int fire_left = unit_fire_left[mxy];
			if(fire_left < 1)
				continue;
			string hstr = string_format("%c %d",29,fire_left);

			// get tile
			Sprite* spr = L1[mxy];
			int sof = elev[mxy];

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;

			//terrain->font7->Render(pic,pic_end,pic_x_size,mxx,myy + spr->y_ofs,80,spr->y_size,hstr,252,254,SpellFont::DIAG);
			terrain->font7->Render(pic,pic_end,pic_x_size,mxx,myy + spr->y_ofs,80,spr->y_size,hstr,252,254,SpellFont::RIGHT_DOWN);
		}
	}*/

	// put unit range view mode string (game mode)
	string unit_view_string;
	if (viewingUnitMoveRange())
		unit_view_string = "MOVEMENT MODE";
	else if (viewingUnitAttackRange())
		unit_view_string = "ATTACK MODE";
	if (!unit_view_string.empty())
		terrain->font->Render(pic, pic_end, pic_x_size, surf_x_origin + surf_x - 150, surf_y_origin + 0, 150, 50, unit_view_string, 255, 254, SpellFont::RIGHT_DOWN);




	// Sample the battlefield into screen pixels first. The HUD is then drawn
	// at native screen size, so its controls and text keep their hit boxes.
	if (hud_surface_height != screen_height || pic_y_buffer.size() != static_cast<size_t>(screen_width))
		surf_modified = true;
	const int hud_buffer_height = (std::max)(screen_height, 480);
	screen_pixels.resize(static_cast<size_t>(screen_width) * hud_buffer_height);
    // Snapshot the composited native battlefield before the HUD and before
    // releasing the map lock. Upscale original sprites, not zoom-repeated pixels.
    static thread_local std::vector<uint8_t> nativeArtStorage;
    auto& nativeArt=nativeArtStorage;
    nativeArt.clear();
    if (spriteUpscale || newFilters || gpuCandidate)
    {
        nativeArt.resize(static_cast<size_t>(surf_x)*surf_y);
        for (int y=0;y<surf_y;++y)
            std::memcpy(nativeArt.data()+static_cast<size_t>(y)*surf_x,
                pic+static_cast<size_t>(surf_y_origin+y)*pic_x_size+surf_x_origin,surf_x);
    }
    const int nativeWidth=surf_x, nativeHeight=surf_y;
    static thread_local std::vector<spellcross_enhanced::Tag> screenLightStorage;
    auto& screenLight=screenLightStorage;
    screenLight.clear();
    // Only the final visible ground receives the projected shade. Foreground
    // sprites, overlays, fog and protected palette indices have no tags.
    if(directionalShadows||ambientStrength) groundLight.ApplyShadows();
    const bool validateNative=enhancedGround && zoom_percent>=100;
    if (enhancedGround)
    {
        screenLight.resize(static_cast<size_t>(screen_width) * screen_height);
        if(validateNative) groundLight.Validate(pic,static_cast<size_t>(pic_end-pic),pic_x_size);
    }
    int previousLightRow=-1;
	std::vector<int> columns(screen_width);
	for (int x = 0; x < screen_width; ++x)
		columns[x] = spellcross_tactical::MapPixel(x, zoom_percent);
	for (int y = 0; y < screen_height; ++y)
	{
		const auto* source = &pic[(surf_y_origin +
			spellcross_tactical::MapPixel(y, zoom_percent)) * pic_x_size + surf_x_origin];
		auto* target = &screen_pixels[static_cast<size_t>(y) * screen_width];
		if (zoom_percent == 100)
			std::memcpy(target, source, screen_width);
		else
			for (int x = 0; x < screen_width; ++x)
				target[x] = source[columns[x]];
        if (enhancedGround)
        {
            const int sy=spellcross_tactical::MapPixel(y,zoom_percent);
            auto* dst=screenLight.data()+static_cast<size_t>(y)*screen_width;
            if(y>0 && sy==previousLightRow)
                std::copy_n(dst-screen_width,screen_width,dst);
            else if(validateNative)
            {
                const auto* src=groundLight.MatchedRow(sy);
                if(!src) std::fill_n(dst,screen_width,0);
                else if(zoom_percent==100) std::copy_n(src,screen_width,dst);
                else for(int x=0;x<screen_width;++x) dst[x]=src[columns[x]];
            }
            else
                for(int x=0;x<screen_width;++x)
                    dst[x]=groundLight.Match(pic,static_cast<size_t>(pic_end-pic),pic_x_size,
                        surf_x_origin+columns[x],surf_y_origin+sy);
            if(foregroundMask)
                for(int x=0;x<screen_width;++x)
                    if(groundLight.WeatherAt(surf_x_origin+columns[x],surf_y_origin+sy,target[x]))
                        dst[x]|=spellcross_enhanced::WeatherBit;
            previousLightRow=sy;
        }
	}
	hud_surface_height = screen_height;
	screen_surface_width = screen_width;
	RenderHUD(screen_pixels.data(), screen_pixels.data() + screen_pixels.size(),
		screen_width, &cursor, cursor_unit, screen_width, screen_height, hud_buttons_cb);


	// Snapshot the mission flag while the map is still locked.
	const bool is_night = params.is_night;
	// unlock stuff while rendering
	unit_view->ResultLock(false);
	unit_range->ResultLock(false);
	ReleaseMap();


	// --- translate indexed image buffer to RGB bitmap scanline by scanline:

    const auto perfRGB=profiling?spellcross_perf::Clock::now():spellcross_perf::Stamp{};
    // Rebuild the palette when gamma, brightness or color temperature changes.
    // This modifies only presentation RGB, never the original indexed assets.
    const auto& settings = spellcross_display::Current();
    if (last_gamma != settings.gamma || last_display_revision != spellcross_display::Revision())
    {
        last_gamma = settings.gamma;
        last_display_revision = spellcross_display::Revision();
        std::memcpy(pal, terrain->pal, sizeof(pal));
        const auto& lookup = spellcross_display::Tables().tactical;
        for (int k = 0; k < 256; ++k)
            for (int c = 0; c < 3; ++c)
                pal[k][c] = lookup[c][pal[k][c]];
    }

    // Keep the live palette intact (including water cycling and display settings).
    // NightMission affects the final indexed tactical surface, not shared assets.
    spellcross_night::Palette night_palette;
    const auto* output_pal = spellcross_night::SelectPalette(pal, night_palette, is_night);

#ifdef _WIN32
    // Compute the existing visual effects on hardware, retaining the wx bitmap
    // presentation path. If creation, shader compilation, or readback fails,
    // execute the unmodified CPU renderer with the same options.
    if(gpuCandidate && !nativeArt.empty())
    {
        static thread_local spellcross_gpu::Backend gpu;
        static thread_local std::vector<int> gpuHud;
        static thread_local bool reported=false,reportedFailure=false;
        gpuHud.resize(screen_width);
        for(int x=0;x<screen_width;++x) gpuHud[x]=GetHUDtop(x);
        const spellcross_gpu::Frame frame{
            physical_width,physical_height,screen_width,screen_height,nativeWidth,nativeHeight,
            zoom_percent,display_scale_percent,int(settings.smooth_scaling),settings.tactical_filter,
            int(settings.tactical_dedither),settings.tactical_sharpen,int(rgbLighting),int(materialDetail),
            int(spriteUpscale),int(is_night),textureWorldX,textureWorldY,
            materialStrength,lightingGrade,int(settings.material_v2),waterStrength,waterPhase,
            settings.water_v2?1:0,
            atmosphere,atmosphereIntensity,atmospherePhase,int(weatherV2),
            postprocess?settings.post_bloom:0,postprocess?settings.post_contrast:0,
            postprocess?settings.post_vignette:0,postprocess?settings.post_grain:0};
        bool completed=false;
        {
            wxNativePixelData pixels(bmp);
            if(pixels)
            {
                wxNativePixelData::Iterator row(pixels);
                completed=gpu.Run(frame,nativeArt.data(),screen_pixels.data(),output_pal,
                    screenLight.empty()?nullptr:screenLight.data(),gpuHud.data(),
                    [&](int,const uint32_t* source) {
                        auto* dest=row.m_ptr;
                        for(int x=0;x<physical_width;++x)
                        {
                            const auto c=source[x];
                            *dest++=static_cast<uint8_t>(c>>16);
                            *dest++=static_cast<uint8_t>(c>>8);
                            *dest++=static_cast<uint8_t>(c);
                        }
                        row.OffsetY(pixels,1);
                    });
            }
        }
        if(completed)
        {
            if(!reported)
            {
                const auto adapter=wxString(gpu.Adapter()).utf8_str();
                spellcross_diag::Log(spellcross_diag::Level::Info,"RENDER_GPU","D3D11 hardware compute active adapter=%s",adapter.data());
                reported=true;
            }
            if(profiling)
            {
                perf.pendingProfile.gpuActive=1;
                perf.pendingReadback=gpu.readbackMs;
                perf.pendingMap=spellcross_perf::Millis(perfStart,perfRGB);
                perf.pendingRGB=spellcross_perf::Millis(perfRGB,spellcross_perf::Clock::now());
            }
            CommitRenderSurfModified();
            return 0;
        }
        if(!reportedFailure)
        {
            spellcross_diag::Log(spellcross_diag::Level::Warning,"RENDER_GPU","CPU fallback: %s",gpu.Error().c_str());
            reportedFailure=true;
        }
    }
#endif

    // The normal renderer must not run through the experimental RGB path.
    // In particular, do not prepare HUD guards, row workers, filter objects,
    // texture maps or per-pixel feature checks when no effect is active.
    if(!enhancedGround && !spriteUpscale && !newFilters)
    {
        {
            wxNativePixelData data(bmp);
            if(!data) return 1;
            wxNativePixelData::Iterator pixel(data);
            static thread_local spellcross_legacy_rgb::Scaler legacy;
            legacy.Prepare(screen_pixels.data(),output_pal,screen_width,screen_height,
                physical_width,physical_height,display_scale_percent,
                display_scale_percent==125 && settings.smooth_scaling);
            for(int y=0;y<physical_height;++y)
            {
                legacy.Write(y,pixel.m_ptr);
                pixel.OffsetY(data,1);
            }
        }
        if(profiling)
        {
            perf.pendingMap=spellcross_perf::Millis(perfStart,perfRGB);
            perf.pendingRGB=spellcross_perf::Millis(perfRGB,spellcross_perf::Clock::now());
        }
        CommitRenderSurfModified();
        return 0;
    }

    // Use the full 24-bit RGB output for terrain material variation. The
    // original palette remains authoritative for all untagged pixels.
    static thread_local std::vector<spellcross_enhanced::RGB> enhancedRGBStorage;
    auto& enhancedRGB=enhancedRGBStorage;
    enhancedRGB.clear();
    static thread_local std::vector<int> hudTopsStorage;
    auto& hudTops=hudTopsStorage;
    hudTops.resize(screen_width);
    for(int x=0;x<screen_width;++x) hudTops[x]=GetHUDtop(x);
    if (enhancedGround)
    {
        static thread_local spellcross_enhanced::RGBTable rgbTableStorage;
        auto& rgbTable=rgbTableStorage;
        if(rgbLighting)
        {
            rgbTable.Prepare(output_pal, is_night,lightingGrade);
            enhancedRGB.resize(screenLight.size());
        }
        spellcross_render_rows::Run(screen_height,static_cast<size_t>(screen_width)*screen_height>=262144,
            [&](int first,int last) {
        for (int y=first;y<last;++y)
            for(int x=0;x<screen_width;++x)
            {
                const auto i=static_cast<size_t>(y)*screen_width+x;
                const auto packed=screenLight[i];
                const auto tag=packed&spellcross_enhanced::TerrainTagMask;
                const auto index=screen_pixels[i];
                // HUD is never enhanced, even if an indexed colour coincides.
                const bool valid=tag && spellcross_enhanced::TagIndex(tag)==index &&
                    y<hudTops[x];
                const auto* color=valid && rgbLighting ? rgbTable.Color(tag) : output_pal[index];
                screenLight[i]=(valid?tag:0)|((foregroundMask&&y<hudTops[x])?(packed&spellcross_enhanced::WeatherBit):0);
                if(rgbLighting) std::copy_n(color,3,enhancedRGB[i].begin());
            }
        });
    }
    const auto rgbAt = [&](int x,int y) -> const uint8_t* {
        const auto i=static_cast<size_t>(y)*screen_width+x;
        return enhancedRGB.empty() ? output_pal[screen_pixels[i]] : enhancedRGB[i].data();
    };

    // Generate each required texture only once. The cache is immutable
    // after creation and independent of original game data or camera motion.
    using namespace spellcross_enhanced;
    static TextureBank textureBank;
    constexpr auto materialCount=static_cast<size_t>(Material::Count);
    std::array<const std::vector<MicroDetail>*,materialCount> textureMaps{};
    const int microStrength=materialDetail ? materialStrength : 0;
    const bool surfaceEffects=microStrength||waterStrength||atmosphere;
    std::vector<int> textureX,textureY;
    if(surfaceEffects)
    {
        size_t remainingMaterials=materialCount;
        for(const auto packed:screenLight)
        {
            const auto tag=packed&TerrainTagMask;
            if(!tag||!microStrength||TagMaterial(tag)==Material::Water) continue;
            const auto material=TagMaterial(tag);
            const auto index=static_cast<size_t>(material);
            if(!textureMaps[index])
            {
                textureMaps[index]=&textureBank.Get(material);
                if(--remainingMaterials==0) break;
            }
        }
        textureX.resize(physical_width);
        textureY.resize(physical_height);
        for(int x=0;x<physical_width;++x)
            textureX[x]=TextureCoordinate(textureWorldX,x,zoom_percent,display_scale_percent);
        for(int y=0;y<physical_height;++y)
            textureY[y]=TextureCoordinate(textureWorldY,y,zoom_percent,display_scale_percent);
    }
    const auto tagAt=[&](int x,int y)->Tag {
        return screenLight.empty()?0:(screenLight[static_cast<size_t>(y)*screen_width+x]&TerrainTagMask);
    };
    const auto detailAt=[&](RGB color,Tag tag,int x,int y)->RGB {
        if(!tag) return color;
        const auto material=TagMaterial(tag);
        const int u=textureX[x],v=textureY[y];
        if(material==Material::Water)
        {
            if(settings.water_v2&&waterStrength)
                color=ApplyWaterV2(color,u,v,waterPhase,waterStrength,
                    WaterIndex(TagIndex(tag)),is_night);
            else color=ApplyWater(color,u,v,waterPhase,waterStrength,is_night);
        }
        else if(const auto* texture=textureMaps[static_cast<size_t>(material)];texture&&microStrength)
        {
            auto detail=TextureBank::Sample(*texture,u,v);
            if(settings.material_v2)
                detail=BlendMaterialDetail(detail,TextureBank::Sample(*texture,u/3+v/7+173,v/5-u/11+89),material);
            color=ApplyMicroDetail(color,detail,material,microStrength,is_night);
        }
        return weatherV2?color:ApplyAtmosphere(color,atmosphere,atmosphereIntensity,u,v,atmospherePhase,is_night);
    };

    const auto weatherAt=[&](RGB color,int x,int y,int lx,int ly)->RGB {
        if(!weatherV2||ly>=hudTops[lx]) return color;
        const auto i=static_cast<size_t>(ly)*screen_width+lx;
        if(!screenLight[i]) return color;
        // Ground tags or explicitly visible foreground writes only.
        return ApplyAtmosphereV2(color,atmosphere,atmosphereIntensity,textureX[x],textureY[y],atmospherePhase,is_night);
    };

    // Share the conservative ownership mask with the weather layer. Bloom
    // samples only visible, eligible neighbours in the logical framebuffer.
    const auto postAt=[&](RGB color,int x,int y,int lx,int ly)->RGB {
        if(!postprocess||ly>=hudTops[lx]) return color;
        const auto eligible=[&](int sx,int sy) {
            return sx>=0&&sy>=0&&sx<screen_width&&sy<screen_height&&sy<hudTops[sx]&&
                screenLight[static_cast<size_t>(sy)*screen_width+sx]!=0;
        };
        if(!eligible(lx,ly)) return color;
        std::array<int,3> glow{};
        if(settings.post_bloom)
        {
            constexpr int dx[]={-2,2,0,0},dy[]={0,0,-2,2};
            for(int i=0;i<4;++i)
            {
                const int sx=lx+dx[i],sy=ly+dy[i];
                if(!eligible(sx,sy)) continue;
                const auto* rgb=rgbAt(sx,sy);
                const auto bright=BloomSource({rgb[0],rgb[1],rgb[2]});
                for(int c=0;c<3;++c) glow[c]+=bright[c];
            }
            // Sum of four taps is consumed by ApplyPostprocess directly.
            for(auto& c:glow) c/=4;
        }
        return ApplyPostprocess(color,glow,x,y,physical_width,physical_height,
            settings.post_bloom,settings.post_contrast,settings.post_vignette,settings.post_grain,is_night);
    };

    // Original artwork reconstruction is independent of both terrain effects.
    static thread_local EdgePalette edgePaletteStorage;
    auto& edgePalette=edgePaletteStorage;
    std::vector<Subpixel> nativeX,nativeY;
    if(spriteUpscale && nativeWidth>0 && nativeHeight>0)
    {
        edgePalette.Prepare(output_pal);
        nativeX.resize(physical_width);
        nativeY.resize(physical_height);
        for(int x=0;x<physical_width;++x)
            nativeX[x]=NativeSample(x,zoom_percent,display_scale_percent,nativeWidth);
        for(int y=0;y<physical_height;++y)
            nativeY[y]=NativeSample(y,zoom_percent,display_scale_percent,nativeHeight);
    }
    const auto rawAt=[&](int x,int y)->const uint8_t* {
        return output_pal[screen_pixels[static_cast<size_t>(y)*screen_width+x]];
    };
    const auto upscaleAt=[&](RGB color,RGB original,int x,int y,int lx,int ly)->RGB {
        if(nativeX.empty() || nativeY.empty()) return color;
        // A conservative HUD guard also covers its interpolated edge.
        if(ly+2>=hudTops[lx] || ly+2>=hudTops[(std::max)(0,lx-1)] ||
           ly+2>=hudTops[(std::min)(screen_width-1,lx+1)]) return color;
        const auto sx=nativeX[x],sy=nativeY[y];
        const auto index=nativeArt[static_cast<size_t>(sy.index)*nativeWidth+sx.index];
        const auto logicalIndex=screen_pixels[static_cast<size_t>(ly)*screen_width+lx];
        // Coordinate changes may not shift hard markers or black borders.
        if(Reserved(index)||Reserved(logicalIndex)) return color;
        const auto rebuilt=Reconstruct(nativeArt.data(),nativeWidth,nativeHeight,
            sx,sy,output_pal,edgePalette);
        return PreserveLighting(rebuilt,color,original);
    };

    // Shader-style CPU filters operate on the native indexed battlefield
    // converted to RGB, not on the already enlarged HUD/bitmap. The
    // existing lighting contribution is preserved as an independent delta.
    static thread_local spellcross_filters::Image filteredArtStorage;
    auto& filteredArt=filteredArtStorage;
    static thread_local spellcross_filters::AxisCache axes;
    static thread_local spellcross_filters::Scanline filteredRowsStorage;
    auto& filteredRows=filteredRowsStorage;
    const auto& filterX=axes.x;
    const auto& filterY=axes.y;
    std::vector<int> hudGuard;
    const bool filtersReady=newFilters && nativeWidth>0 && nativeHeight>0 && !nativeArt.empty();
    if(filtersReady)
    {
        filteredArt.Prepare(nativeArt.data(),nativeWidth,nativeHeight,output_pal,
            settings.tactical_dedither,settings.tactical_sharpen);
        axes.Prepare(physical_width,physical_height,nativeWidth,nativeHeight,
            zoom_percent,display_scale_percent,settings.tactical_filter);
        if(spellcross_filters::FourTap(settings.tactical_filter))
            filteredRows.Reset(filteredArt,filterX);
        hudGuard.resize(screen_width);
        // Keep the entire HUD and its interpolation fringe unfiltered.
        for(int x=0;x<screen_width;++x)
        {
            int top=GetHUDtop(x);
            for(int dx=-2;dx<=2;++dx)
                top=(std::min)(top,GetHUDtop(std::clamp(x+dx,0,screen_width-1)));
            hudGuard[x]=top-2;
        }
    }
    const bool useRowCache=filtersReady && spellcross_filters::FourTap(settings.tactical_filter);
    const auto filterAt=[&](RGB color,RGB original,int x,int y,int lx,int ly)->RGB {
        if(!filtersReady || ly>=hudGuard[lx]) return color;
        const auto i=static_cast<size_t>(ly)*screen_width+lx;
        if(spellcross_filters::Protected(screen_pixels[i])) return color;
        const auto& ax=filterX[x]; const auto& ay=filterY[y];
        if(!filteredArt.Filterable(ax.nearest,ay.nearest)) return color;
        const bool enlarged=zoom_percent*display_scale_percent>10000;
        const auto result=useRowCache ? filteredRows.Sample(x,ay) :
            settings.tactical_filter==spellcross_filters::Scale2x && enlarged ? filteredArt.SampleScale2x(ax,ay) :
            settings.tactical_filter==spellcross_filters::SoftEPX && enlarged ? filteredArt.SampleSoftEPX(ax,ay) :
            settings.tactical_filter==spellcross_filters::Triangular ? filteredArt.SampleTriangle(ax,ay) :
            settings.tactical_filter==spellcross_filters::CRTScanline ?
                filteredArt.SampleCRT(ax,ay,zoom_percent*display_scale_percent>=20000) :
            settings.tactical_filter==spellcross_filters::EdgeAdaptive ? filteredArt.SampleEdgeAdaptive(ax,ay) :
            filteredArt.Sample(ax,ay);
        if(explicitFilter)
            return PreserveLighting(result,color,original);
        // With the legacy scaling kernel selected, add only the native
        // dedither/sharpen correction. Keep the existing zoom/edge rendering.
        const auto index=nativeArt[static_cast<size_t>(ay.nearest)*nativeWidth+ax.nearest];
        const auto raw=spellcross_filters::PaletteRGB(output_pal,index);
        return PreserveLighting(color,result,raw);
    };

    wxNativePixelData data(bmp);
    if (!data)
        return 1;
    wxNativePixelData::Iterator p(data);
    // Acquire all row addresses on the GUI thread. Workers only write
    // disjoint raw bitmap rows while the bitmap lock remains held.
    std::vector<uint8_t*> outputRows(physical_height);
    for(int y=0;y<physical_height;++y)
    {
        outputRows[y]=p.m_ptr;
        p.OffsetY(data,1);
    }
    const bool parallelRGB=(enhancedGround||spriteUpscale||filtersReady) && !useRowCache &&
        static_cast<size_t>(physical_width)*physical_height>=262144;
    if (display_scale_percent == 125 && spellcross_display::UseSmoothScaling())
    {
        // Interpolate palette-corrected RGB, not indexed palette IDs. Keep
        // exactly the same logical canvas and HUD geometry as the sharp mode.
        // Sampling is centered so no extra blur is introduced at 100%.
        std::vector<spellcross_display::LinearSample> horizontal;
        horizontal.reserve(physical_width);
        for (int x = 0; x < physical_width; ++x)
            horizontal.push_back(spellcross_display::BilinearSample(x, 125, screen_width));

        spellcross_render_rows::Run(physical_height,parallelRGB,[&](int first,int last) {
        for (int y = first; y < last; ++y)
        {
            uint8_t* scan = outputRows[y];
            const auto vertical = spellcross_display::BilinearSample(y, 125, screen_height);
            if(useRowCache) filteredRows.Begin(filterY[y]);
            for (int x = 0; x < physical_width; ++x)
            {
                const auto& sample = horizontal[x];
                const auto* p00 = rgbAt(sample.first,vertical.first);
                const auto* p10 = rgbAt(sample.second,vertical.first);
                const auto* p01 = rgbAt(sample.first,vertical.second);
                const auto* p11 = rgbAt(sample.second,vertical.second);
                if (!surfaceEffects && !spriteUpscale && !filtersReady && !postprocess)
                {
                    for (int channel = 2; channel >= 0; --channel)
                        *scan++ = spellcross_display::BlendBilinear(
                            p00[channel], p10[channel], p01[channel], p11[channel],
                            sample.weight, vertical.weight);
                }
                else
                {
                    RGB color{};
                    for (int channel=0;channel<3;++channel)
                        color[channel]=spellcross_display::BlendBilinear(
                            p00[channel],p10[channel],p01[channel],p11[channel],
                            sample.weight,vertical.weight);
                    if(spriteUpscale || filtersReady)
                    {
                        RGB raw=color;
                        // Without lighting, the base already is the raw RGB.
                        if(rgbLighting)
                        {
                            const auto* r00=rawAt(sample.first,vertical.first);
                            const auto* r10=rawAt(sample.second,vertical.first);
                            const auto* r01=rawAt(sample.first,vertical.second);
                            const auto* r11=rawAt(sample.second,vertical.second);
                            for(int c=0;c<3;++c)
                                raw[c]=spellcross_display::BlendBilinear(r00[c],r10[c],r01[c],r11[c],
                                    sample.weight,vertical.weight);
                        }
                        if(spriteUpscale)
                            color=upscaleAt(color,raw,x,y,(x*100)/display_scale_percent,
                                (y*100)/display_scale_percent);
                        color=filterAt(color,raw,x,y,(x*100)/display_scale_percent,
                            (y*100)/display_scale_percent);
                    }
                    const auto tag=tagAt(sample.first,vertical.first);
                    // Never cross a material, sprite or HUD edge when
                    // synthesising detail after interpolation.
                    const bool detailEligible=surfaceEffects && SameMaterial(tag,tagAt(sample.second,vertical.first)) &&
                        SameMaterial(tag,tagAt(sample.first,vertical.second)) &&
                        SameMaterial(tag,tagAt(sample.second,vertical.second));
                    if(detailEligible) color=detailAt(color,tag,x,y);
                    if(weatherV2) color=weatherAt(color,x,y,(x*100)/display_scale_percent,(y*100)/display_scale_percent);
                    if(postprocess) color=postAt(color,x,y,(x*100)/display_scale_percent,(y*100)/display_scale_percent);
                    *scan++=color[2]; *scan++=color[1]; *scan++=color[0];
                }
            }
        }
        });
    }
    else
    {
        // Original 100% and sharp 125% output stay byte-for-byte unchanged.
        spellcross_render_rows::Run(physical_height,parallelRGB,[&](int first,int last) {
        for (int y = first; y < last; ++y)
        {
            uint8_t* scan = outputRows[y];
            const int sourceY = (y * 100) / display_scale_percent;
            if(useRowCache) filteredRows.Begin(filterY[y]);
            for (int x = 0; x < physical_width; ++x)
            {
                const int sourceX=(x * 100) / display_scale_percent;
                const auto* rgb = rgbAt(sourceX,sourceY);
                if(surfaceEffects || spriteUpscale || filtersReady || postprocess)
                {
                    RGB color={rgb[0],rgb[1],rgb[2]};
                    if(spriteUpscale || filtersReady)
                    {
                        const auto* raw=rawAt(sourceX,sourceY);
                        if(spriteUpscale)
                            color=upscaleAt(color,{raw[0],raw[1],raw[2]},x,y,sourceX,sourceY);
                        color=filterAt(color,{raw[0],raw[1],raw[2]},x,y,sourceX,sourceY);
                    }
                    if(surfaceEffects) color=detailAt(color,tagAt(sourceX,sourceY),x,y);
                    if(weatherV2) color=weatherAt(color,x,y,sourceX,sourceY);
                    if(postprocess) color=postAt(color,x,y,sourceX,sourceY);
                    *scan++=color[2]; *scan++=color[1]; *scan++=color[0];
                }
                else
                {
                    *scan++ = rgb[2];
                    *scan++ = rgb[1];
                    *scan++ = rgb[0];
                }
            }
        }
        });
    }


    if(profiling)
    {
        perf.pendingMap=spellcross_perf::Millis(perfStart,perfRGB);
        perf.pendingRGB=spellcross_perf::Millis(perfRGB,spellcross_perf::Clock::now());
    }

	// render surface changes processed
	CommitRenderSurfModified();

	return(0);
}

// get offset of visible map part
tuple<int, int> SpellMap::GetSurfPos(MapXY& pos)
{
	// relative pos in visible part of surface
	int x_pos = pos.x - xs_ofs;
	int y_pos = pos.y - ys_ofs * 2;
	auto mxy = ConvXY(pos);
	int sof = tiles[mxy].elev;
	int mxx = x_pos * 80 + (((y_pos & 1) != 0) ? 0 : 40);
	int myy = y_pos * 24 - sof * 18 + MSYOFS + 50;
	return tuple(mxx, myy);
}

// Original manual: a unit on higher terrain gains one tile of firing
// distance per full elevation level above its target. The UI must still show
// base range (without the height bonus), so compute this only for a target.
bool SpellMap::CanUnitFireFromTerrain(const MapUnit* shooter) const
{
    if (!shooter || !shooter->unit || shooter->isDead())
        return false;
    if (!(shooter->unit->fire_flags & SpellUnitRec::FIRE_NOT_SLOPES))
        return true;
    if (shooter->coor.x < 0 || shooter->coor.y < 0 ||
        shooter->coor.x >= x_size || shooter->coor.y >= y_size)
        return false;
    const int index = shooter->coor.y * x_size + shooter->coor.x;
    return index >= 0 && index < static_cast<int>(tiles.size()) &&
        tiles[index].L1 && tiles[index].L1->GetSlope() == 'A';
}

int SpellMap::GetEffectiveFireRange(const MapUnit* shooter, MapXY target) const
{
    if (!shooter || !shooter->unit)
        return 0;
    const int base = shooter->GetFireRange();
    // A one-tile melee reach is physical adjacency, not a projectile range.
    // The downhill elevation bonus must never turn range-1 units (including
    // Magotar) into ranged attackers.
    if (base <= 1)
        return base;
    if (!shooter->coor.IsSelected() || !target.IsSelected() ||
        shooter->coor.x < 0 || shooter->coor.y < 0 ||
        target.x < 0 || target.y < 0 ||
        shooter->coor.x >= x_size || shooter->coor.y >= y_size ||
        target.x >= x_size || target.y >= y_size)
        return base;
    const int from = shooter->coor.x + shooter->coor.y * x_size;
    const int to = target.x + target.y * x_size;
    if (static_cast<size_t>(from) >= tiles.size() ||
        static_cast<size_t>(to) >= tiles.size())
        return base;
    return base + (std::max)(0, tiles[from].elev - tiles[to].elev);
}

// scroll map so tile is in center
int SpellMap::ScrollToTile(MapXY& tile, TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	if (!tile.IsSelected())
		return(1);

	// schmutzig position correction
	auto [x0, y0] = scroll->GetScroll();
	auto [tx, ty] = GetSurfPos(tile);
	scroll->SetPos(x0 + (tx - (surf_x_origin + surf_x / 2)), y0 + (ty - (surf_y_origin + surf_y / 2)));

	return(0);
}

// scroll map so unit is visible
int SpellMap::ScrollToUnit(MapUnit* unit, TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	if (!unit)
		unit = GetSelectedUnit();
	if (!unit)
		return(1);
	ScrollToTile(unit->coor, scroll);
	return(0);
}









// ----------------------------------------------------------------------------
// Unit Move Range Stuff
// ----------------------------------------------------------------------------

// Pathfinding and movement preview must use the SAME playable boundary.
// Renderer and camera still display the full map (no invisible companies).
bool SpellMap::IsTacticalMovementTile(MapXY tile, bool enforce_combat_bounds) const
{
    if (tile.x < 0 || tile.y < 0 || tile.x >= x_size || tile.y >= y_size)
        return false;
    // Generated battles seed companies BEFORE SetGameMode(1). Callers can
    // enforce the same retail navigation envelope during initial placement.
    if ((!game_mode && !enforce_combat_bounds) ||
        spellcross_tactical::IsWithinRetailNavigationEnvelope(
            tile.x, tile.y, x_size, y_size, m_retail_nav_padding))
        return true;

    // Scenario-authored staging / extraction / destination squares take
    // precedence, including user-created maps with unusual placements.
    auto explicitSquare = [&](const std::vector<MapXY>& marks) {
        return std::any_of(marks.begin(), marks.end(),
            [&](const MapXY& p) {return p.x == tile.x && p.y == tile.y;});
    };
    return explicitSquare(start) || explicitSquare(escape) ||
           explicitSquare(target);
}

// init move range finder
SpellMap::MoveRange::MoveRange(SpellMap* map)
{
	this->map = map;

	// make default nodes
	AStarNode node_init;
	range_nodes_buffer.assign(map->x_size * map->y_size, node_init);
	// fill with tile addresses
	auto* p_node = &range_nodes_buffer.at(0);
	for (int y = 0; y < map->y_size; y++)
		for (int x = 0; x < map->x_size; x++)
		{
			p_node->pos = MapXY(x, y);
			p_node++;
		}

	// init unit range map
	ap_left.assign(map->x_size * map->y_size, -1);
	fire_left.assign(map->x_size * map->y_size, -1);

	// All control fields must be initialized BEFORE a worker can observe them.
	// The former order started the thread while is_halted/was_halted were uninitialized.
	state = IDLE;
	is_halted = true;
	was_halted = 1;
	thread = new std::thread(&SpellMap::MoveRange::Worker, this);
}

// cleanup move range finder
SpellMap::MoveRange::~MoveRange()
{
	ctrl_lock.lock();
	is_halted = false;
	state = ThreadCtrl::EXIT;
	ctrl_lock.unlock();
	thread->join();
	delete thread;

	/*for(auto & task : pending)
	{
		if(task.unit)
			delete task.unit;
	}*/
}


// halt taks processing (curent task is finished, all others stays halted)
void SpellMap::MoveRange::Halt(bool clear_tasks)
{
	ctrl_lock.lock();
	was_halted++;
	is_halted = true;
	ctrl_lock.unlock();

	// A slow or stuck worker is recorded before the UI keeps waiting for safety.
	const auto start = std::chrono::steady_clock::now();
	bool warned = false;
	while (state == ThreadCtrl::BUSY)
	{
		if (!warned && std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
		{
			spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
				"MoveRange::Halt waiting over 5s for busy worker");
			warned = true;
		}
		std::this_thread::sleep_for(1ms);
	}

	if (clear_tasks)
	{
		//queue_lock.lock();
		ctrl_lock.lock();
		pending.clear();
		ctrl_lock.unlock();
		//queue_lock.unlock();
	}
}

// resume processing after Halt(), optional resume=false will restore previous state before Halt()
void SpellMap::MoveRange::Resume(bool resume)
{
	ctrl_lock.lock();
	if (resume)
	{
		is_halted = false;
		was_halted = 0;
	}
	else
	{
		// Halt() can be nested (e.g. unit deletion while another view task
		// is paused). Do not collapse the nesting counter to a boolean:
		// releasing one layer must not restart the worker prematurely.
		if (was_halted > 0)
			--was_halted;
		is_halted = was_halted > 0;
	}
	ctrl_lock.unlock();
}

// init range calculation
void SpellMap::MoveRange::FindRange(MapUnit* unit)
{
	// terminate current operation
	Halt(true);

    // Do not expose the previous company's movement overlay as if it were
    // computed for the new selection while this task is still pending.
    ResultLock(true);
    completed_range_unit = nullptr;
    ResultLock(false);

	// make new job
	//queue_lock.lock();
	ctrl_lock.lock();
	requested_range_unit = unit;
	pending.emplace_back(unit);
	ctrl_lock.unlock();
	//queue_lock.unlock();

	Resume(false);
}

// wait until worker finishes all pending tasks
void SpellMap::MoveRange::WaitIdle()
{
	int timeout = 5000; // preserve the original bounded caller wait
	while (timeout > 0)
	{
		bool pending_work = false;
		{
			std::lock_guard<std::mutex> guard(ctrl_lock);
			pending_work = state == ThreadCtrl::BUSY || (!is_halted && !pending.empty());
		}
		if (!pending_work)
			break;
		std::this_thread::sleep_for(1ms);
		timeout--;
	}
	if (timeout == 0)
		spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
			"MoveRange::WaitIdle timed out after 5s; movement preview may be stale");
}

// locks/unlocks data related to unit range
void SpellMap::MoveRange::ResultLock(bool state)
{
	if (state)
		result_lock.lock();
	else
		result_lock.unlock();
}

int SpellMap::MoveRange::GetCachedMoveAP(const MapUnit* unit, int mapIndex)
{
    std::lock_guard<std::mutex> guard(result_lock);
    if (completed_range_unit != unit || !HasCachedMoveRangeLocked(unit) ||
        mapIndex < 0 || static_cast<size_t>(mapIndex) >= ap_left.size())
        return -1;
    return ap_left[mapIndex];
}

bool SpellMap::MoveRange::HasCachedMoveRangeLocked(const MapUnit* unit) const
{
    // Never inspect a cache belonging to another unit or computed with its
    // previous action points/position. Render already owns result_lock.
    return unit && completed_range_unit == unit &&
        completed_range_ap == unit->action_points &&
        completed_range_pos.x == unit->coor.x &&
        completed_range_pos.y == unit->coor.y;
}

bool SpellMap::MoveRange::HasCachedMoveRange(const MapUnit* unit)
{
    std::lock_guard<std::mutex> guard(result_lock);
    return HasCachedMoveRangeLocked(unit);
}

bool SpellMap::MoveRange::IsRangePending(const MapUnit* unit)
{
    std::lock_guard<std::mutex> guard(ctrl_lock);
    return unit && !is_halted && requested_range_unit == unit &&
        (state == ThreadCtrl::BUSY || !pending.empty());
}

bool SpellMap::MoveRange::IsPaused() const
{
    return is_halted.load(std::memory_order_acquire);
}


AStarNode::AStarNode()
{
	g_cost = INIT_COST;
	h_cost = INIT_COST;
	f_cost = INIT_COST;
	closed = false;
	pos = { 0,0 };
	parent_pos = { -1,-1 };
}

// find walkable range of unit thread
void SpellMap::MoveRange::Worker()
{
	// clear range filters
	vector<int> unit_ap_left;
	vector<int> unit_fire_left;

	while (true)
	{
		MapUnit* unit = NULL;

		ctrl_lock.lock();
		if (state == ThreadCtrl::EXIT)
		{
			// terminate
			state = IDLE;
			ctrl_lock.unlock();
			break;
		}
		else if (is_halted)
		{
			// go to halt state
			if (pending.empty())
			{
				// go to IDLE if nothing to do
				state = ThreadCtrl::IDLE;
			}
			else
				state = ThreadCtrl::HALTED;
		}
		else if (!pending.empty())
		{
			// take some task
			auto task = pending.front();
			pending.pop_front();
			unit = task.unit;
			state = ThreadCtrl::BUSY;
		}
		else
		{
			// nothing to do: idle
			state = ThreadCtrl::IDLE;
		}
		ctrl_lock.unlock();
		if (!unit)
		{
			// chill out till caller wants to do stuff..
			this_thread::sleep_for(1ms);
			continue;
		}

		// Snapshot the exact movement state used to compute this range. Firing,
		// moving and turn changes can alter AP without switching selected unit.
		const MapXY range_pos = unit->coor;
		const int range_ap = unit->action_points;

		// processed tiles flags
		vector<int> done(map->x_size * map->y_size, false);

		// clear local range filters
		unit_ap_left.assign(map->x_size * map->y_size, -1);
		unit_fire_left.assign(map->x_size * map->y_size, -1);

		// JEDNOTKY.DEF movement cost 0 marks a stationary unit. Never
		// let a zero-cost unit flood-fill the entire board for free.
		if (!unit || !unit->unit || unit->GetWalkAP() <= 0 ||
			!unit->coor.IsSelected() || unit->radar_up || !unit->isActive())
		{
			ResultLock(true);
			ap_left = unit_ap_left;
			fire_left = unit_fire_left;
            completed_range_unit = unit;
			completed_range_pos = range_pos;
			completed_range_ap = range_ap;
			ResultLock(false);
			continue;
		}

		// recoursive tiles search buffer
		vector<int> dirz;
		vector<MapXY> posz;
		dirz.reserve(500);
		posz.reserve(500);

		// initial tile
		dirz.push_back(-1);
		posz.push_back(unit->coor);
		done[map->ConvXY(unit->coor)] = true;

		// recoursively expand move range untill no path is found
		while (true)
		{
			// leave if run no longer needed
			if (state != BUSY)
				break;

			dirz.back()++;
			if (dirz.back() >= 8)
			{
				// this tile is done
				dirz.pop_back();
				posz.pop_back();
				if (dirz.empty())
				{
					// all done: store range data atomically					
					ResultLock(true);
					ap_left = unit_ap_left;
					fire_left = unit_fire_left;
                    completed_range_unit = unit;
			completed_range_pos = range_pos;
			completed_range_ap = range_ap;
					ResultLock(false);
					break;
				}
			}

			// look for next neighbor
			MapXY neig_pos = map->GetNeighborTile8D(posz.back(), dirz.back());
            if (!map->IsTacticalMovementTile(neig_pos))
                continue;

			// skip done tiles
			if (done[map->ConvXY(neig_pos)])
				continue;
			done[map->ConvXY(neig_pos)] = true;

			// skip if unit in path
			auto tile_unit = map->Lunit[map->ConvXY(neig_pos)];
			int no_pasaran = false;
			while (tile_unit)
			{
				if (unit->unit->isAir() && tile_unit->unit->isAir() || !unit->unit->isAir() && !tile_unit->unit->isAir())
				{
					no_pasaran = true;
					break;
				}
				tile_unit = tile_unit->next;
			}
			if (no_pasaran)
				continue;


			// get tile infoz
			Sprite* spr = map->tiles[map->ConvXY(neig_pos)].L1;
			int flag = map->tiles[map->ConvXY(neig_pos)].flags;
			//int class_flags = spr->GetFlags();
			//int slope = spr->GetSlope();

			int is_bridge = (flag == 0x70);
			int is_forest = (flag == 0x90);
			int is_object = flag && !is_bridge && !is_forest; // any obstacle but trees
			int is_obstacle = flag && !is_bridge; // any obstacle
			int is_hoverable = !is_obstacle || (flag == 0x60); // can hover over

			// skip invalid targets to save time
			if (unit->unit->isHover())
			{
				if (!is_hoverable)
					continue;
			}
			else if (!unit->unit->isAir() && !unit->unit->usingTeleportMove())
			{
				if (is_object)
					continue;
				if (is_forest && !unit->unit->isWalk())
					continue;
			}

			// try to get path to target tile
			auto path = FindPath(unit, neig_pos);

			if (path.empty())
				continue;

			// mark tiles accessible			
			if (!unit->unit->usingTeleportMove() || !is_obstacle)
			{
				int ap_left = unit->action_points - path.back().g_cost;
				int fire_count = unit->GetFireCount(ap_left);
				unit_ap_left[map->ConvXY(neig_pos)] = ap_left;
				unit_fire_left[map->ConvXY(neig_pos)] = fire_count;
			}

			// path found and all tests ok: step forward in recursion
			dirz.push_back(-1);
			posz.push_back(neig_pos);
		}
	}
}

// Keep heap priorities immutable. A* may improve a tile's score after it
// has already been inserted, so ordering pointers to mutable nodes violates
// std::push_heap's strict weak ordering requirement in Debug builds.
struct FindUnitPathHeapEntry
{
	AStarNode* node;
	int f_cost;
	int h_cost;
	int g_cost;
};

struct FindUnitPathCompareHeap
{
	bool operator()(const FindUnitPathHeapEntry& a, const FindUnitPathHeapEntry& b) const
	{
		// Min-heap by total estimated cost, with deterministic tie breaks.
		if (a.f_cost != b.f_cost) return a.f_cost > b.f_cost;
		if (a.h_cost != b.h_cost) return a.h_cost > b.h_cost;
		if (a.g_cost != b.g_cost) return a.g_cost > b.g_cost;
		if (a.node->pos.y != b.node->pos.y) return a.node->pos.y > b.node->pos.y;
		return a.node->pos.x > b.node->pos.x;
	}
};

// try to find path for unit to target position
vector<AStarNode> SpellMap::MoveRange::FindPath(MapUnit* unit, MapXY target)
{
	return FindPathInternal(unit, target, unit ? unit->action_points : 0, false);
}

vector<AStarNode> SpellMap::MoveRange::FindPath(MapUnit* unit, MapXY target, int max_ap)
{
	return FindPathInternal(unit, target, max_ap, false);
}

// EN group movement uses the same terrain cost and collision rules as normal
// movement, but the command point may be farther away than this round's AP.
// Find the full route (or the reachable tile closest to the command point) and
// let the group driver stop at the last node affordable this round.
vector<AStarNode> SpellMap::MoveRange::FindPathToward(MapUnit* unit, MapXY target, int max_ap)
{
	return FindPathInternal(unit, target, max_ap, true);
}

vector<AStarNode> SpellMap::MoveRange::FindPathToNeighbor(MapUnit* unit, MapXY target, int max_ap)
{
	return FindPathInternal(unit, target, max_ap, false, spellcross_tactical::kAIGroupApproachRadius);
}

vector<AStarNode> SpellMap::MoveRange::FindSafePathToNeighbor(MapUnit* unit, MapXY target,
    int max_ap, const std::vector<int>& threat)
{
    return FindPathInternal(unit, target, max_ap, false,
        spellcross_tactical::kAIGroupApproachRadius, &threat);
}

// Synchronous, AP-bounded Dijkstra over the same movement graph as A*.
 // Do not touch the asynchronous HUD result or temporarily grant AP.
std::vector<MapXY> SpellMap::MoveRange::FindScoutRange(MapUnit* unit)
{
    std::vector<MapXY> reachable;
    if (unit && unit->action_points > 0)
        FindPathInternal(unit, unit->coor, unit->action_points, false, 0.0, nullptr, &reachable);
    return reachable;
}

vector<AStarNode> SpellMap::MoveRange::FindPathInternal(MapUnit* unit, MapXY target,
	int max_ap, bool return_best, double goal_radius, const std::vector<int>* threat,
    std::vector<MapXY>* reachable)
{
	vector<AStarNode> path;
	if (!unit || !unit->unit || unit->GetWalkAP() <= 0 ||
        !unit->coor.IsSelected() || unit->coor.x >= map->x_size || unit->coor.y >= map->y_size ||
        !map->IsTacticalMovementTile(target))
		return path;

    // Filter the actual search, not just its cheapest result. A longer,
    // unexposed route can exist even if the ordinary route crosses fire.
    // Preserve the recovered zero-exposure rule, including the source.
    if (threat && (threat->size() != map->tiles.size() ||
        !spellcross_tactical::AIThreatTileClear(*threat, map->ConvXY(unit->coor))))
        return path;

	// The HUD movement-range worker and AI may both call FindPath(). Never
	// reuse or mutate the shared node array simultaneously on two threads.
	std::lock_guard<std::mutex> path_guard(path_mutex);

	// local nodes map
	vector<AStarNode>* nodes = &range_nodes;
	nodes->resize(map->x_size * map->y_size);
	memcpy(&nodes->at(0), &range_nodes_buffer[0], map->x_size * map->y_size * sizeof(AStarNode));

	MapXY start_pos = unit->coor;

	vector<FindUnitPathHeapEntry> open_set;
	open_set.reserve(500);

	AStarNode* start_node = &nodes->at(map->ConvXY(start_pos));
	start_node->f_cost = 0;
	start_node->h_cost = 0;
	start_node->g_cost = 0;
	open_set.push_back({ start_node, start_node->f_cost, start_node->h_cost, start_node->g_cost });
	push_heap(open_set.begin(), open_set.end(), FindUnitPathCompareHeap());

	AStarNode* best_node = start_node;
	double best_distance = start_pos.Distance(target);
	int best_cost = 0;

	auto retrace = [&](AStarNode* node) -> vector<AStarNode>
	{
		vector<AStarNode> result;
		if (!node)
			return result;
		result.reserve(30);
		while (true)
		{
			result.push_back(*node);
			if (!node->parent_pos.IsSelected())
				break;
			node = &nodes->at(map->ConvXY(node->parent_pos));
		}
		reverse(result.begin(), result.end());
		return result;
	};

	while (!open_set.empty())
	{
		pop_heap(open_set.begin(), open_set.end(), FindUnitPathCompareHeap());
		const FindUnitPathHeapEntry entry = open_set.back();
		open_set.pop_back();
		AStarNode* current_node = entry.node;

		// An improved route makes older queued copies obsolete. Do not
		// process stale entries or depend on changing a queued priority.
		if (current_node->closed ||
			current_node->f_cost != entry.f_cost ||
			current_node->g_cost != entry.g_cost)
			continue;
		current_node->closed = true;

		if (return_best)
		{
			double distance = current_node->pos.Distance(target);
			if (distance < best_distance || (distance == best_distance && current_node->g_cost < best_cost))
			{
				best_node = current_node;
				best_distance = distance;
				best_cost = current_node->g_cost;
			}
		}

        if (reachable)
        {
            if (current_node != start_node)
                reachable->push_back(current_node->pos);
        }
		else if (current_node->pos == target ||
			(goal_radius > 0.0 && current_node->pos.Distance(target) <= goal_radius))
			return retrace(current_node);

		Sprite* current_spr = map->tiles[map->ConvXY(current_node->pos)].L1;
		int current_slope = current_spr->GetSlope();

		for (int nid = 0; nid < 8; nid++)
		{
			MapXY n_pos = map->GetNeighborTile8D(current_node->pos, nid);
            if (!map->IsTacticalMovementTile(n_pos))
                continue;
			int n_idx = map->ConvXY(n_pos);
            if (threat && !spellcross_tactical::AIThreatTileClear(*threat, n_idx))
                continue;
			AStarNode* neighbor_node = &nodes->at(n_idx);

			if (neighbor_node->closed)
				continue;

			// Original EN group movement still treats other units as ordinary
			// obstacles. Members are moved nearest-to-target first specifically so
			// the front of the group clears space before followers are replanned.
			auto tile_unit = map->Lunit[n_idx];
			bool no_pasaran = false;
			while (tile_unit)
			{
				if (tile_unit != unit &&
					(unit->unit->isAir() == tile_unit->unit->isAir()))
				{
					no_pasaran = true;
					break;
				}
				tile_unit = tile_unit->next;
			}
			if (no_pasaran)
				continue;

			double ap_step_w = (double)unit->GetWalkAP();
			double ap_step = ap_step_w;

			const int flag = map->tiles[n_idx].flags;
			const bool hover = unit->unit->isHover();
			const bool ignores_ground = unit->unit->isAir() || unit->unit->usingTeleportMove();
			if (!spellcross_tactical::IsMovementTerrainPassable(flag, hover, ignores_ground,
				unit->unit->isWalk()))
				continue;

			Sprite* spr = map->tiles[n_idx].L1;
			int class_flags = spr->GetFlags();
			int slope = spr->GetSlope();

			if (hover)
			{
				if (slope != 'A' && current_slope != 'A')
					ap_step = (ap_step_w * 11.0 / 9.0);
			}
			else if (!ignores_ground)
			{
				if (flag == 0x90)
					ap_step = (ap_step_w * 10.0 / 9.0);
				else if (slope != 'A' && current_slope != 'A')
					ap_step = (ap_step_w * 11.0 / 9.0);

				double cost = 1.0;
				if (class_flags & Sprite::IS_DIRT_ROAD)
					cost = 0.9;
				else if (class_flags & Sprite::IS_ROAD)
					cost = 0.75;
				ap_step *= cost;
			}

			int next_g = current_node->g_cost + (int)round(ap_step * current_node->pos.Distance(n_pos));
			// An approach search ranks retreats by AP cost. Its lower bound
			// allows for the fastest road discount and per-step rounding.
			const double heuristic_step = goal_radius > 0.0
				? (std::max)(0.0, ap_step_w * 0.75 - 1.0) : ap_step_w;
			int next_h = reachable ? 0 :
                (int)(heuristic_step * (std::max)(0.0, neighbor_node->pos.Distance(target) - goal_radius));
			int next_f = next_g + next_h;

			if (max_ap >= 0 && next_g > max_ap)
				continue;

			if (neighbor_node->f_cost == AStarNode::INIT_COST || neighbor_node->f_cost > next_f)
			{
				neighbor_node->g_cost = next_g;
				neighbor_node->h_cost = next_h;
				neighbor_node->f_cost = next_f;
				neighbor_node->parent_pos = current_node->pos;
				open_set.push_back({ neighbor_node, next_f, next_h, next_g });
				push_heap(open_set.begin(), open_set.end(), FindUnitPathCompareHeap());
			}
		}
	}

	if (return_best && best_node != start_node)
		return retrace(best_node);
	return path;
}

// set default (idle) filter for map render (used to darken map when GUI window shown)
void SpellMap::SetDefaultRenderFilter(uint8_t* filter)
{
	default_filter = filter;
}
// set priority render filter (overrides all others)
void SpellMap::SetRenderFilter(uint8_t* filter)
{
	render_filter = filter;
}

// get filter pointer or NULL based for the tile
uint8_t* SpellMap::GetUnitRangeFilter(int x, int y)
{
	int mxy = ConvXY(x, y);
	if (render_filter)
		return(render_filter);
	if (viewingUnitMoveRange() && m_render_move_range_current && unit_range->fire_left[mxy] > 0)
		return(terrain->filter.bluepal);
	if (viewingUnitMoveRange() && m_render_move_range_current && unit_range->ap_left[mxy] >= 0)
		return(terrain->filter.dbluepal);
	if (viewingUnitAttackRange() && unit_view->attack_map[mxy] > 0)
		return(terrain->filter.redpal);
	if (viewingUnitMoveRange() || viewingUnitAttackRange())
		return(terrain->filter.darkpal);
	if (!TileIsVisible(x, y))
		return(terrain->filter.darkpal);
	return(default_filter);
}

// set map view mode (none, move range, fire range)
int SpellMap::SetUnitRangeViewMode(int mode)
{
	int old_state = unit_range_view_mode;

	if (mode == UNIT_RANGE_INCREMENT)
	{
        // Original SPACE behaviour: Normal -> Move -> Attack -> Normal.
        // While RMB/M/A is held, update the saved persistent mode instead
        // of losing the SPACE press when the temporary preview is released.
        static_assert(UNIT_RANGE_NONE == 0 && UNIT_RANGE_MOVE == 1 &&
            UNIT_RANGE_ATTACK == 2, "Persistent range mode values");
        int& persistent = unit_range_temp_active
            ? unit_range_temp_saved_mode : unit_range_view_mode;
        persistent = spellcross_tactical::NextPersistentRangeMode(persistent);
        if (unit_range_temp_active)
            unit_range_temp_saved_lock = (persistent != UNIT_RANGE_NONE);
        else
            unit_range_view_mode_lock = (persistent != UNIT_RANGE_NONE);
	}
	else if (!unit_range_view_mode_lock)
	{
		// Mouse temporary movement display may change the mode only when SPACE
		// has not selected a persistent mode.
		unit_range_view_mode = mode;
	}

	// SPACE can enter persistent MOVE mode without a subsequent mouse event.
	// Refresh the selected unit's movement cache on that explicit request.
	if (old_state != unit_range_view_mode && unit_range_view_mode == UNIT_RANGE_MOVE)
		RefreshSelectedMovePreview();

	return(old_state);
}

// Original hotkeys M/A are temporary: while held they override the persistent
// SPACE-selected mode and release restores exactly what was selected before.
int SpellMap::BeginTemporaryUnitRangeViewMode(int mode)
{
	int old_state = unit_range_view_mode;
	if (mode != UNIT_RANGE_MOVE && mode != UNIT_RANGE_ATTACK)
		return(old_state);

	if (!unit_range_temp_active)
	{
		unit_range_temp_saved_mode = unit_range_view_mode;
		unit_range_temp_saved_lock = unit_range_view_mode_lock;
		unit_range_temp_active = 1;
	}

	unit_range_view_mode = mode;
	// RMB and M both request an immediate original movement-range overlay.
	if (mode == UNIT_RANGE_MOVE)
		RefreshSelectedMovePreview();
	return(old_state);
}

int SpellMap::EndTemporaryUnitRangeViewMode()
{
	int old_state = unit_range_view_mode;
	if (unit_range_temp_active)
	{
		unit_range_view_mode = unit_range_temp_saved_mode;
		unit_range_view_mode_lock = unit_range_temp_saved_lock;
		unit_range_temp_active = 0;
        if (old_state != unit_range_view_mode && unit_range_view_mode == UNIT_RANGE_MOVE)
            RefreshSelectedMovePreview();
	}
	return(old_state);
}

bool SpellMap::RefreshSelectedMovePreview()
{
	MapUnit* selected = GetSelectedUnit();
	if (!isGameMode() || !unit_range || !selected || !selected->unit ||
		selected->is_enemy || selected->isDead())
		return false;

	// Normal map mutations pause workers only during the current UI callback.
	// If a worker remains paused on a normal player-facing frame, its queued
	// results can never publish and WaitIdle() silently treats it as idle.
	// Recover on the UI thread, outside map/result locks, and report it so a
	// future unbalanced Halt()/Resume() can be tracked down.
	if (!deployment_mode && !enemy_turn_running && !panic_turn_running &&
		!reaction_fire_active && reaction_fire_queue.empty() && unit_range->IsPaused())
	{
		spellcross_diag::Log(spellcross_diag::Level::Warning, "MOVE",
			"Restoring unexpectedly paused movement worker unit=%d ap=%d",
			selected->id, selected->action_points);
		unit_range->Resume(true);
	}

	const bool invalidated = g_move_range_dirty_for == selected;
	if (invalidated || !unit_range->HasCachedMoveRange(selected))
	{
		// When Tick() is already refreshing this unit, wait for that job rather
		// than cancelling/restarting it on every overlay or cursor request.
		if (invalidated || !unit_range->IsRangePending(selected))
			unit_range->FindRange(selected);
		if (invalidated)
			g_move_range_dirty_for = nullptr;
		unit_range->WaitIdle();
	}
	return unit_range->HasCachedMoveRange(selected);
}

// check if unit can move to target position
int SpellMap::CanUnitMove(MapXY target)
{
	if (isGameMode() && (enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty()))
		return(false);
	if (!target.IsSelected() || target.x >= x_size || target.y >= y_size ||
        !IsTacticalMovementTile(target))
		return(false);
	int npos = ConvXY(target);

	// selected unit
	auto* unit = GetSelectedUnit();
	if (!unit)
		return(false);

    // Keep an accepted attack alive until its impact/cleanup is complete.
    // Moving units can still receive a replacement movement destination.
    if (unit->attack_state != MapUnit::ATTACK_STATE::IDLE ||
        unit->action_state != MapUnit::ACTION_STATE::IDLE)
        return(false);

	// temporary original status effects block movement without consuming AP.
	// This matters for freeze: the DOS routine sets its status bit but does not
	// zero the AP counter, so idle/entrenchment accounting still sees untouched AP.
	if (unit->paralyze_turns > 0 || unit->freeze_turns > 0)
		return(false);

	// runtime created unit cannot move until activated (next turn)
	if (!unit->isActive())
		return(false);

	// deployed radar cannot move
	if (unit->radar_up)
		return(false);

	// The worker also computes range for enemy reactions and panic.  Only
    // trust a completed preview belonging to the CURRENT selected company,
    // with the vector and its owner checked under the same result lock.
    // If this preview is absent/stale, click handling can still verify the
    // route synchronously without changing the interactive cursor semantics.
    if (!unit_range || unit_range->GetCachedMoveAP(unit, npos) < 0)
		return(false);

	// Match the A* pathfinder's layer collision rule exactly. An air and
	// a ground unit may occupy the same tile regardless of their allegiance.
	// Only another unit on the SAME layer blocks this destination.
	auto other = Lunit[npos];
	while (other)
	{
		if (other != unit && other->unit &&
			(unit->unit->isAir() == other->unit->isAir()))
			return(false);
		other = other->next;
	}

	// ok, it seems target tile is available	
	return(true);
}

// move unit (in game mode)
int SpellMap::MoveUnit(MapXY target, bool reserve_one_shot)
{
    if (IsQuickGroupActionRunning()) return 1;
    if (isGameMode() && (enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty()))
        return(1);

    // EN GROUP MODE: the command point can be anywhere on the map.  The
    // original English executable does NOT launch every member in parallel:
    // it sorts the group by distance to the command point, moves one member,
    // then replans the next member against the updated occupancy.
    if (IsGroupMode())
    {
        if (!target.IsSelected())
            return(1);
        const auto* active_units = ActiveGroupUnits();
        if (!active_units || active_units->empty())
            return(1);

        // A fresh click replaces a previous group order.  AP already spent is
        // naturally retained; only the still-pending movement is cancelled.
        if (group_move_active)
            StopGroupMoveCommand(true);

        group_move_active = true;
		group_move_units = *active_units;
        group_move_unit_id = -1;
        group_move_target = target;
        group_move_reserve_one_shot = reserve_one_shot;
        spellcross_diag::Log(spellcross_diag::Level::Info, "PLAYER",
            "Group move requested group=%d to=(%d,%d) reserve_shot=%d",
            active_group, target.x, target.y, static_cast<int>(reserve_one_shot));

        return StartNextGroupMove() ? 0 : 1;
    }


	// selected unit
	auto* unit = GetSelectedUnit();
	if (!unit)
		return(1);

    // A move command must not interrupt a rocket already in flight.
    // Only moving units may be redirected mid-animation.
    if (unit->attack_state != MapUnit::ATTACK_STATE::IDLE ||
        unit->action_state != MapUnit::ACTION_STATE::IDLE)
        return(1);

    // Preview results are asynchronous and may belong to a previous unit
    // (e.g. after a reaction volley). An ACTUAL player command must be
    // validated against the current unit and current terrain/occupancy using
    // the synchronous A* pathfinder, never against stale cached ap_left.
    if (!unit->unit || !unit->isActive() || unit->is_enemy ||
        unit->radar_up || unit->paralyze_turns > 0 || unit->freeze_turns > 0 ||
        unit->GetWalkAP() <= 0 || unit->action_points <= 0 ||
        !target.IsSelected() || !unit->coor.IsSelected() ||
        target == unit->coor || !IsTacticalMovementTile(target) || !unit_range)
        return(1);

    const int targetIndex = ConvXY(target);
    for (auto* occupant = Lunit[targetIndex]; occupant; occupant = occupant->next)
        if (occupant != unit && occupant->unit &&
            occupant->unit->isAir() == unit->unit->isAir())
            return(1);

    // FindPath is synchronous and bounded by the unit's CURRENT action points.
    // Do this BEFORE cancelling an existing move: an unreachable command
    // must never silently stop a currently moving unit.
    auto path = unit_range->FindPath(unit, target);
    if (path.size() < 2 || path.back().pos != target ||
        path.back().g_cost > unit->action_points)
    {
        spellcross_diag::Log(spellcross_diag::Level::Warning, "CONTROL",
            "Move path unavailable id=%d from=(%d,%d) to=(%d,%d) ap=%d "
            "path_nodes=%llu cached_ap=%d input_lock=%s",
            unit->id, unit->coor.x, unit->coor.y, target.x, target.y,
            unit->action_points, static_cast<unsigned long long>(path.size()),
            unit_range->GetCachedMoveAP(unit, targetIndex),
            GetTacticalInputBlockReason());
        return(1);
    }

    const int cachedAP = unit_range->GetCachedMoveAP(unit, targetIndex);
    if (cachedAP < 0)
        spellcross_diag::Log(spellcross_diag::Level::Warning, "CONTROL",
            "Recovered stale MOVE preview id=%d from=(%d,%d) to=(%d,%d) "
            "ap=%d path_ap=%d",
            unit->id, unit->coor.x, unit->coor.y, target.x, target.y,
            unit->action_points, path.back().g_cost);

    spellcross_diag::Log(spellcross_diag::Level::Info, "PLAYER",
        "Company move requested id=%d from=(%d,%d) to=(%d,%d) reserve_shot=%d",
        unit->id, unit->coor.x, unit->coor.y, target.x, target.y,
        static_cast<int>(reserve_one_shot));

    LockMap();
    unit->move_state = MapUnit::MOVE_STATE::IDLE;
    unit->move_nodes.clear();
    for (size_t nid = 1; nid < path.size(); ++nid)
        unit->move_nodes.push_back(path[nid]);

    unit->move_state = MapUnit::MOVE_STATE::TURRET;
    unit->move_step = 0;
    unit->move_presentation_phase = 0;
    unit->ClearDigLevel();
    unit->ResetTurnsCounter();
    ReleaseMap();

    return(0);
}

// get unit action options for cursor position (game mode)
int SpellMap::GetUnitOptions(TScroll* scroll)
{
	if (isGameMode() && (enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty()))
		return(0);

	// default scroller
	if (!scroll)
		scroll = &scroller;

	auto select_pos = GetSelection(scroll);
	int options = 0;

	// EN group mode has only two pointer meanings: toggle a friendly unit, or
	// issue a movement order to a square. It never exposes fire choices.
	if (IsGroupMode())
	{
		if (GetGroupCursorUnit(false, scroll))
			return UNIT_OPT_SELECT;
		return select_pos.IsSelected() ? UNIT_OPT_MOVE : 0;
	}

	// An unexpected lingering worker pause would make *every* company lose its
	// move cursor. Restore the player worker before any pointer hit test.
	if (unit_selection && unit_range && unit_range->IsPaused())
		RefreshSelectedMovePreview();

	// A selection change must invalidate the old movement preview once.
	// Otherwise, the shared worker may have published the range of an AI,
	// panic or reaction unit, hiding the original DOJAZD.CUR boot.
	if (unit_selection && g_move_range_dirty_for == unit_selection)
	{
		unit_range->FindRange(unit_selection);
		g_move_range_dirty_for = nullptr;
		unit_range->WaitIdle();
	}
	// Tick() may already be computing this unit's range. Never cancel
	// and restart the same job on every mouse move; however, do NOT return
	// to the input loop with an in-flight range calculation. That was
	// introduced in the #129 change set after the last known successful
	// v0.9.5 tactical load (9533b6f) and can leave a worker reading map
	// state while tactical load/deployment replaces its unit list.
	else if (unit_selection &&
		!unit_range->HasCachedMoveRange(unit_selection))
	{
		if (!unit_range->IsRangePending(unit_selection))
			unit_range->FindRange(unit_selection);
		unit_range->WaitIdle();
	}
	if (unit_selection && g_attack_map_dirty_for == unit_selection)
	{
		unit_view->CalcAttackRange(unit_selection, true);
		g_attack_map_dirty_for = nullptr;
	}

	// group mode: no firing, movement command always available on selected tile
	if (!IsGroupMode() && unit_selection && CanUnitAttackLand(select_pos))
	{
		options |= UNIT_OPT_LOWER;
	}
	if (!IsGroupMode() && unit_selection && CanUnitAttackAir(select_pos))
	{
		options |= UNIT_OPT_UPPER;
	}
	if (!IsGroupMode() && unit_selection && CanUnitAttackObject(select_pos))
	{
		options |= UNIT_OPT_LOWER;
	}

	if (select_pos.IsSelected())
	{
		// Two friendly occupants represent two distinct SELECT actions.
		// Never collapse a ground+air stack to a single SELECT option,
		// otherwise clicking a stacked square immediately switches layers
		// without showing the original I_TAB choice.
		MapUnit* select_ground = GetSelectableUnit(select_pos, false, true);
		MapUnit* select_air = GetSelectableUnit(select_pos, true, true);
		if (select_ground && select_air)
		{
			options |= UNIT_OPT_SELECT_LOWER | UNIT_OPT_SELECT_UPPER;
		}
		else if ((select_ground && select_ground != unit_selection) ||
			(select_air && select_air != unit_selection))
		{
			options |= UNIT_OPT_SELECT;
		}
	}

	if (IsGroupMode() && select_pos.IsSelected())
	{
		options |= UNIT_OPT_MOVE;
	}
	else if (select_pos.IsSelected() && CanUnitMove(select_pos))
	{
		options |= UNIT_OPT_MOVE;
	}
	return(options);
}




// reset AP of all units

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

int SpellMap::ResetUnitsAP()
{
	for (auto& unit : units)
		unit->ResetAP();
	return(0);
}


bool SpellMap::IsUnitBusy(const MapUnit* unit)
{
    if (!unit)
        return(false);
    return(unit->move_state != MapUnit::MOVE_STATE::IDLE ||
        unit->attack_state != MapUnit::ATTACK_STATE::IDLE ||
        unit->action_state != MapUnit::ACTION_STATE::IDLE);
}

bool SpellMap::StartMove_NoRangeCheck(MapUnit* unit, MapXY target)
{
    if (!unit)
        return(false);

    if (unit->radar_up)
        return(false);
    if (unit->paralyze_turns > 0 || unit->freeze_turns > 0)
        return(false);

    // clear last move
    unit->move_state = MapUnit::MOVE_STATE::IDLE;
    unit->move_nodes.clear();
    unit->move_presentation_phase = 0;

    if (!target.IsSelected())
        return(false);

    // find path (FindPath is synchronous)
    auto path = unit_range->FindPath(unit, target);
    if (path.size() < 2)
        return(false);

    return StartMoveOnPreparedPath(unit, path);
}

// Start exactly the already-validated synchronous route prefix. Re-running
// unrestricted A* here could discard an exposure constraint or change AP cost.
bool SpellMap::StartMoveOnPreparedPath(MapUnit* unit, const std::vector<AStarNode>& path)
{
    if (!unit || unit->radar_up || unit->paralyze_turns > 0 || unit->freeze_turns > 0 ||
        path.size() < 2 || !path.front().pos.IsEqual(unit->coor.x, unit->coor.y) ||
        path.front().g_cost != 0 || path.back().g_cost > unit->action_points)
        return false;

    unit->move_nodes.assign(path.begin() + 1, path.end());
    unit->move_state = MapUnit::MOVE_STATE::TURRET;
    unit->move_step = 0;
    unit->move_presentation_phase = 0;
    unit->ClearDigLevel();
    unit->ResetTurnsCounter();
    return true;
}

bool SpellMap::StartAttack_NoHUD(MapUnit* attacker, MapUnit* target)
{
    // Never overwrite an unfinished shot (especially MLRS projectile flight).
    // A new order may start only after the previous attack has resolved.
    if (!attacker || !target || !attacker->unit || !target->unit ||
        attacker->isDead() || target->isDead() || attacker->is_enemy == target->is_enemy ||
        !IsTacticalMovementTile(attacker->coor) || !IsTacticalMovementTile(target->coor) ||
        IsUnitBusy(attacker) || !CanUnitFireFromTerrain(attacker))
        return(false);

    // has some attacks left?
    if (!attacker->GetFireCount())
        return(false);

    // allowed attack target?
    if (!attacker->unit->canAttack(target->unit))
        return(false);

    // Defensive guard for AI/reaction attacks: the caller normally verifies
    // attack_map, but stale async state must not let a melee unit strike
    // farther than one neighboring tile. The isometric 8-neighbor grid has
    // MapXY::Distance() up to sqrt(2) for adjacent tiles.
    if (attacker->GetFireRange() <= 1 &&
        attacker->coor.Distance(target->coor) > 1.5)
        return(false);

	// indirect fire: minimum range (>= 3 hexes) for ground targets
	if (attacker->unit && attacker->unit->isIndirectFire() && target->unit && target->unit->isLand())
	{
		if (attacker->coor.Distance(target->coor) <= 2)
			return(false);
	}
    // Kamikaze FIRE maps only allow a unit directly below the attacker.
    if (attacker->unit->isActionKamikaze() &&
        !attacker->coor.IsEqual(target->coor.x, target->coor.y))
        return false;

    RecordEnemyIncomingAttack(attacker, target);
	attacker->attack_target = NULL;
	attacker->attack_target_obj.Clear();

	attacker->attack_target = target;

	// Temporarily reveal an enemy attacker so the player can see the shot.
	// This also applies to enemy defensive fire during the player's phase.
	if (attacker->is_enemy && attacker->is_visible < 2)
	{
		attacker->attack_contact_restore = attacker->is_visible;
		attacker->is_visible = 2;
		attacker->was_moved = true; // force render refresh
	}

    // Player and scheduler must start the same special action, not turn
    // a diving one-shot unit into a conventional repeatable gun.
    if (attacker->unit->isActionKamikaze())
    {
        StartKamikazeAttack(attacker, target);
        return true;
    }

	int frame_stop = 0;
    FSU_resource* fsu_anim = attacker->GetShotAnim(target, &frame_stop);
    attacker->in_animation = fsu_anim;
    attacker->frame = 0;
    attacker->frame_stop = frame_stop;
    attacker->attack_state = MapUnit::ATTACK_STATE::DIR;

    attacker->ResetTurnsCounter();
    return(true);
}

// DOS helper used by morale shock routines: approximately 75..125% of base.
// This mirrors the original integer helper (3/4 base + random over twice the remainder).
static int _dos_morale_jitter(int base)
{
	if (base <= 0) return 0;
	const int low = (3 * base) / 4;
	const int span = 2 * (base - low);
	return low + (span > 0 ? (std::rand() % span) : 0);
}

static int _morale_rank(const MapUnit* unit)
{
	return unit ? (std::clamp)(unit->experience_level - 1, 0, 11) : 0;
}

// Retail EN SPELCROS.EXE: cases 6 (0x2c888), 11 (0x2cbc7), 14
// (0x2d0b5) skip targets with unit class bit 0x04 (flight movement).
static bool _morale_special_target_allowed(int act, const MapUnit* target)
{
    if (!target || !target->unit) return false;
    const bool skips_flying = act == SpellUnitRec::SPEC_ACT_LOWER_MORALE ||
        act == SpellUnitRec::SPEC_ACT_FREEZE || act == SpellUnitRec::SPEC_ACT_BREORN_SCREAM;
    return !skips_flying || (target->unit->utype & 0x04) == 0;
}

// Predator (retail action 13) shares the area-action animation lifecycle,
// but uses a separate damage formula and target selector.
static bool _predator_blast_target(MapUnit* caster, MapUnit* target)
{
	if (!caster || !caster->unit || !target || target == caster || !target->unit || target->isDead())
		return false;
	return spellcross_tactical::predator_blast::Eligible(target->unit->utype,
		caster->is_enemy != target->is_enemy, target->is_active != 0,
		caster->unit->type_id == target->unit->type_id,
		caster->coor.Distance(target->coor), caster->unit->action_params[0]);
}

bool SpellMap::StartMoraleSpecialAction(MapUnit* caster)
{
	if (!caster || !caster->unit || !caster->CanSpecAction())
		return false;

	const int act = caster->unit->action_id;
	if (act != SpellUnitRec::SPEC_ACT_LOWER_MORALE &&
		act != SpellUnitRec::SPEC_ACT_PARALYZE &&
		act != SpellUnitRec::SPEC_ACT_FREEZE &&
		act != SpellUnitRec::SPEC_ACT_DRAGON_FEAR &&
		act != SpellUnitRec::SPEC_ACT_AUTODESTRUCT &&
		act != SpellUnitRec::SPEC_ACT_BREORN_SCREAM)
		return false;

	caster->action_points = (std::max)(0, caster->action_points - caster->unit->action_ap);
	caster->ResetTurnsCounter();
	caster->PlayAction();
	caster->in_animation = caster->unit->gr_action;
	if (act == SpellUnitRec::SPEC_ACT_AUTODESTRUCT && caster->in_animation && caster->unit->gr_base)
		caster->azimuth = caster->in_animation->GetAnimAzim(caster->unit->gr_base->GetStaticAngle(caster->azimuth));
	caster->frame = 0;
	caster->frame_stop = (std::max)(0, caster->unit->action_fsu_frames);
	caster->action_step = 0;
	caster->action_state = MapUnit::ACTION_STATE::SPECIAL_MORALE;
	caster->was_moved = true;
	return true;
}

void SpellMap::ApplyMoraleSpecialAction(MapUnit* caster)
{
	if (!caster || !caster->unit)
		return;

	const int act = caster->unit->action_id;
	if (act == SpellUnitRec::SPEC_ACT_AUTODESTRUCT)
	{
		for (auto* target : units)
		{
			if (!_predator_blast_target(caster, target))
				continue;

			const int attack = spellcross_tactical::predator_blast::Attack(target->unit->utype, caster->unit->action_params[1],
				caster->unit->action_params[2]);
			if (attack <= 0) continue;
			const int defence = target->GetDefence() + 5 * (std::max)(0, target->dig_level);
			const auto difficulty = GetGameDifficulty();
			const bool favored = (difficulty == GameDifficulty::HARD && caster->is_enemy) ||
				(difficulty == GameDifficulty::EASY && !caster->is_enemy);
			const bool penalized = (difficulty == GameDifficulty::HARD && !caster->is_enemy) ||
				(difficulty == GameDifficulty::EASY && caster->is_enemy);
			const int chance_bonus = favored ? std::rand() % 16 : 0;
			if (std::rand() % 100 > spellcross_tactical::predator_blast::HitChance(attack, defence, chance_bonus))
				continue;
			const int attack_roll = std::rand() % 6;
			const int defence_roll = std::rand() % 6;
			const int effect_bonus = favored ? std::rand() % 6 : penalized ? -(std::rand() % 6) : 0;
			const int effect = spellcross_tactical::predator_blast::Lethality(attack, defence, attack_roll, defence_roll, effect_bonus);
			const auto damage = spellcross_tactical::predator_blast::Apply(target->man, target->unit->cnt, target->damage_remainder,
				effect, target->unit->die_action_params[2] != 0);
			target->man = damage.active;
			target->damage_remainder = damage.remainder;
			if (target->isDead())
			{
				target->wounded = 0;
				if (target->unit->sound_die) target->PlayDie();
			}
			else if (target->unit->sound_hit)
				target->PlayBeingHit();
		}
		// Defer removal to the normal cleanup pass: mission objectives, losses,
		// commander notifications and references all need the same death path.
		caster->man = 0;
		caster->wounded = 0;
		caster->damage_remainder = 0;
		caster->was_moved = true;
		if (caster->unit->sound_die) caster->PlayDie();
		unit_selection_mod = true;
		InvalidateHUDbuttons();
		return;
	}
	const int radius = (std::max)(1, caster->unit->action_params[0]);
	const int base_drop = (std::max)(0, caster->unit->action_params[1]);
	const int resistance_step = (std::max)(0, caster->unit->action_params[2]);

	for (auto* target : units)
	{
		if (!_morale_special_target_allowed(act, target) || target == caster || target->isDead() || target->is_enemy == caster->is_enemy)
			continue;
		if (caster->coor.Distance(target->coor) > radius)
			continue;

		// Original special-effect resistance: experience rank reduces the 90%
		// base chance, but every target always retains at least a 10% chance.
		const int chance = (std::max)(10, 90 - _morale_rank(target) * resistance_step);
		if ((std::rand() % 100) >= chance)
			continue;

		// Action 14 (Breorn) is not a morale debuff at all.  The original
		// dispatcher (SPELCROS.EXE switch case 14) performs the same
		// experience-based resistance roll and kills the affected company outright.
		if (act == SpellUnitRec::SPEC_ACT_BREORN_SCREAM)
		{
			target->man = 0;
			target->wounded = 0;
			target->damage_remainder = 0;
			target->was_moved = true;
			continue;
		}

		if (base_drop > 0)
			target->UpdateModale(-(double)_dos_morale_jitter(base_drop));

		// Exact DOS switch mapping recovered from SPELCROS.EXE:
		//  9 Harpy      -> morale loss + paralysis (+0x0A bit 0x20), AP=0
		// 11 Death Rider-> morale loss + freeze    (+0x0B bit 0x08)
		// 12 Dragon     -> morale loss + BOTH flags, AP=0
		if (act == SpellUnitRec::SPEC_ACT_PARALYZE || act == SpellUnitRec::SPEC_ACT_DRAGON_FEAR)
		{
			target->paralyze_turns = (std::max)(target->paralyze_turns, 1);
			target->action_points = 0;
		}
		if (act == SpellUnitRec::SPEC_ACT_FREEZE || act == SpellUnitRec::SPEC_ACT_DRAGON_FEAR)
			target->freeze_turns = (std::max)(target->freeze_turns, 1);
	}

	unit_selection_mod = true;
	InvalidateHUDbuttons();
}

bool SpellMap::TryEnemyMoraleSpecialAction(MapUnit* caster)
{
	if (!caster || !caster->unit || !caster->is_enemy || !caster->CanSpecAction())
		return false;

	const int act = caster->unit->action_id;
	if (act != SpellUnitRec::SPEC_ACT_LOWER_MORALE &&
		act != SpellUnitRec::SPEC_ACT_PARALYZE &&
		act != SpellUnitRec::SPEC_ACT_FREEZE &&
		act != SpellUnitRec::SPEC_ACT_DRAGON_FEAR &&
		act != SpellUnitRec::SPEC_ACT_AUTODESTRUCT &&
		act != SpellUnitRec::SPEC_ACT_BREORN_SCREAM)
		return false;

	const int radius = (std::max)(1, caster->unit->action_params[0]);
	for (auto* target : units)
	{
		if (act == SpellUnitRec::SPEC_ACT_AUTODESTRUCT)
		{
			if (_predator_blast_target(caster, target))
				return StartMoraleSpecialAction(caster);
			continue;
		}
		if (!_morale_special_target_allowed(act, target) || target->is_enemy || target->isDead()) continue;
		if (caster->coor.Distance(target->coor) <= radius)
			return StartMoraleSpecialAction(caster);
	}
	return false;
}

static bool _ptr_in_units_list(const std::vector<MapUnit*>& list, const MapUnit* ptr)
{
	if (!ptr) return false;
	for (auto* u : list) if (u == ptr) return true;
	return false;
}


static MapUnitType _normalize_enemy_behavior(const MapUnit* unit)
{
    if (!unit)
        return MapUnitType::NormalUnit;
    if (unit->behave == MapUnitType::PatrolUnit ||
        unit->behave == MapUnitType::WaitForContact ||
        unit->behave == MapUnitType::ToughDefence ||
        unit->behave == MapUnitType::NormalUnit)
        return unit->behave;
    return MapUnitType::NormalUnit;
}

void SpellMap::SetGroupOrder(AITacticalGroup& group, AIGroupOrder order, int target_unit_id, int target_group_id, int target_point_index)
{
    // This is an explicit new order/assignment. A representative-only
    // change uses SetAllianceRepresentative, which keeps the cohort.
    group.alliance_target_members.clear();
    group.order = order;
    group.target_unit_id = target_unit_id;
    group.target_group_id = target_group_id;
    group.target_point_index = target_point_index;
    group.target_pos.Clear();
    group.phase_scout_checked = false;
    group.phase_waypoints_prepared = false;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    group.phase_waypoint_objective.Clear();
    if (spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(order)) &&
        target_unit_id >= 0)
        ReconcileAllianceTarget(group, BuildAllianceClusters());
}

SpellMap::AITacticalGroup* SpellMap::FindEnemyAIGroupForUnit(const MapUnit* unit)
{
    if (!unit)
        return nullptr;
    for (auto& group : enemy_ai_groups)
        if (std::find(group.unit_ids.begin(), group.unit_ids.end(), unit->id) != group.unit_ids.end())
            return &group;
    return nullptr;
}

SpellMap::AITacticalGroup* SpellMap::FindEnemyAIGroupById(int id)
{
    for (auto& group : enemy_ai_groups)
        if (group.id == id)
            return &group;
    return nullptr;
}

MapXY SpellMap::GetAIGroupCenter(const AITacticalGroup& group) const
{
    long sx = 0, sy = 0, n = 0;
    for (int uid : group.unit_ids)
    {
        for (auto* u : units)
        {
            if (!u || u->id != uid || u->isDead())
                continue;
            sx += u->coor.x;
            sy += u->coor.y;
            ++n;
            break;
        }
    }
    if (!n)
        return MapXY();
    return MapXY((int)(sx / n), (int)(sy / n));
}

MapXY SpellMap::GetAIGroupLeaderPosition(const AITacticalGroup& group)
{
    MapUnit* leader = GetUnit(group.leader_unit_id);
    return leader && leader->unit && leader->is_enemy && !leader->isDead()
        ? leader->coor : MapXY();
}

MapXY SpellMap::GetAllianceClusterCenter(const std::vector<MapUnit*>& cluster) const
{
    if (cluster.empty())
        return MapXY();
    long sx = 0, sy = 0, n = 0;
    for (auto* u : cluster)
    {
        if (!u || u->is_enemy || u->isDead())
            continue;
        sx += u->coor.x;
        sy += u->coor.y;
        ++n;
    }
    return n ? MapXY((int)(sx / n), (int)(sy / n)) : MapXY();
}

std::vector<std::vector<MapUnit*>> SpellMap::BuildAllianceClusters() const
{
    std::vector<MapUnit*> alive;
    for (auto* u : units)
        if (u && !u->is_enemy && !u->isDead() && u->unit && IsTacticalMovementTile(u->coor))
            alive.push_back(u);

    std::vector<std::vector<MapUnit*>> clusters;
    std::vector<uint8_t> used(alive.size(), 0);
    for (size_t seed = 0; seed < alive.size(); ++seed)
    {
        if (used[seed])
            continue;
        used[seed] = 1;
        std::vector<size_t> queue{ seed };
        std::vector<MapUnit*> cluster;
        for (size_t qi = 0; qi < queue.size(); ++qi)
        {
            size_t i = queue[qi];
            cluster.push_back(alive[i]);
            for (size_t j = 0; j < alive.size(); ++j)
            {
                if (used[j])
                    continue;
                if (alive[i]->coor.Distance(alive[j]->coor) < 6.0)
                {
                    used[j] = 1;
                    queue.push_back(j);
                }
            }
        }
        clusters.push_back(std::move(cluster));
    }
    return clusters;
}

// A replacement representative is not a new order.
void SpellMap::SetAllianceRepresentative(AITacticalGroup& group, int target_id)
{
    if (group.target_unit_id == target_id)
        return;
    group.target_unit_id = target_id;
    group.phase_waypoints_prepared = false;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    group.phase_waypoint_objective.Clear();
}

bool SpellMap::ReconcileAllianceTarget(AITacticalGroup& group,
    const std::vector<std::vector<MapUnit*>>& clusters)
{
    if (!spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(group.order)))
        return false;
    std::vector<std::vector<int>> ids;
    ids.reserve(clusters.size());
    for (const auto& cluster : clusters)
    {
        ids.emplace_back();
        for (auto* u : cluster)
            ids.back().push_back(u->id);
    }
    const int matched = spellcross_tactical::AISelectAllianceTargetCluster(
        group.alliance_target_members, group.target_unit_id, ids);
    if (matched < 0)
        return false;
    const auto index = static_cast<std::size_t>(matched);
    group.alliance_target_members = std::move(ids[index]);
    if (spellcross_tactical::AIContainsAllianceMember(group.alliance_target_members, group.target_unit_id))
        return true;
    MapUnit* representative = nullptr;
    int strongest = INT_MIN;
    for (auto* u : clusters[index])
    {
        const int power = spellcross_tactical::AICompanyPower(
            u->GetAttack(MapUnit::TARGET_TYPE::LIGHT), u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
            u->GetAttack(MapUnit::TARGET_TYPE::AIR));
        if (!representative || power > strongest || (power == strongest && u->id < representative->id))
        {
            representative = u;
            strongest = power;
        }
    }
    if (!representative)
        return false;
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Group %d retains Alliance cohort (%llu companies), representative %d -> %d",
        group.id, static_cast<unsigned long long>(group.alliance_target_members.size()),
        group.target_unit_id, representative->id);
    SetAllianceRepresentative(group, representative->id);
    return true;
}

MapUnit* SpellMap::SelectAllianceMovementTarget(MapUnit* enemy, const AITacticalGroup& group)
{
    auto eligible = [&](MapUnit* target) {
        return enemy && enemy->unit && target && !target->is_enemy && !target->isDead() &&
            target->unit && IsTacticalMovementTile(target->coor) && enemy->unit->canAttack(target->unit);
    };
    auto* preferred = GetUnit(group.target_unit_id);
    if (eligible(preferred))
        return preferred;
    MapUnit* best = nullptr;
    double best_distance = 1e30;
    for (int id : group.alliance_target_members)
    {
        auto* candidate = GetUnit(id);
        if (!eligible(candidate))
            continue;
        const double distance = enemy->coor.Distance(AIAlliancePlanningPosition(candidate));
        if (!best || distance < best_distance || (distance == best_distance && id < best->id))
        {
            best = candidate;
            best_distance = distance;
        }
    }
    return best;
}

bool SpellMap::CanFormInitialEnemyAIGroup(MapUnit* a, MapUnit* b, MapUnitType behavior)
{
    if (a->coor.Distance(b->coor) >= spellcross_tactical::kAIInitialGroupDistanceLimit)
        return false;

    // Only change fresh normal mobile ground groups. Fixed DEF behavior,
    // immobile companies, and air/teleport group policies stay as before.
    auto mobile_ground = [](MapUnit* u) {
        return u->unit && !u->unit->isAir() && !u->unit->isFly() &&
            !u->unit->usingTeleportMove() && u->GetWalkAP() > 0;
    };
    if (behavior != MapUnitType::NormalUnit || !mobile_ground(a) || !mobile_ground(b))
        return true;
    if (!IsTacticalMovementTile(a->coor) || !IsTacticalMovementTile(b->coor))
        return false;

    // DOS checks a route under six steps (EN file 0xc67e7..0xc6904).
    // Reloaded approximation: require terrain both companies can cross,
    // ignoring transient unit occupancy so a column in a gap can form up.
    const bool a_hover = a->unit->isHover(), a_walk = a->unit->isWalk();
    const bool b_hover = b->unit->isHover(), b_walk = b->unit->isWalk();
    return spellcross_tactical::HasShortAIGroupRoute(a->coor, b->coor,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
        [&](MapXY pos) {
            if (!IsTacticalMovementTile(pos))
                return false;
            const int flag = tiles[ConvXY(pos)].flags;
            return spellcross_tactical::IsMovementTerrainPassable(flag, a_hover, false, a_walk) &&
                spellcross_tactical::IsMovementTerrainPassable(flag, b_hover, false, b_walk);
        });
}

void SpellMap::BuildEnemyAIGroups()
{
    enemy_ai_groups.clear();
    next_enemy_ai_group_id = 1;

    std::vector<MapUnit*> alive;
    for (auto* u : units)
        if (u && u->is_enemy && !u->isDead())
            alive.push_back(u);

    std::vector<uint8_t> used(alive.size(), 0);
    for (size_t seed = 0; seed < alive.size(); ++seed)
    {
        if (used[seed])
            continue;

        const MapUnitType behavior = _normalize_enemy_behavior(alive[seed]);
        AITacticalGroup group;
        group.id = next_enemy_ai_group_id++;
        group.behavior = behavior;

        // Original startup mapping recovered from SPELCROS.EXE.
        if (behavior == MapUnitType::WaitForContact)
            group.order = AIGroupOrder::WAIT_CONTACT;
        else if (behavior == MapUnitType::ToughDefence)
            group.order = AIGroupOrder::SUICIDE_DEFENCE;
        else if (behavior == MapUnitType::PatrolUnit)
            group.order = AIGroupOrder::SCOUT;
        else
            group.order = AIGroupOrder::NONE;

        used[seed] = 1;
        std::vector<size_t> queue{ seed };
        for (size_t qi = 0; qi < queue.size(); ++qi)
        {
            size_t i = queue[qi];
            group.unit_ids.push_back(alive[i]->id);
            for (size_t j = 0; j < alive.size(); ++j)
            {
                if (used[j] || _normalize_enemy_behavior(alive[j]) != behavior)
                    continue;
                if (CanFormInitialEnemyAIGroup(alive[i], alive[j], behavior))
                {
                    used[j] = 1;
                    queue.push_back(j);
                }
            }
        }
        enemy_ai_groups.push_back(std::move(group));
    }

    enemy_ai_groups_initialized = true;
    RefreshEnemyAIGroupStats();
}

void SpellMap::PruneEnemyAIGroups()
{
    std::vector<int> alive_ids;
    alive_ids.reserve(units.size());
    for (auto* u : units)
        if (u && u->is_enemy && !u->isDead())
            alive_ids.push_back(u->id);

    for (auto& group : enemy_ai_groups)
    {
        group.unit_ids.erase(std::remove_if(group.unit_ids.begin(), group.unit_ids.end(), [&](int uid)
        {
            return std::find(alive_ids.begin(), alive_ids.end(), uid) == alive_ids.end();
        }), group.unit_ids.end());
    }
    enemy_ai_groups.erase(std::remove_if(enemy_ai_groups.begin(), enemy_ai_groups.end(), [](const AITacticalGroup& g)
    {
        return g.unit_ids.empty();
    }), enemy_ai_groups.end());
}

void SpellMap::AttachUnassignedEnemyUnits()
{
    for (auto* unit : units)
    {
        if (!unit || !unit->is_enemy || unit->isDead() || FindEnemyAIGroupForUnit(unit))
            continue;

        MapUnitType behavior = _normalize_enemy_behavior(unit);
        AITacticalGroup* best = nullptr;
        double best_dist = 6.0;
        for (auto& group : enemy_ai_groups)
        {
            if (group.behavior != behavior)
                continue;
            for (int uid : group.unit_ids)
            {
                MapUnit* mate = GetUnit(uid);
                if (!mate || mate->isDead())
                    continue;
                double d = unit->coor.Distance(mate->coor);
                // Reuse startup connectivity for newly spawned companies:
                // a Reloaded consistency fix, not proven DOS attachment parity.
                if (d < best_dist && CanFormInitialEnemyAIGroup(unit, mate, behavior))
                {
                    best_dist = d;
                    best = &group;
                }
            }
        }

        if (best)
        {
            best->unit_ids.push_back(unit->id);
            continue;
        }

        AITacticalGroup group;
        group.id = next_enemy_ai_group_id++;
        group.behavior = behavior;
        group.unit_ids.push_back(unit->id);
        if (behavior == MapUnitType::WaitForContact) group.order = AIGroupOrder::WAIT_CONTACT;
        else if (behavior == MapUnitType::ToughDefence) group.order = AIGroupOrder::SUICIDE_DEFENCE;
        else if (behavior == MapUnitType::PatrolUnit) group.order = AIGroupOrder::SCOUT;
        enemy_ai_groups.push_back(std::move(group));
    }
}

void SpellMap::EnsureEnemyAIGroups()
{
    if (!enemy_ai_groups_initialized)
        BuildEnemyAIGroups();
    else
    {
        PruneEnemyAIGroups();
        AttachUnassignedEnemyUnits();
        RefreshEnemyAIGroupStats();
    }
}

void SpellMap::RefreshEnemyAIGroupStats()
{
    for (auto& group : enemy_ai_groups)
        RefreshEnemyAIGroupStats(group);
}

void SpellMap::RefreshEnemyAIGroupStats(AITacticalGroup& group)
{
    const int previous_leader = group.leader_unit_id;
    const int previous_speed = group.speed;
    int strongest_score = INT_MIN;
    int leader_score = INT_MAX;
    group.strongest_unit_id = -1;
    group.leader_unit_id = -1;
    group.strength = 0;
    group.speed = INT_MAX;

    for (int uid : group.unit_ids)
    {
        MapUnit* u = GetUnit(uid);
        if (!u || !u->is_enemy || u->isDead() || !u->unit)
            continue;

        // DOS 0xc73a5..0xc73ce and 0xc74ee: the separate group
        // power statistic sums light + 2*armour + 2*air attack.
        const int score = spellcross_tactical::AICompanyPower(
            u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
            u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
            u->GetAttack(MapUnit::TARGET_TYPE::AIR));
        group.strength += score;
        group.speed = (std::min)(group.speed,
            spellcross_tactical::AIBaseTilesPerTurn(u->GetMaxAP(), u->GetWalkAP()));
        if (score > strongest_score)
        {
            strongest_score = score;
            group.strongest_unit_id = u->id;
        }
        const int lscore = spellcross_tactical::AIGroupLeaderPriority(u->unit->utype);
        if (lscore < leader_score)
        {
            leader_score = lscore;
            group.leader_unit_id = u->id;
        }
    }
    if (group.speed == INT_MAX)
        group.speed = 0;
    // Casualties may remove the route owner or the slowest company.
    // Keep the persistent order/target; only invalidate derived references.
    if (previous_leader != group.leader_unit_id || previous_speed != group.speed)
    {
        group.phase_scout_checked = false;
        group.phase_waypoints_prepared = false;
        group.phase_leader_goal.Clear();
        group.phase_follower_goal.Clear();
        group.phase_waypoint_objective.Clear();
    }
}

const spellcross_tactical::AIContactMemory* SpellMap::FindAIAllianceContact(int id) const
{
    for (const auto& entry : ai_alliance_contacts)
        if (entry.unit_id == id)
            return &entry.memory;
    return nullptr;
}

void SpellMap::ObserveAIAllianceContact(const MapUnit* target, bool direct_sight)
{
    if (!target || target->is_enemy || target->isDead() || !target->unit ||
        !IsTacticalMovementTile(target->coor))
        return;
    for (auto& entry : ai_alliance_contacts)
        if (entry.unit_id == target->id)
        {
            entry.memory.Observe(target->coor, direct_sight);
            return;
        }
    AIAllianceContact entry;
    entry.unit_id = target->id;
    entry.memory.Observe(target->coor, direct_sight);
    ai_alliance_contacts.push_back(entry);
}

void SpellMap::ObserveAIContactsFrom(MapUnit* observer)
{
    if (!unit_view || !observer || !observer->is_enemy || observer->isDead() ||
        !observer->unit || !IsTacticalMovementTile(observer->coor))
        return;
    for (auto* target : units)
        if (target && !target->is_enemy && !target->isDead() && target->unit &&
            IsTacticalMovementTile(target->coor) &&
            unit_view->HasDirectSight(observer, target->coor))
            ObserveAIAllianceContact(target);
}

void SpellMap::RefreshAIAllianceContacts()
{
    // Age exactly once per enemy phase, then refresh visible companies.
    // The exact DOS cadence is not yet established; never age by render tick.
    for (auto& entry : ai_alliance_contacts)
        entry.memory.Age();
    ai_alliance_contacts.erase(std::remove_if(ai_alliance_contacts.begin(),
        ai_alliance_contacts.end(), [&](const AIAllianceContact& entry) {
            const auto* target = GetUnit(entry.unit_id);
            return !target || target->is_enemy || target->isDead() || !entry.memory.HasPosition();
        }), ai_alliance_contacts.end());
    if (!unit_view)
        return;

    // One side-wide pass, with early exit after the first real observer.
    for (auto* target : units)
    {
        if (!target || target->is_enemy || target->isDead() || !target->unit ||
            !IsTacticalMovementTile(target->coor))
            continue;
        for (auto* observer : units)
            if (observer && observer->is_enemy && !observer->isDead() && observer->unit &&
                IsTacticalMovementTile(observer->coor) &&
                unit_view->HasDirectSight(observer, target->coor))
            {
                ObserveAIAllianceContact(target);
                break;
            }
    }
}

bool SpellMap::AIAllianceRecentlyKnown(int id) const
{
    const auto* memory = FindAIAllianceContact(id);
    return memory && memory->Known();
}

MapXY SpellMap::AIAlliancePlanningPosition(const MapUnit* target) const
{
    if (!target || target->is_enemy || target->isDead())
        return MapXY();
    const auto* memory = FindAIAllianceContact(target->id);
    if (memory && memory->HasPosition() && IsTacticalMovementTile(memory->last_position))
        return memory->last_position;
    // Keep the original-evidenced strategic fallback for unknown groups.
    // This is not a new general fog-of-war restriction on the Other Side.
    return target->coor;
}

bool SpellMap::GroupHasDirectContact(AITacticalGroup& group, MapUnit** nearest_target)
{
    MapUnit* nearest = nullptr;
    double nearest_dist = 1e30;
    for (int uid : group.unit_ids)
    {
        MapUnit* observer = GetUnit(uid);
        if (!observer || observer->isDead())
            continue;
        for (auto* target : units)
        {
            if (!target || target->is_enemy || target->isDead())
                continue;
            if (!unit_view->HasDirectSight(observer, target->coor))
                continue;
            double d = observer->coor.Distance(target->coor);
            if (d < nearest_dist)
            {
                nearest_dist = d;
                nearest = target;
            }
        }
    }
    if (nearest)
    {
        group.contacted = true;
        ObserveAIAllianceContact(nearest);
    }
    if (nearest_target)
        *nearest_target = nearest;
    return nearest != nullptr;
}

MapUnit* SpellMap::FindNearestPlayerUnit(MapXY from, bool require_contact, const AITacticalGroup* observer_group)
{
    MapUnit* best = nullptr;
    double best_dist = 1e30;
    for (auto* target : units)
    {
        if (!target || target->is_enemy || target->isDead())
            continue;
        if (require_contact)
        {
            bool seen = false;
            if (observer_group)
            {
                for (int uid : observer_group->unit_ids)
                {
                    MapUnit* observer = GetUnit(uid);
                    if (observer && !observer->isDead() && unit_view->HasDirectSight(observer, target->coor))
                    {
                        seen = true;
                        break;
                    }
                }
            }
            if (!seen)
                continue;
        }
        double d = from.Distance(target->coor);
        if (d < best_dist)
        {
            best_dist = d;
            best = target;
        }
    }
    return best;
}

double SpellMap::EstimateAIGroupStrengthRatio(const AITacticalGroup& attackers, const std::vector<MapUnit*>& defenders) const
{
    int own_effect = 0;
    int enemy_effect = 0;
    size_t own_count = 0;
    size_t enemy_count = 0;
    for (auto* d : defenders)
        if (d && !d->is_enemy && !d->isDead() && d->unit)
            ++enemy_count;

    for (int uid : attackers.unit_ids)
    {
        MapUnit* a = nullptr;
        for (auto* u : units) if (u && u->id == uid) { a = u; break; }
        if (!a || !a->is_enemy || a->isDead() || !a->unit)
            continue;
        ++own_count;

        for (auto* d : defenders)
        {
            if (!d || d->is_enemy || d->isDead() || !d->unit)
                continue;

            // EN DOS 0xcb843..0xcb969: integer matchup estimates, only
            // Alliance's contribution is reduced by the strength fraction.
            // These are deterministic planning scores, not actual combat.
            const float health = spellcross_tactical::AIAllianceCompanyFraction(
                d->man, d->unit->GetHP(), d->damage_remainder);
            const int alliance_score = spellcross_tactical::AIGroupPairScore(
                d->GetAttack(a), a->GetDefence(),
                d->unit->hasFireAttack() && a->unit->isFireSensitive());
            enemy_effect += spellcross_tactical::AIAlliancePairContribution(alliance_score, health);

            int os_score = spellcross_tactical::AIGroupPairScore(
                a->GetAttack(d), d->GetDefence(),
                a->unit->hasFireAttack() && d->unit->isFireSensitive());
            // DOS 0xcb8a0..0xcb966: if the current form cannot score,
            // aircraft actions 7/8 can contribute a positive alternate-form
            // raw attack minus the target's defence, without morphing units.
            if (os_score == 0 && (a->unit->isActionTakeOff() || a->unit->isActionLand()) &&
                spelldata && spelldata->units)
            {
                SpellUnitRec* alternate = spelldata->units->GetUnit(a->unit->action_params[2]);
                if (alternate)
                {
                    const int raw_attack = d->unit->isAir() ? alternate->attack_air :
                        (d->unit->isArmored() ? alternate->attack_armored :
                         (d->unit->isLight() ? alternate->attack_light : 0));
                    os_score = spellcross_tactical::AIAlternateFormContribution(raw_attack, d->GetDefence());
                }
            }
            own_effect += os_score;
        }
    }

    return spellcross_tactical::AIGroupStrengthRatio(own_effect, enemy_effect, own_count, enemy_count);
}

bool SpellMap::CanEnemyAIGroupRendezvous(const AITacticalGroup& from, const AITacticalGroup& to)
{
    const MapUnit* leader = GetUnit(to.leader_unit_id);
    if (!unit_range || !leader || !IsTacticalMovementTile(leader->coor))
        return false;
    const MapXY goal = leader->coor;

    // Local approximation for JOIN: at least one live company can reach the
    // other group's leader (or its occupied-tile stopping radius) on a full
    // budget. A centroid can lie on empty or impassable terrain. Ask the
    // actual pathfinder, without granting AP or moving a unit.
    for (int uid : from.unit_ids)
    {
        MapUnit* u = GetUnit(uid);
        if (!u || !u->is_enemy || u->isDead() || !u->unit || !u->coor.IsSelected())
            continue;
        if (u->coor.Distance(goal) <= spellcross_tactical::kAIGroupApproachRadius)
            return true;
        const int max_ap = u->GetMaxAP();
        if (max_ap <= 0 || u->GetWalkAP() <= 0)
            continue;
        const auto path = unit_range->FindPathToward(u, goal, max_ap);
        if (!path.empty() && path.back().pos.Distance(goal) <= spellcross_tactical::kAIGroupApproachRadius)
            return true;
    }
    return false;
}

bool SpellMap::UsesRoutedAIJoin(const AITacticalGroup& group)
{
    if (group.behavior != MapUnitType::NormalUnit || group.unit_ids.empty() ||
        !IsTacticalMovementTile(GetAIGroupLeaderPosition(group)))
        return false;
    for (int uid : group.unit_ids)
    {
        MapUnit* u = GetUnit(uid);
        // Dead/removed IDs can remain in persistent membership until the
        // next planning pass. They do not change the survivors' movement mode.
        if (!u || !u->is_enemy || u->isDead())
            continue;
        if (!u->unit || u->unit->isAir() || u->unit->isFly() || u->unit->usingTeleportMove() ||
            u->GetWalkAP() <= 0)
            return false;
    }
    return true;
}

std::vector<int> SpellMap::BuildEnemyAIJoinDistances(const AITacticalGroup& group)
{
    MapUnit* leader = GetUnit(group.leader_unit_id);
    if (!leader || !leader->unit || !IsTacticalMovementTile(leader->coor))
        return {};
    const bool hover = leader->unit->isHover();
    const bool walk = leader->unit->isWalk();
    return spellcross_tactical::BuildAIJoinDistances(leader->coor, x_size, y_size,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
        [&](MapXY pos) {
            return IsTacticalMovementTile(pos) &&
                spellcross_tactical::IsMovementTerrainPassable(tiles[ConvXY(pos)].flags, hover, false, walk);
        });
}

int SpellMap::EnemyAIJoinApproachSteps(const std::vector<int>& distances, const AITacticalGroup& target)
{
    const MapXY goal = GetAIGroupLeaderPosition(target);
    if (!IsTacticalMovementTile(goal))
        return -1;
    return spellcross_tactical::AIJoinApproachSteps(distances, x_size, y_size, goal,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); });
}

bool SpellMap::CanRouteEnemyAIJoin(const AITacticalGroup& a, const AITacticalGroup& b)
{
    // Revalidate an active order against static terrain. Live blockers can
    // delay execution, but are not evidence that a bridge/route is gone.
    if (EnemyAIJoinApproachSteps(BuildEnemyAIJoinDistances(a), b) >= 0)
        return true;
    return EnemyAIJoinApproachSteps(BuildEnemyAIJoinDistances(b), a) >= 0;
}

void SpellMap::ConsolidateIdleEnemyGroups()
{
    // EN DOS 0xc9ab3..0xc9bd8: one idle consolidation branch ranks pairs
    // by a route result and can assign reciprocal JOIN orders. For normal
    // mobile ground groups use terrain-only leader approach hop counts as
    // an approximation; keep the existing special-group policy and size cap.
    struct Pair
    {
        int a = -1;
        int b = -1;
        double distance = 0.0;
    };

    std::vector<int> idle;
    idle.reserve(enemy_ai_groups.size());
    for (int i = 0; i < (int)enemy_ai_groups.size(); ++i)
    {
        const auto& g = enemy_ai_groups[i];
        if (g.order == AIGroupOrder::NONE && !g.unit_ids.empty() && g.unit_ids.size() < 20)
            idle.push_back(i);
    }
    if (idle.size() <= 1)
        return;

    // Keep only pair scores, not a full map per leader. Each eligible
    // leader floods once, so this does not pathfind separately for every pair.
    std::vector<uint8_t> routed(idle.size(), 0);
    for (size_t i = 0; i < idle.size(); ++i)
        routed[i] = UsesRoutedAIJoin(enemy_ai_groups[idle[i]]);
    std::vector<std::vector<int>> routes(idle.size(), std::vector<int>(idle.size(), -1));
    for (size_t i = 0; i < idle.size(); ++i)
    {
        if (!routed[i])
            continue;
        const auto distances = BuildEnemyAIJoinDistances(enemy_ai_groups[idle[i]]);
        for (size_t j = 0; j < idle.size(); ++j)
        {
            if (i == j || !routed[j] ||
                enemy_ai_groups[idle[i]].unit_ids.size() + enemy_ai_groups[idle[j]].unit_ids.size() > 20)
                continue;
            routes[i][j] = EnemyAIJoinApproachSteps(distances, enemy_ai_groups[idle[j]]);
        }
    }

    std::vector<Pair> pairs;
    for (size_t ia = 0; ia < idle.size(); ++ia)
    {
        const MapXY ca = GetAIGroupCenter(enemy_ai_groups[idle[ia]]);
        if (!ca.IsSelected())
            continue;
        for (size_t ib = ia + 1; ib < idle.size(); ++ib)
        {
            const MapXY cb = GetAIGroupCenter(enemy_ai_groups[idle[ib]]);
            if (!cb.IsSelected())
                continue;
            if (routed[ia] && routed[ib])
            {
                const int steps = spellcross_tactical::AIJoinPairSteps(routes[ia][ib], routes[ib][ia]);
                if (steps >= 0)
                    pairs.push_back({ idle[ia], idle[ib], static_cast<double>(steps) });
            }
            else
                pairs.push_back({ idle[ia], idle[ib], ca.Distance(cb) });
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y)
    {
        return x.distance < y.distance;
    });

    std::vector<uint8_t> consumed(enemy_ai_groups.size(), 0);
    const size_t max_pairs = idle.size() / 2;
    size_t selected = 0;
    for (const auto& p : pairs)
    {
        if (selected >= max_pairs)
            break;
        if (p.a < 0 || p.b < 0 || p.a >= (int)enemy_ai_groups.size() || p.b >= (int)enemy_ai_groups.size())
            continue;
        if (consumed[p.a] || consumed[p.b])
            continue;

        auto& a = enemy_ai_groups[p.a];
        auto& b = enemy_ai_groups[p.b];
        if (a.order != AIGroupOrder::NONE || b.order != AIGroupOrder::NONE)
            continue;
        if (a.unit_ids.size() + b.unit_ids.size() > 20)
            continue;

        // Special/mixed pairs keep the previous nearby dynamic-group guard.
        // Routed pairs have already been checked, including multi-turn detours.
        if (!(UsesRoutedAIJoin(a) && UsesRoutedAIJoin(b)) &&
            p.distance < 6.0 && a.behavior == MapUnitType::NormalUnit && b.behavior == MapUnitType::NormalUnit &&
            !CanEnemyAIGroupRendezvous(a, b) && !CanEnemyAIGroupRendezvous(b, a))
            continue;

        const int aid = a.id;
        const int bid = b.id;
        SetGroupOrder(a, AIGroupOrder::JOIN, -1, bid);
        SetGroupOrder(b, AIGroupOrder::JOIN, -1, aid);
        consumed[p.a] = consumed[p.b] = 1;
        ++selected;
    }
}

// EN DOS 0xbc238..0xbc35f builds one firing footprint per Alliance company.
// Keep the nominal, AP-independent mask and fail closed if it is unavailable.
std::vector<int> SpellMap::BuildEnemyRetreatThreat()
{
    if (!unit_view)
        return {};
    std::vector<int> retreat_threat(tiles.size(), 0);
    for (auto* shooter : units)
    {
        if (!shooter || shooter->is_enemy || shooter->isDead() || !shooter->unit ||
            !IsTacticalMovementTile(shooter->coor) || !CanUnitFireFromTerrain(shooter) ||
            shooter->GetMaxFireCount() <= 0)
            continue;
        if (shooter->GetAttack(MapUnit::TARGET_TYPE::LIGHT) <= 0 &&
            shooter->GetAttack(MapUnit::TARGET_TYPE::ARMOR) <= 0 &&
            shooter->GetAttack(MapUnit::TARGET_TYPE::AIR) <= 0)
            continue;
        unit_view->CalcAttackRange(shooter, true);
        if (shooter->attack_map.size() != retreat_threat.size())
            return {};
        spellcross_tactical::AIAccumulateThreatCoverage(retreat_threat, shooter->attack_map);
    }
    return retreat_threat;
}

void SpellMap::PlanEnemyAIGroups()
{
    EnsureEnemyAIGroups();
    RefreshEnemyAIGroupStats();

    auto alliance = BuildAllianceClusters();
    if (alliance.empty())
        return;

    // EN DOS 0xc6f39..0xc6fb3: estimate each unknown company by the
    // integer mean of ALL living unmarked Alliance companies, not its
    // individually hidden power. The aggregate itself is omniscient in DOS.
    // Keep this separate from EstimateAIGroupStrengthRatio (0xcb6ea),
    // which actually iterates all living members of both groups.
    auto is_marked = [&](const MapUnit* member) {
        const auto* memory = FindAIAllianceContact(member->id);
        return memory && memory->HasPosition();
    };
    int unknown_power = 0;
    int unknown_count = 0;
    for (const auto& cluster : alliance)
        for (auto* u : cluster)
            if (!is_marked(u))
            {
                unknown_power += spellcross_tactical::AICompanyPower(
                    u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                    u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                    u->GetAttack(MapUnit::TARGET_TYPE::AIR));
                ++unknown_count;
            }
    const int unknown_average = spellcross_tactical::AIUnknownCompanyAverage(unknown_power, unknown_count);
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Alliance knowledge estimate: unknown=%d average_power=%d", unknown_count, unknown_average);

    // EN DOS has two late-battle branches: one remaining group with
    // known Alliance contact (0xc7dc4..0xc7fa7), or multiple groups whose
    // largest has at most two companies (0xc8158..0xc82a8).
    size_t max_group_size = 0;
    for (const auto& g : enemy_ai_groups)
        max_group_size = (std::max)(max_group_size, g.unit_ids.size());
    const bool sole_group = enemy_ai_groups.size() == 1;
    // The short side-wide contact counter feeds the original known-group
    // branch; keep the separately evidenced global strategic fallback.
    const bool sole_direct_contact = sole_group && GroupHasDirectContact(enemy_ai_groups.front());
    const bool sole_contact = sole_group && (sole_direct_contact ||
        std::any_of(ai_alliance_contacts.begin(), ai_alliance_contacts.end(),
            [](const AIAllianceContact& entry) { return entry.memory.Known(); }));
    if (spellcross_tactical::AIUseKamikaze(enemy_ai_groups.size(), max_group_size, sole_contact))
    {
        struct KnownAllianceGroup
        {
            const std::vector<MapUnit*>* members;
            MapUnit* representative;
            int power;
        };
        std::vector<KnownAllianceGroup> known;
        // Short knowledge admits the cohort to the known list; the
        // strongest marked (including long memory) member represents it.
        // This separation follows 0xc6ea4..0xc6f22 and 0xc7063..0xc7175.
        for (const auto& cluster : alliance)
        {
            MapUnit* representative = nullptr;
            int strongest = INT_MIN;
            int marked_power = 0;
            int total = 0;
            int marked = 0;
            bool known_recently = false;
            for (auto* u : cluster)
            {
                if (!u || u->isDead() || !u->unit)
                    continue;
                ++total;
                known_recently = known_recently || AIAllianceRecentlyKnown(u->id);
                if (!is_marked(u))
                    continue;
                ++marked;
                const int score = spellcross_tactical::AICompanyPower(
                    u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                    u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                    u->GetAttack(MapUnit::TARGET_TYPE::AIR));
                marked_power += score;
                if (score > strongest)
                {
                    representative = u;
                    strongest = score;
                }
            }
            if (known_recently && representative)
                known.push_back({ &cluster, representative,
                    spellcross_tactical::AIEstimatedAlliancePower(marked_power, total, marked, unknown_average) });
        }

        for (auto& g : enemy_ai_groups)
        {
            // Mission-scripted fixed defence is not an ordinary idle group.
            // A dormant ambush can wake on its OWN contact, never merely
            // because the late-battle threshold or side-wide memory fired.
            const bool local_contact = g.order == AIGroupOrder::WAIT_CONTACT &&
                GroupHasDirectContact(g);
            if (!spellcross_tactical::AILateAttackAllowed(static_cast<unsigned>(g.order), local_contact))
                continue;
            MapUnit* target = nullptr;
            if (sole_group && !known.empty())
            {
                // Both outcomes of the original 0.8 check write order 14;
                // select the first known group, replacing it only with a
                // weaker qualifying group.
                const KnownAllianceGroup* best = &known.front();
                for (const auto& candidate : known)
                    if (candidate.power < best->power &&
                        spellcross_tactical::AIPreferSoleGroupTarget(best->power, candidate.power,
                            EstimateAIGroupStrengthRatio(g, *candidate.members)))
                        best = &candidate;
                target = best->representative;
            }
            else if (!sole_group && !known.empty() && UsesRoutedAIJoin(g))
            {
                // 0xc824d..0xc8271 ranks positive route results from the
                // movement-priority leader to known group representatives.
                // Reuse JOIN's static hop search once for this group.
                const auto distances = BuildEnemyAIJoinDistances(g);
                const auto best = spellcross_tactical::SelectAIRetreatRefuge(known,
                    [&](const KnownAllianceGroup& candidate, int) {
                        const MapXY goal = AIAlliancePlanningPosition(candidate.representative);
                        if (!IsTacticalMovementTile(goal))
                            return -1;
                        return spellcross_tactical::AIJoinApproachSteps(distances, x_size, y_size, goal,
                            [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); });
                    });
                if (best != known.end())
                    target = best->representative;
            }
            // Preserve the established global fallback for no known route,
            // unusual movement types and the still-unresolved no-contact DOS
            // branch. Do not make the last enemy passive behind fog of war.
            if (!target)
                target = FindNearestPlayerUnit(GetAIGroupCenter(g), false, nullptr);
            SetGroupOrder(g, AIGroupOrder::KAMIKAZE_MOVE_ATTACK, target ? target->id : -1);
            g.contacted = true;
        }
        return;
    }

    // Complete pending JOINs and legacy non-normal retreats. Normal retreats
    // use their routed destination after JOIN has remapped any group IDs.
    for (size_t i = 0; i < enemy_ai_groups.size(); ++i)
    {
        auto& g = enemy_ai_groups[i];
        if (g.order != AIGroupOrder::JOIN &&
            (g.order != AIGroupOrder::RETREAT || g.behavior == MapUnitType::NormalUnit))
            continue;
        AITacticalGroup* dst = FindEnemyAIGroupById(g.target_group_id);
        if (!dst || dst == &g || dst->unit_ids.empty())
        {
            SetGroupOrder(g, AIGroupOrder::NONE);
            continue;
        }
        const bool routed_join = g.order == AIGroupOrder::JOIN &&
            UsesRoutedAIJoin(g) && UsesRoutedAIJoin(*dst);
        bool reached = false;
        if (routed_join)
        {
            if (g.unit_ids.size() + dst->unit_ids.size() > 20)
            {
                SetGroupOrder(g, AIGroupOrder::NONE);
                continue;
            }
            reached = spellcross_tactical::HasReachedAIGroupApproach(
                GetAIGroupLeaderPosition(g), GetAIGroupLeaderPosition(*dst));
            if (!reached)
            {
                if (!CanRouteEnemyAIJoin(g, *dst))
                    SetGroupOrder(g, AIGroupOrder::NONE);
                continue; // A route is permission to move, not evidence of arrival.
            }
        }
        else
        {
            MapXY a = GetAIGroupCenter(g), b = GetAIGroupCenter(*dst);
            reached = a.IsSelected() && b.IsSelected() && a.Distance(b) < 6.0;
        }
        if (reached)
        {
            if (g.order == AIGroupOrder::JOIN)
            {
                if (!routed_join && g.behavior == MapUnitType::NormalUnit && dst->behavior == MapUnitType::NormalUnit &&
                    !CanEnemyAIGroupRendezvous(g, *dst) && !CanEnemyAIGroupRendezvous(*dst, g))
                {
                    SetGroupOrder(g, AIGroupOrder::NONE);
                    continue;
                }
                const int source_id = g.id;
                if (routed_join && dst->order == AIGroupOrder::JOIN && dst->target_group_id == source_id)
                    SetGroupOrder(*dst, AIGroupOrder::NONE, dst->target_unit_id);
                dst->unit_ids.insert(dst->unit_ids.end(), g.unit_ids.begin(), g.unit_ids.end());
                dst->contacted = dst->contacted || g.contacted;
                g.unit_ids.clear();
                for (auto& other : enemy_ai_groups)
                    if (other.target_group_id == source_id)
                        other.target_group_id = dst->id;
            }
            else
            {
                // USTUP shares the target-group movement path with JOIN but does
                // not merge.  Reaching the cover group ends the retreat.
                SetGroupOrder(g, AIGroupOrder::STATIC_DEFENCE);
            }
        }
    }
    PruneEnemyAIGroups();
    RefreshEnemyAIGroupStats();

    // Lazily rebuild the nominal Alliance footprint once for this planning
    // pass; execution obtains a fresh footprint before scheduling a retreat.
    std::vector<int> retreat_threat;
    bool retreat_threat_ready = false;
    auto ensure_retreat_threat = [&]() {
        if (retreat_threat_ready)
            return;
        retreat_threat_ready = true;
        retreat_threat = BuildEnemyRetreatThreat();
    };

    // First resolve groups which already have contact or a fixed DEF order.
    for (auto& group : enemy_ai_groups)
    {
        MapUnit* seen_target = nullptr;
        const bool direct_contact = GroupHasDirectContact(group, &seen_target);
        // A historic contact is not permanent permission to chase the
        // omniscient nearest company. Keep real incoming-fire memory too.
        if (!direct_contact && group.contacted)
        {
            const auto* memory = FindAIAllianceContact(group.target_unit_id);
            if (!memory || !memory->HasPosition())
                group.contacted = false;
        }
        // Validate the existing representative before refreshing it
        // from the closest contact. DOS validates target references
        // before fresh assignment (0xc7ce3..0xc7d6c); its allocator
        // only processes order 0 (0xc83fc). Keeping a valid 2/3 order
        // avoids changing objectives or retreating solely because
        // another enemy is now nearer or the ratio changed this turn.
        const bool tracks_cohort = spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(group.order));
        const bool cohort_valid = tracks_cohort && ReconcileAllianceTarget(group, alliance);
        auto* assigned = GetUnit(group.target_unit_id);
        const bool valid_target = (!tracks_cohort || cohort_valid) && assigned && !assigned->is_enemy &&
            !assigned->isDead() && assigned->unit && IsTacticalMovementTile(assigned->coor);
        const auto lifecycle = spellcross_tactical::AIValidateAttackOrder(
            static_cast<unsigned>(group.order), valid_target);

        // A live representative can be isolated by permanent terrain (for
        // example a destroyed bridge). Only prove separation for ordinary
        // mobile ground groups. Cache per-member terrain floods lazily;
        // never treat occupied tiles, spent AP, LOS or a leader's movement
        // class alone as evidence that the whole group cannot fight.
        const bool routed_ground = UsesRoutedAIJoin(group);
        std::vector<std::vector<int>> member_routes;
        auto can_pursue = [&](const MapUnit* target) {
            if (!target || target->is_enemy || target->isDead() || !target->unit ||
                !IsTacticalMovementTile(target->coor))
                return false;
            if (!routed_ground)
                return true; // unsupported movement/mission behavior: unknown
            const auto elevation = [&](MapXY pos) { return static_cast<int>(tiles[ConvXY(pos)].elev); };
            const MapXY goal = AIAlliancePlanningPosition(target);
            if (!IsTacticalMovementTile(goal))
                return false;
            for (std::size_t i = 0; i < group.unit_ids.size(); ++i)
            {
                auto* member = GetUnit(group.unit_ids[i]);
                if (!member || !member->unit || !IsTacticalMovementTile(member->coor))
                    return true; // incomplete state
                const int act = member->unit->action_id;
                if (member->unit->isActionTakeOff() || member->unit->isActionLand() ||
                    member->unit->isActionToggleRadar() ||
                    act == SpellUnitRec::SPEC_ACT_LOWER_MORALE ||
                    act == SpellUnitRec::SPEC_ACT_PARALYZE ||
                    act == SpellUnitRec::SPEC_ACT_FREEZE ||
                    act == SpellUnitRec::SPEC_ACT_DRAGON_FEAR ||
                    act == SpellUnitRec::SPEC_ACT_AUTODESTRUCT ||
                    act == SpellUnitRec::SPEC_ACT_BREORN_SCREAM)
                    return true; // alternate form or special attack radius
                const int range = member->GetFireRange();
                if (spellcross_tactical::AIWithinPotentialFireRange(member->coor, goal,
                    range, elevation(member->coor), elevation(goal)))
                    return true;
                if (member_routes.empty())
                    member_routes.resize(group.unit_ids.size());
                auto& distances = member_routes[i];
                if (distances.empty())
                {
                    const bool hover = member->unit->isHover();
                    const bool walk = member->unit->isWalk();
                    distances = spellcross_tactical::BuildAIJoinDistances(member->coor, x_size, y_size,
                        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
                        [&](MapXY pos) {
                            return IsTacticalMovementTile(pos) &&
                                spellcross_tactical::IsMovementTerrainPassable(tiles[ConvXY(pos)].flags, hover, false, walk);
                        });
                }
                if (spellcross_tactical::AIHasPotentialFireTile(distances, x_size, y_size,
                    goal, range, elevation))
                    return true;
            }
            return false;
        };

        // Keep the existing objective whenever any member could still
        // approach or fire. If only its representative is isolated, use a
        // reachable member of that same current Alliance cluster instead
        // of discarding the attack order and its original strength decision.
        auto reachable_representative = [&](MapUnit* target) -> MapUnit* {
            if (can_pursue(target))
                return target;
            for (const auto& cluster : alliance)
            {
                if (std::find(cluster.begin(), cluster.end(), target) == cluster.end())
                    continue;
                MapUnit* best = nullptr;
                double best_distance = 1e30;
                const MapXY center = GetAIGroupCenter(group);
                for (auto* candidate : cluster)
                {
                    if (candidate == target || !can_pursue(candidate))
                        continue;
                    const double distance = center.Distance(AIAlliancePlanningPosition(candidate));
                    if (distance < best_distance)
                    {
                        best = candidate;
                        best_distance = distance;
                    }
                }
                return best;
            }
            return nullptr;
        };

        if (valid_target &&
            (lifecycle == spellcross_tactical::AIAttackOrderLifecycle::Keep ||
             group.order == AIGroupOrder::MOVE_ATTACK))
        {
            auto* replacement = reachable_representative(assigned);
            if (replacement && replacement != assigned)
            {
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "Group %d replaces isolated representative %d with %d", group.id,
                    assigned->id, replacement->id);
                SetAllianceRepresentative(group, replacement->id);
                continue;
            }
            if (!replacement)
            {
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "Group %d releases order %u: target %d separated by terrain",
                    group.id, static_cast<unsigned>(group.order), assigned->id);
                // Only use fresh, feasible contact for a new strength
                // decision. Otherwise return to the ordinary idle allocator.
                if (seen_target != assigned && can_pursue(seen_target))
                {
                    SetGroupOrder(group, AIGroupOrder::NONE, seen_target->id);
                    group.contacted = true;
                }
                else
                {
                    SetGroupOrder(group, AIGroupOrder::NONE);
                    group.contacted = false;
                    continue;
                }
            }
            else if (lifecycle == spellcross_tactical::AIAttackOrderLifecycle::Keep)
                continue;
            else if (group.order == AIGroupOrder::MOVE_ATTACK)
            {
                // Pending assault can transition on contact with its own
                // cohort, not merely an unrelated nearby company.
                MapUnit* cohort_contact = nullptr;
                double nearest = 1e30;
                for (int uid : group.unit_ids)
                {
                    auto* observer = GetUnit(uid);
                    if (!observer || observer->isDead() || !observer->unit)
                        continue;
                    for (int id : group.alliance_target_members)
                    {
                        auto* member = GetUnit(id);
                        if (!member || member->isDead() || !member->unit ||
                            !unit_view->HasDirectSight(observer, member->coor))
                            continue;
                        ObserveAIAllianceContact(member);
                        const double distance = observer->coor.Distance(member->coor);
                        if (distance < nearest)
                        {
                            nearest = distance;
                            cohort_contact = member;
                        }
                    }
                }
                if (!cohort_contact)
                    continue;
                seen_target = cohort_contact;
            }
        }
        if (lifecycle == spellcross_tactical::AIAttackOrderLifecycle::Release)
        {
            SetGroupOrder(group, AIGroupOrder::NONE);
            // Without fresh contact, enter the idle allocator again
            // rather than immediately reusing stale contact to pick a
            // new omniscient nearest target. Global idle pursuit stays.
            group.contacted = direct_contact;
        }
        if (seen_target)
            group.target_unit_id = seen_target->id;

        if (group.order == AIGroupOrder::RETREAT && group.behavior == MapUnitType::NormalUnit)
        {
            const auto* refuge = FindEnemyAIGroupById(group.target_group_id);
            MapUnit* leader = GetUnit(group.leader_unit_id);
            const MapXY from = GetAIGroupLeaderPosition(group);
            const MapXY goal = refuge && refuge != &group && refuge->strength > group.strength &&
                refuge->order != AIGroupOrder::SCOUT ? GetAIGroupLeaderPosition(*refuge) : MapXY();
            const auto progress = spellcross_tactical::GetAIRetreatProgress(
                IsTacticalMovementTile(from) ? from : MapXY(),
                IsTacticalMovementTile(goal) ? goal : MapXY(), [&] {
                    ensure_retreat_threat();
                    return unit_range && !unit_range->FindSafePathToNeighbor(
                        leader, goal, spellcross_tactical::kAIRetreatRouteBudget, retreat_threat).empty();
                });
            if (progress == spellcross_tactical::AIRetreatProgress::Arrived)
            {
                SetGroupOrder(group, AIGroupOrder::STATIC_DEFENCE, group.target_unit_id);
                continue; // Do not immediately overwrite the completed order due to contact.
            }
            if (progress == spellcross_tactical::AIRetreatProgress::InProgress)
                continue; // A valid active retreat stays committed despite continuing contact.
            SetGroupOrder(group, AIGroupOrder::NONE, group.target_unit_id);
        }

        // Fixed mission-start orders recovered from the executable.
        if (group.order == AIGroupOrder::WAIT_CONTACT)
        {
            if (!direct_contact)
                continue;
            SetGroupOrder(group, AIGroupOrder::NONE, seen_target ? seen_target->id : -1);
            group.contacted = true;
        }
        if (group.order == AIGroupOrder::SUICIDE_DEFENCE)
            continue;
        // A patrol which was directly attacked must react to that contact,
        // even when it cannot currently see the shooter. Attack() records the
        // attacker's unit id in group.target_unit_id and marks contacted.
        if (group.order == AIGroupOrder::SCOUT && !direct_contact && !group.contacted)
            continue;
        if (group.order == AIGroupOrder::SCOUT && direct_contact)
            SetGroupOrder(group, AIGroupOrder::NONE, seen_target ? seen_target->id : -1);

        const bool committed_move = (group.order == AIGroupOrder::MOVE_TO || group.order == AIGroupOrder::JOIN ||
                                     group.order == AIGroupOrder::RETREAT || group.order == AIGroupOrder::DEEP_SCOUT ||
                                     group.order == AIGroupOrder::MOVE_ATTACK);
        // Routed normal retreats were handled above. Preserve aggression-based
        // replanning for the other committed moves, including legacy retreats.
        if (committed_move && !direct_contact && !group.contacted)
            continue;

        // A NormalUnit group which has never seen the Alliance stays at order 0
        // for now.  The original planner assigns authored tactical points,
        // MOVE_ATTACK or group consolidation in later passes below; it does not
        // give each company omniscient nearest-player knowledge.
        if (!direct_contact && !group.contacted)
            continue;

        MapXY center = GetAIGroupCenter(group);
        MapUnit* target = seen_target;
        if (!target && group.target_unit_id >= 0)
        {
            target = GetUnit(group.target_unit_id);
            if (target && (target->is_enemy || target->isDead()))
                target = nullptr;
        }
        if (!target)
            target = FindNearestPlayerUnit(center, false, nullptr);
        if (!target)
            continue;

        std::vector<MapUnit*> defenders;
        for (auto& cluster : alliance)
        {
            if (std::find(cluster.begin(), cluster.end(), target) != cluster.end())
            {
                defenders = cluster;
                break;
            }
        }
        if (defenders.empty())
            defenders.push_back(target);

        const double ratio = EstimateAIGroupStrengthRatio(group, defenders);
        spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
            "Group contact id=%d target=%d ratio=%.3f",
            group.id, target->id, ratio);
        // DOS normally assigns order 4 in this ratio band. Retain
        // the anti-stall exception when a mobile weapon could engage
        // from another position. Use a real fire map, not just distance.
        auto defensive_order = [&]() {
            bool can_hold_and_fire = false;
            bool can_advance_and_fire = false;
            for (int uid : group.unit_ids)
            {
                auto* defender = GetUnit(uid);
                if (!defender || defender->isDead() || !defender->unit || !target->unit ||
                    !defender->unit->canAttack(target->unit) || defender->GetMaxFireCount() <= 0)
                    continue;
                if (EnemyCanFireFromPosition(defender, target))
                {
                    can_hold_and_fire = true;
                    break;
                }
                if (defender->GetWalkAP() > 0)
                    can_advance_and_fire = true;
            }
            return static_cast<AIGroupOrder>(spellcross_tactical::AIChooseDefenceOrder(
                can_hold_and_fire, can_advance_and_fire));
        };

        const unsigned attack_order = spellcross_tactical::AIContactAttackOrder(ratio);
        if (attack_order != 0)
        {
            // Do not immediately reacquire a provably isolated target on
            // the next phase just because it is still visible/remembered.
            target = reachable_representative(target);
            if (!target)
            {
                SetGroupOrder(group, AIGroupOrder::NONE);
                group.contacted = false;
                continue;
            }
            SetGroupOrder(group, static_cast<AIGroupOrder>(attack_order), target->id);
        }
        else if (ratio >= 0.5)
        {
            SetGroupOrder(group, defensive_order(), target->id);
        }
        else
        {
            // USTUP stores a friendly group as the destination.
            AITacticalGroup* refuge = nullptr;
            bool already_at_refuge = false;
            if (group.behavior == MapUnitType::NormalUnit)
            {
                MapUnit* leader = GetUnit(group.leader_unit_id);
                if (leader && leader->unit && IsTacticalMovementTile(leader->coor) && unit_range)
                {
                    // EN DOS 0xc8c43..0xc8cef accepts an unexposed route
                    // only and uses length to break ties. Retain the existing
                    // stronger-group and already-arrived consistency guards.
                    auto found = spellcross_tactical::SelectAIRetreatRefuge(enemy_ai_groups,
                        [&](const AITacticalGroup& other, int) {
                            if (&other == &group || other.unit_ids.empty() ||
                                other.strength <= group.strength || other.order == AIGroupOrder::SCOUT)
                                return -1;
                            const MapXY goal = GetAIGroupLeaderPosition(other);
                            if (!IsTacticalMovementTile(goal))
                                return -1;
                            if (spellcross_tactical::HasReachedAIGroupApproach(leader->coor, goal))
                                return 0;
                            // The incumbent is now a number of steps, not AP:
                            // never pass it to the AP-based pathfinder.
                            ensure_retreat_threat();
                            const auto path = unit_range->FindSafePathToNeighbor(leader, goal,
                                spellcross_tactical::kAIRetreatRouteBudget, retreat_threat);
                            if (path.empty())
                                return -1;
                            return spellcross_tactical::AIUnexposedRouteSteps(path,
                                [&](const AStarNode& step) {
                                    if (!IsTacticalMovementTile(step.pos))
                                        return -1;
                                    const auto index = static_cast<std::size_t>(step.pos.y) * x_size + step.pos.x;
                                    return index < retreat_threat.size() ? retreat_threat[index] : -1;
                                });
                        });
                    if (found != enemy_ai_groups.end())
                    {
                        refuge = &*found;
                        already_at_refuge = spellcross_tactical::HasReachedAIGroupApproach(
                            leader->coor, GetAIGroupLeaderPosition(*refuge));
                    }
                }
            }
            else
            {
                // Keep the existing policy for groups with mission-authored behavior.
                double best = 1e30;
                for (auto& other : enemy_ai_groups)
                {
                    if (&other == &group || other.unit_ids.empty() || other.strength <= group.strength)
                        continue;
                    const MapXY oc = GetAIGroupCenter(other);
                    if (!center.IsSelected() || !oc.IsSelected())
                        continue;
                    const double d = center.Distance(oc);
                    if (d < best)
                    {
                        best = d;
                        refuge = &other;
                    }
                }
            }
            if (already_at_refuge)
            {
                SetGroupOrder(group, AIGroupOrder::STATIC_DEFENCE, target->id);
            }
            else if (refuge)
            {
                SetGroupOrder(group, AIGroupOrder::RETREAT, -1, refuge->id);
            }
            else
            {
                SetGroupOrder(group, defensive_order(), target->id);
            }
        }
        group.contacted = true;
    }

    // Cache one static terrain flood per eligible leader for the idle
    // assignment passes. No live AP or unit occupancy is modified.
    std::vector<std::vector<int>> idle_routes(enemy_ai_groups.size());
    std::vector<uint8_t> idle_route_ready(enemy_ai_groups.size(), 0);
    auto idle_distance = [&](AITacticalGroup& g, MapXY goal, bool occupied_target) -> double
    {
        if (!IsTacticalMovementTile(goal))
            return -1.0;
        if (!UsesRoutedAIJoin(g))
        {
            // Preserve the previous policy for unsupported movement modes.
            const MapXY center = GetAIGroupCenter(g);
            return center.IsSelected() ? center.Distance(goal) : -1.0;
        }
        const auto i = static_cast<std::size_t>(&g - enemy_ai_groups.data());
        if (!idle_route_ready[i])
        {
            idle_routes[i] = BuildEnemyAIJoinDistances(g);
            idle_route_ready[i] = 1;
        }
        if (!occupied_target)
            return spellcross_tactical::AITacticalPostSteps(idle_routes[i], x_size, y_size, goal);
        return spellcross_tactical::AIJoinApproachSteps(idle_routes[i], x_size, y_size, goal,
            [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); });
    };

    // DOS planner pass around 0x9a243: EN file 0xc8edc..0xc8f79 and
    // 0xc9327..0xc93c4 assign authored tactical points by shortest valid
    // route, consuming one eligible group per point. Static hop counts
    // are a Reloaded approximation of the DOS route mode 4.
    std::vector<int> claimed_posts;
    for (const auto& g : enemy_ai_groups)
        if (g.order == AIGroupOrder::MOVE_TO && g.target_point_index >= 0)
            claimed_posts.push_back(g.target_point_index);

    for (int pi = 0; pi < (int)counter_attack_post_enemy.size(); ++pi)
    {
        if (std::find(claimed_posts.begin(), claimed_posts.end(), pi) != claimed_posts.end())
            continue;
        AITacticalGroup* best_group = nullptr;
        double best_dist = 1e30;
        for (auto& g : enemy_ai_groups)
        {
            if (g.order != AIGroupOrder::NONE || g.behavior != MapUnitType::NormalUnit || g.contacted)
                continue;
            const double d = idle_distance(g, counter_attack_post_enemy[pi], false);
            if (d >= 0.0 && d < best_dist)
            {
                best_dist = d;
                best_group = &g;
            }
        }
        if (best_group)
        {
            SetGroupOrder(*best_group, AIGroupOrder::MOVE_TO, -1, -1, pi);
            claimed_posts.push_back(pi);
        }
    }

    // DOS planner pass around 0x9a38a: EN file 0xc8fbb..0xc910f
    // chooses the strongest known, not-yet-claimed Alliance group, then
    // sends one idle group with ratio > 0.8 based on its route length.
    struct AssaultCandidate
    {
        const std::vector<MapUnit*>* members;
        MapUnit* representative;
        int power;
        bool known;
        bool claimed;
    };
    std::vector<AssaultCandidate> candidates;
    bool any_known = false;
    for (const auto& cluster : alliance)
    {
        int marked_power = 0;
        int total = 0;
        int marked = 0;
        int strongest_marked = INT_MIN;
        MapUnit* fallback = nullptr;
        MapUnit* marked_representative = nullptr;
        bool known = false;
        for (auto* u : cluster)
        {
            if (!u || u->isDead() || !u->unit)
                continue;
            ++total;
            if (!fallback)
                fallback = u;
            known = known || AIAllianceRecentlyKnown(u->id);
            if (!is_marked(u))
                continue;
            ++marked;
            const int power = spellcross_tactical::AICompanyPower(
                u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                u->GetAttack(MapUnit::TARGET_TYPE::AIR));
            marked_power += power;
            if (power > strongest_marked)
            {
                strongest_marked = power;
                marked_representative = u;
            }
        }
        if (!fallback)
            continue;
        const int score = spellcross_tactical::AIEstimatedAlliancePower(marked_power, total, marked, unknown_average);
        any_known = any_known || known;
        // DOS 0xc8374..0xc83c3 marks groups targeted by orders 2/3.
        // Count pending order 11 too: it already owns this assignment
        // in Reloaded, whose phase execution and group IDs differ.
        bool claimed = false;
        for (const auto& g : enemy_ai_groups)
        {
            if (g.order != AIGroupOrder::FREE_ATTACK && g.order != AIGroupOrder::BOUND_ATTACK &&
                g.order != AIGroupOrder::MOVE_ATTACK)
                continue;
            if (std::any_of(cluster.begin(), cluster.end(), [&](const MapUnit* member) {
                return spellcross_tactical::AIContainsAllianceMember(g.alliance_target_members, member->id) ||
                    member->id == g.target_unit_id;
            }))
            {
                claimed = true;
                break;
            }
        }
        candidates.push_back({ &cluster, marked_representative ? marked_representative : fallback,
            score, known, claimed });
    }
    // Preserve strongest-first priority and one new assault per phase.
    // If no idle group can attack the strongest eligible target, try the
    // next eligible known target rather than blocking the whole allocator.
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const AssaultCandidate& a, const AssaultCandidate& b) { return a.power > b.power; });
    for (const auto& candidate : candidates)
    {
        // The short contact counter provides the known flag. In the
        // absence of any known group, keep global strategic pursuit.
        if (!spellcross_tactical::AIEligiblePrincipal(candidate.known, candidate.claimed, any_known))
            continue;
        const auto* principal = &candidate;
        AITacticalGroup* assault = nullptr;
        MapUnit* assault_target = nullptr;
        double best_dist = 1e30;
        for (auto& g : enemy_ai_groups)
        {
            if (g.order != AIGroupOrder::NONE || g.behavior != MapUnitType::NormalUnit || g.contacted)
                continue;
            if (EstimateAIGroupStrengthRatio(g, *principal->members) <= 0.8)
                continue;
            auto consider = [&](MapUnit* member) {
                if (!member || member->isDead() || !member->unit)
                    return;
                // A known cohort is approached through an observed or
                // remembered member, never an unseen member's live position.
                const auto* memory = FindAIAllianceContact(member->id);
                if (principal->known && (!memory || !memory->HasPosition()))
                    return;
                const MapXY goal = AIAlliancePlanningPosition(member);
                const double d = idle_distance(g, goal, true);
                if (d >= 0.0 && d < best_dist)
                {
                    best_dist = d;
                    assault = &g;
                    assault_target = member;
                }
            };
            consider(principal->representative);
            for (auto* member : *principal->members)
                if (member != principal->representative)
                    consider(member);
        }
        if (assault)
        {
            SetGroupOrder(*assault, AIGroupOrder::MOVE_ATTACK, assault_target->id);
            break;
        }
    }

    // Any NormalUnit groups which remain unassigned are handled by the
    // order-0 consolidation pattern recovered from 0x9ac57.
    ConsolidateIdleEnemyGroups();
}

// Order 6 uses a separate reconnaissance allocation (EN 0xbcbad..0xbccfd).
// Prefer a reachable marked cohort not already selected this phase. The
// original uses a per-group visited bit; track membership IDs in Reloaded.
// Keep this objective stable during the current phase, including callbacks.
MapXY SpellMap::PrepareEnemyScoutGoal(AITacticalGroup& group)
{
    if (group.phase_scout_checked)
        return group.target_pos;
    group.phase_scout_checked = true;
    group.target_pos.Clear();
    auto* leader = GetUnit(group.leader_unit_id);
    if (!leader || !leader->unit || leader->isDead() || leader->GetWalkAP() <= 0 ||
        !IsTacticalMovementTile(leader->coor) || !unit_range)
        return group.target_pos;

    const bool hover = leader->unit->isHover();
    const bool ignores_ground = leader->unit->isAir() || leader->unit->usingTeleportMove();
    const bool walk = leader->unit->isWalk();
    const auto distances = spellcross_tactical::BuildAIJoinDistances(leader->coor, x_size, y_size,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
        [&](MapXY pos) {
            return IsTacticalMovementTile(pos) &&
                spellcross_tactical::IsMovementTerrainPassable(tiles[ConvXY(pos)].flags, hover,
                    ignores_ground, walk);
        });
    const auto alliance = BuildAllianceClusters();
    std::vector<spellcross_tactical::AIScoutGroupRank> ranks;
    std::vector<MapXY> goals;
    for (const auto& cluster : alliance)
    {
        bool claimed = false;
        int best_steps = INT_MAX;
        MapXY best;
        for (auto* member : cluster)
        {
            if (spellcross_tactical::AIContainsAllianceMember(ai_scout_claimed_members, member->id))
                claimed = true;
            const auto* memory = FindAIAllianceContact(member->id);
            if (!memory || !memory->HasPosition() || !IsTacticalMovementTile(memory->last_position))
                continue;
            const MapXY pos = memory->last_position;
            // Seek the remembered tile or its neighborhood. The DOS
            // scout executor selects a member of its marked target group;
            // using recorded rather than hidden live coordinates is the
            // existing Reloaded memory policy, not exact DOS path mode 4.
            const int steps = spellcross_tactical::AIJoinApproachSteps(distances, x_size, y_size,
                pos, [this](MapXY tile, int dir) { return GetNeighborTile8D(tile, dir); });
            if (steps > 0 && steps < best_steps)
            {
                best_steps = steps;
                best = pos;
            }
        }
        ranks.push_back({best.IsSelected() != 0, claimed});
        goals.push_back(best);
    }
    const int selected = spellcross_tactical::AIChooseScoutGroup(ranks);
    if (selected >= 0)
    {
        const auto index = static_cast<std::size_t>(selected);
        if (ranks[index].claimed)
            ai_scout_claimed_members.clear(); // all reachable groups already visited
        for (auto* member : alliance[index])
            if (!spellcross_tactical::AIContainsAllianceMember(ai_scout_claimed_members, member->id))
                ai_scout_claimed_members.push_back(member->id);
        group.target_pos = goals[index];
        spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
            "Scout group %d marked cohort goal=(%d,%d)", group.id, group.target_pos.x, group.target_pos.y);
        return group.target_pos;
    }

    // EN DOS 0xcafa4..0xcb0e6 picks randomly from the farthest one-tile
    // band of its movement candidates (max 50). Use actual affordable
    // tiles, not a random point on the far side of the battlefield.
    const auto reachable = unit_range->FindScoutRange(leader);
    const auto frontier = spellcross_tactical::AIScoutFrontier(reachable, leader->coor);
    if (!frontier.empty())
        group.target_pos = frontier[static_cast<std::size_t>(rand()) % frontier.size()];
    return group.target_pos;
}

MapXY SpellMap::ResolveEnemyGroupGoal(AITacticalGroup& group)
{
    if (group.order == AIGroupOrder::JOIN || group.order == AIGroupOrder::RETREAT)
    {
        AITacticalGroup* target_group = FindEnemyAIGroupById(group.target_group_id);
        if (!target_group)
            return MapXY();
        // Scripted removal or reaction fire can invalidate the destination's
        // leader during this phase. Repair only derived stats, never merge
        // or rebuild the active execution roster.
        if (!IsTacticalMovementTile(GetAIGroupLeaderPosition(*target_group)))
            RefreshEnemyAIGroupStats(*target_group);
        if (group.order == AIGroupOrder::RETREAT && group.behavior == MapUnitType::NormalUnit)
            return GetAIGroupLeaderPosition(*target_group);
        if (group.order == AIGroupOrder::JOIN && UsesRoutedAIJoin(group) && UsesRoutedAIJoin(*target_group))
            return GetAIGroupLeaderPosition(*target_group);
        return GetAIGroupCenter(*target_group);
    }

    if (group.order == AIGroupOrder::MOVE_TO)
    {
        if (group.target_point_index >= 0 && group.target_point_index < (int)counter_attack_post_enemy.size())
            return counter_attack_post_enemy[group.target_point_index];
        if (group.target_pos.IsSelected())
            return group.target_pos;
    }

    if (group.order == AIGroupOrder::FREE_ATTACK || group.order == AIGroupOrder::BOUND_ATTACK ||
        group.order == AIGroupOrder::MOVE_ATTACK || group.order == AIGroupOrder::KAMIKAZE_MOVE_ATTACK ||
        group.order == AIGroupOrder::MOBILE_DEFENCE)
    {
        MapUnit* target = GetUnit(group.target_unit_id);
        if (target && !target->is_enemy && !target->isDead())
            return AIAlliancePlanningPosition(target);
    }

    if (group.order == AIGroupOrder::SCOUT)
        return PrepareEnemyScoutGoal(group);

    // Order 9 has a required target-group identity. If restored from an
    // existing save, execute toward that cohort, rather than discarding its
    // assigned objective and substituting an unrelated random destination.
    // No new DEEP_SCOUT assignment or DOS transition is inferred here.
    if (group.order == AIGroupOrder::DEEP_SCOUT)
        return AIAlliancePlanningPosition(GetUnit(group.target_unit_id));

    if (group.order == AIGroupOrder::RANDOM_MOVE)
    {
        MapXY center = GetAIGroupCenter(group);
        if (!group.target_pos.IsSelected() || (center.IsSelected() && center.Distance(group.target_pos) < 2.0))
        {
            // Legacy order 1 chooses its own exploratory destination.  Do not
            // reuse the DTA counter-attack-position layer as patrol waypoints.
            if (x_size > 2 && y_size > 2)
                group.target_pos = MapXY(1 + rand() % (x_size - 2), 1 + rand() % (y_size - 2));
        }
        return group.target_pos;
    }

    return MapXY();
}

MapUnit* SpellMap::SelectGroupAttackTarget(MapUnit* enemy, const AITacticalGroup& group)
{
    if (!enemy || enemy->GetFireCount() <= 0)
        return nullptr;

    unit_view->CalcAttackRange(enemy, true);
    MapUnit* preferred = GetUnit(group.target_unit_id);
    auto attackable = [&](MapUnit* target) -> bool
    {
        if (!target || target->is_enemy || target->isDead() || !target->unit ||
            !IsTacticalMovementTile(target->coor))
            return false;
        const int pos = ConvXY(target->coor);
        if (pos < 0 || pos >= (int)enemy->attack_map.size() || !enemy->attack_map[pos])
            return false;
        if (!enemy->unit->canAttack(target->unit))
            return false;
        if (enemy->unit->isIndirectFire() && target->unit->isLand() && enemy->coor.Distance(target->coor) <= 2)
            return false;

        // EN DOS 0xc0cd2..0xc0ce0 and 0xcab65..0xcab82 check
        // the short company knowledge byte for OS target selection.
        // Long-term position memory alone is not firing knowledge.
        if (AIAllianceRecentlyKnown(target->id))
            return true;
        // An event or terrain change can reveal a company after the
        // phase snapshot. Accept actual side-wide sight, including radar,
        // not an artificial personal-LOS restriction for artillery.
        for (auto* observer : units)
            if (observer && observer->is_enemy && !observer->isDead() &&
                observer->unit && IsTacticalMovementTile(observer->coor) &&
                unit_view->HasDirectSight(observer, target->coor))
            {
                ObserveAIAllianceContact(target);
                return true;
            }
        return false;
    };

    // Retail direct-fire selection 0xC425E..0xC4292 uses the COMPLETE
    // 0xCA2C1 -> 0xCA507 evaluator. Keep the existing group assignment
    // and legal/known target gates; this is shot selection, not global
    // movement allocation or a rewrite of 0xCB843 group strength.
    auto target_score = [&](MapUnit* target) -> int
    {
        namespace retail = spellcross_tactical::retail_target;
        retail::EffectInput effect;
        effect.attack = enemy->GetAttack(target);
        effect.defence = target->GetDefence(); // base effective defence, no dig bonus
        effect.disabled = enemy->paralyze_turns > 0 || enemy->freeze_turns > 0;
        effect.ap_draining = enemy->unit->stealsActionPoints();
        // Retail subtracts pending stolen AP from max AP here (0x43E534).
        // SR does not track that separate next-phase debt yet. Do not
        // mistake current spent AP (especially healing) for stolen AP.
        effect.target_next_ap = target->GetMaxAP();
        effect.target_ap_per_shot = target->GetAPperFire();
        effect.fire_bonus = enemy->unit->hasFireAttack() && target->unit->isFireSensitive();
        if (effect.attack > 0 && !effect.disabled && !effect.ap_draining)
        {
            // 0xAB7C1..0xAB857: one 0..5 roll with the difficulty/side sign.
            if (GetGameDifficulty() == GameDifficulty::HARD)
                effect.difficulty_adjustment = std::rand() % 6;
            else if (GetGameDifficulty() == GameDifficulty::EASY)
                effect.difficulty_adjustment = -(std::rand() % 6);
        }
        const int base_effect = retail::WeaponEffect(effect);
        if (base_effect <= 0)
            return 0;
        retail::TargetInput value;
        value.type = target->unit->type_id;
        value.nominal = target->unit->cnt;
        value.active = target->man;
        value.wounded = target->wounded;
        value.damage = target->damage_remainder;
        value.counterattack = target->GetAttack(enemy);
        value.defence = target->GetDefence();
        value.healing = target->healing;
        // Retail slots 48/49 are reserved for the two SpecUnits; SR IDs
        // can be remapped, so use their semantic type, not arbitrary IDs.
        value.special_slot = target->spec_type == MapUnitType::SpecUnit;
        value.commander = target->is_commander || target->formation_commander_mask != 0;
        return retail::TargetScore(base_effect, value);
    };

    // Preserve a scripted/pinned target when there is no assigned cohort.
    if (group.alliance_target_members.empty() && attackable(preferred) &&
        target_score(preferred) > 0)
        return preferred;

    MapUnit* best = nullptr;
    int best_score = 0;
    auto consider = [&](MapUnit* target) {
        if (!attackable(target))
            return;
        const int score = target_score(target);
        if (spellcross_tactical::retail_target::BetterCandidate(
            score, target->id, best_score, best ? best->id : INT_MAX))
        {
            best_score = score;
            best = target;
        }
    };
    for (int id : group.alliance_target_members)
        consider(GetUnit(id));
    if (best)
        return best;
    // Preserve local retaliation when the assigned cohort cannot be hit.
    for (auto* target : units)
        consider(target);
    return best;
}

bool SpellMap::MoveEnemyToward(MapUnit* enemy, MapXY goal, bool stop_in_attack_range, bool require_shot_this_turn)
{
    if (!enemy || !enemy->unit || !unit_range || !IsTacticalMovementTile(goal) || enemy->action_points <= 0)
        return false;

    const MapUnit* combat_target = nullptr;
    if (stop_in_attack_range)
    {
        const auto* group = FindEnemyAIGroupForUnit(enemy);
        const auto* target = group ? GetUnit(group->target_unit_id) : nullptr;
        if (target && !target->is_enemy && !target->isDead() && target->unit &&
            spellcross_tactical::AIIsKnownFiringObjective(AIAllianceRecentlyKnown(target->id), target->coor, goal) &&
            enemy->unit->canAttack(target->unit))
            combat_target = target;
        if (!combat_target && group)
            for (int id : group->alliance_target_members)
            {
                auto* member = GetUnit(id);
                if (member && !member->is_enemy && !member->isDead() && member->unit &&
                    spellcross_tactical::AIIsKnownFiringObjective(AIAllianceRecentlyKnown(member->id), member->coor, goal) &&
                    enemy->unit->canAttack(member->unit))
                {
                    combat_target = member;
                    break;
                }
            }
    }
    // A coordinate from the intelligence ledger may no longer contain
    // a company. Investigate it as a movement objective: do not stop at
    // a fictional weapon envelope, or claim a shot-capable advance.
    if (stop_in_attack_range && !combat_target)
    {
        if (require_shot_this_turn)
            return false;
        stop_in_attack_range = false;
    }
    // A kamikaze attack is legal only directly above its target. The
    // conventional nominal weapon radius is not its stopping condition.
    if (enemy->unit->isActionKamikaze())
    {
        if (require_shot_this_turn)
            return false;
        stop_in_attack_range = false;
    }
    const bool preview_fire = stop_in_attack_range && unit_view && combat_target && enemy->unit->canAttack(combat_target->unit) &&
        enemy->GetMaxFireCount() > 0 && !enemy->unit->isActionKamikaze() &&
        !enemy->radar_up && !enemy->unit->usingTeleportMove();
    if (require_shot_this_turn && !preview_fire)
        return false;

    // Ordinary fire is attempted before movement. If the real FIRE map
    // already permits the shot, stay here even when remaining AP is too
    // low for another shot; moving would needlessly lose entrenchment.
    if (preview_fire && EnemyCanFireFromPosition(enemy, combat_target))
        return false;

    std::unordered_map<int, bool> fire_preview_cache;
    auto firing_tile = [&](MapXY pos) {
        const int index = ConvXY(pos);
        const auto cached = fire_preview_cache.find(index);
        if (cached != fire_preview_cache.end())
            return cached->second;
        const bool result = unit_view->HasFiringLineFrom(enemy, pos, goal);
        fire_preview_cache.emplace(index, result);
        return result;
    };

    auto tile_free = [&](MapXY t) -> bool
    {
        if (!t.IsSelected() || t.x < 0 || t.y < 0 || t.x >= x_size || t.y >= y_size)
            return false;
        int pxy = ConvXY(const_cast<MapXY&>(t));
        for (auto* other = Lunit[pxy]; other; other = other->next)
        {
            if (other == enemy)
                continue;
            if (!other->unit)
                continue;
            if ((enemy->unit->isAir() && other->unit->isAir()) || (!enemy->unit->isAir() && !other->unit->isAir()))
                return false;
        }
        return true;
    };

    // Once the unit reaches its non-combat destination, stop. Otherwise the
    // zero-length path is discarded and the 8 neighboring candidates can
    // force a pointless A->B->A move on successive AI decisions. If the exact
    // goal is occupied, standing on an adjacent tile is the attainable end.
    if (!stop_in_attack_range &&
        (enemy->coor == goal ||
         (!tile_free(goal) && enemy->coor.Distance(goal) <= spellcross_tactical::kAIGroupApproachRadius)))
        return false;

    std::vector<MapXY> destinations;
    destinations.reserve(9);
    if (tile_free(goal))
        destinations.push_back(goal);
    for (int dir = 0; dir < 8; ++dir)
    {
        MapXY t = GetNeighborTile8D(goal, dir);
        if (tile_free(t))
            destinations.push_back(t);
    }

    // The animation scheduler returns to this same company until it is
    // finished. Remember endpoints only for this objective, not for future
    // phases or a changed goal. Revisiting an old endpoint cannot advance
    // an unchanged order and can otherwise drain AP in an A-B-A loop.
    if (ai_advance_unit_id != enemy->id || !ai_advance_goal.IsEqual(goal.x, goal.y) ||
        ai_advance_combat != stop_in_attack_range)
    {
        ai_advance_unit_id = enemy->id;
        ai_advance_goal = goal;
        ai_advance_combat = stop_in_attack_range;
        ai_advance_visited.clear();
    }
    if (!spellcross_tactical::AIHasVisitedAdvance(ai_advance_visited, enemy->coor))
        ai_advance_visited.push_back(enemy->coor);

    MapXY best_advance;
    std::vector<AStarNode> best_path;
    spellcross_tactical::AICombatAdvanceRank best_rank;
    const int fire_range = enemy->GetFireRange();

    auto consider_path = [&](const std::vector<AStarNode>& path) {
        if (path.size() < 2)
            return;
        MapXY advance = enemy->coor;
        int cost = 0;
        int last_step = 0;
        bool firing = false;
        for (int i = 1; i < (int)path.size(); ++i)
        {
            if (path[i].g_cost > enemy->action_points)
                break;
            advance = path[i].pos;
            cost = path[i].g_cost;
            last_step = i;
            if (preview_fire)
            {
                // A nominal range hit is not a firing position if a ridge,
                // forbidden slope or the artillery dead zone blocks it.
                firing = firing_tile(advance);
                if (firing)
                    break;
            }
            else if (stop_in_attack_range && fire_range > 0)
            {
                // Preserve exceptional/unsupported movement and weapon modes.
                const double d = advance.Distance(goal);
                const bool min_ok = !(enemy->unit->isIndirectFire() && d <= 2.0);
                const int heightBonus = fire_range <= 1 ? 0 : (std::max)(0,
                    tiles[ConvXY(advance)].elev - tiles[ConvXY(goal)].elev);
                if (d <= fire_range + heightBonus && min_ok)
                    break;
            }
        }
        if (advance == enemy->coor ||
            spellcross_tactical::AIHasVisitedAdvance(ai_advance_visited, advance))
            return;
        const spellcross_tactical::AICombatAdvanceRank rank{
            firing, firing && enemy->GetFireCount(enemy->action_points - cost) > 0,
            preview_fire ? advance.Distance(goal) : static_cast<double>((int)advance.Distance(goal)), cost};
        if (spellcross_tactical::AIPreferCombatAdvance(rank, best_rank))
        {
            best_rank = rank;
            best_advance = advance;
            best_path.assign(path.begin(), path.begin() + last_step + 1);
        }
    };

    for (auto dest : destinations)
    {
        // Explore past the current turn without exposing temporary AP to the
        // movement-range worker. The path prefix still obeys actual AP above.
        auto path = unit_range->FindPath(enemy, dest, 200000);
        consider_path(path);
    }

    // Approaching the occupied target is not always the right maneuver:
    // artillery inside minimum range must back away, and direct fire may
    // need a lateral position. Probe a bounded set of nearby, potentially
    // legal firing tiles only if the ordinary routes found no firing tile
    // and we are near the target or have no ordinary advance at all.
    if (preview_fire && !best_rank.firing_position &&
        (!best_advance.IsSelected() ||
         spellcross_tactical::AIWithinPotentialFireRange(enemy->coor, goal, fire_range,
             tiles[ConvXY(enemy->coor)].elev, tiles[ConvXY(goal)].elev)))
    {
        struct FireCandidate { MapXY pos; double distance; };
        std::vector<FireCandidate> candidates;
        const int goal_elevation = tiles[ConvXY(goal)].elev;
        const bool indirect = enemy->unit->isIndirectFire();
        for (int y = 0; y < y_size; ++y)
            for (int x = 0; x < x_size; ++x)
            {
                MapXY pos(x, y);
                if (pos == enemy->coor || !IsTacticalMovementTile(pos))
                    continue;
                const auto& tile = tiles[ConvXY(pos)];
                if (!tile.L1 ||
                    ((enemy->unit->fire_flags & SpellUnitRec::FIRE_NOT_SLOPES) && tile.L1->GetSlope() != 'A') ||
                    !spellcross_tactical::AIPositionWithinWeaponRange(pos, goal, fire_range,
                        tile.elev, goal_elevation, indirect) ||
                    !spellcross_tactical::IsMovementTerrainPassable(tile.flags, enemy->unit->isHover(),
                        enemy->unit->isAir(), enemy->unit->isWalk()) || !tile_free(pos))
                    continue;
                candidates.push_back({pos, enemy->coor.Distance(pos)});
            }
        std::stable_sort(candidates.begin(), candidates.end(),
            [](const FireCandidate& a, const FireCandidate& b) { return a.distance < b.distance; });
        // Bound both ray and A* work per company/action. This is a local
        // firing-position recovery, not a replacement for the pathfinder.
        int ray_probes = 0;
        int path_probes = 0;
        for (const auto& candidate : candidates)
        {
            if (++ray_probes > 48 || path_probes >= 12)
                break;
            if (!firing_tile(candidate.pos))
                continue;
            ++path_probes;
            const auto path = unit_range->FindPath(enemy, candidate.pos, enemy->action_points);
            if (!path.empty())
                consider_path(path);
        }
    }

    // If every exact approach failed, use the existing best-effort search
    // once. Only accept an objective whose full reachable endpoint improves
    // the distance; the affordable prefix may legitimately head around a wall.
    // No such fallback for a shot-required shared advance or special weapons.
    if (!best_advance.IsSelected() && !require_shot_this_turn &&
        (!stop_in_attack_range || preview_fire))
    {
        const auto path = unit_range->FindPathToward(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
        if (path.size() > 1 && path.back().pos.Distance(goal) < enemy->coor.Distance(goal))
            consider_path(path);
    }

    if (require_shot_this_turn && !best_rank.shot_this_turn)
        return false;
    if (!best_advance.IsSelected() || !StartMoveOnPreparedPath(enemy, best_path))
        return false;
    // Record a scheduled endpoint too: a script/occupancy interruption must
    // not cause repeated scheduling to the same blocked endpoint this phase.
    ai_advance_visited.push_back(best_advance);
    return true;
}

bool SpellMap::MoveEnemyToRefuge(MapUnit* enemy, MapXY goal, int movement_ap_limit)
{
    if (!enemy || !goal.IsSelected() || enemy->action_points <= 0 || movement_ap_limit == 0)
        return false;

    // Use the same destination radius as the planner, even when the leader
    // occupies the tile or the route initially leads away from that tile.
    auto path = unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
    std::size_t end = 1;
    for (size_t i = 1; i < path.size() && path[i].g_cost <= enemy->action_points; ++i)
    {
        if (movement_ap_limit >= 0 && path[i].g_cost > movement_ap_limit)
            break;
        end = i + 1;
    }
    if (end < 2)
        return false;
    path.resize(end);
    return StartMoveOnPreparedPath(enemy, path);
}

// Use the very route that passed the zero-exposure search, not an ordinary
// shortest path to its endpoint. Rebuild the footprint at each scheduling
// decision: Alliance losses, terrain changes and scripted movement may have
// changed it since planning. No live AP is overwritten.
bool SpellMap::MoveEnemyToSafeRefuge(MapUnit* enemy, MapXY goal)
{
    if (!enemy || !unit_range || !IsTacticalMovementTile(goal) ||
        enemy->action_points <= 0 ||
        spellcross_tactical::HasReachedAIGroupApproach(enemy->coor, goal))
        return false;

    const auto threat = BuildEnemyRetreatThreat();
    auto path = unit_range->FindSafePathToNeighbor(enemy, goal,
        spellcross_tactical::kAIRetreatRouteBudget, threat);
    std::size_t end = 1;
    while (end < path.size() && path[end].g_cost <= enemy->action_points)
        ++end;
    if (end < 2)
        return false;
    path.resize(end);
    return StartMoveOnPreparedPath(enemy, path);
}

// Test the nominal current firing position without consuming AP.
bool SpellMap::EnemyCanFireFromPosition(MapUnit* enemy, const MapUnit* target)
{
    if (!unit_view || !enemy || !enemy->unit || !target || !target->unit ||
        enemy->isDead() || target->isDead() || target->is_enemy ||
        !enemy->unit->canAttack(target->unit) ||
        enemy->GetMaxFireCount() <= 0 || !CanUnitFireFromTerrain(enemy) ||
        !IsTacticalMovementTile(enemy->coor) || !IsTacticalMovementTile(target->coor) ||
        !spellcross_tactical::AIIsKnownFiringObjective(AIAllianceRecentlyKnown(target->id),
            target->coor, AIAlliancePlanningPosition(target)))
        return false;
    unit_view->CalcAttackRange(enemy, true);
    const auto index = static_cast<std::size_t>(target->coor.y) * x_size + target->coor.x;
    return index < enemy->attack_map.size() && enemy->attack_map[index] != 0;
}

// Prepare shared references once per phase/order for normal ground
// JOIN and 10/11/14. Preserve RETREAT and ordinary 2/3 attack policies.
void SpellMap::PrepareEnemyGroupWaypoints(AITacticalGroup& group, MapXY goal)
{
    if (group.phase_waypoints_prepared)
    {
        // An empty objective marks the deliberate flight-form disable.
        if (!group.phase_waypoint_objective.IsSelected())
            return;
        const bool same_goal = group.phase_waypoint_objective.IsEqual(goal.x, goal.y);
        if (same_goal && (group.phase_leader_goal.IsSelected() ||
            group.phase_waypoint_revision == group.phase_motion_revision))
            return;
    }
    group.phase_waypoints_prepared = true;
    group.phase_waypoint_objective = goal;
    group.phase_waypoint_revision = group.phase_motion_revision;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    if (!unit_range || group.unit_ids.size() < 2 || group.speed <= 0 ||
        !IsTacticalMovementTile(goal) || !UsesRoutedAIJoin(group))
        return;
    const bool joining = group.order == AIGroupOrder::JOIN;
    if (!spellcross_tactical::AIOrderUsesSharedWaypoints(static_cast<unsigned>(group.order)))
        return;
    const bool combat = spellcross_tactical::AIOrderUsesAttackWaypoints(static_cast<unsigned>(group.order));
    auto* leader = GetUnit(group.leader_unit_id);
    if (!leader || leader->isDead())
        return;

    auto path = (joining || combat)
        ? unit_range->FindPathToNeighbor(leader, goal, spellcross_tactical::kAIRetreatRouteBudget)
        : unit_range->FindPath(leader, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.empty() && !joining && !combat)
        path = unit_range->FindPathToNeighbor(leader, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.size() < 2)
        return;
    const auto indices = spellcross_tactical::AISelectGroupWaypoints(
        path.size(), group.speed, joining);
    group.phase_leader_goal = path[indices.leader].pos;
    group.phase_follower_goal = path[indices.followers].pos;
}

bool SpellMap::MoveEnemyGroupFollower(MapUnit* enemy, const AITacticalGroup& group, MapXY goal)
{
    const bool joining = group.order == AIGroupOrder::JOIN;
    const bool combat = spellcross_tactical::AIOrderUsesAttackWaypoints(static_cast<unsigned>(group.order));
    const auto* leader = GetUnit(group.leader_unit_id);
    if (!unit_range || !leader || leader->isDead() ||
        !IsTacticalMovementTile(leader->coor) ||
        !group.phase_follower_goal.IsSelected())
    {
        // Invalid/blocked preparation must not strand the group.
        return joining ? MoveEnemyToRefuge(enemy, goal) : MoveEnemyToward(enemy, goal, combat);
    }

    auto path = (joining || combat)
        ? unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget)
        : unit_range->FindPath(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.empty() && !joining && !combat)
        path = unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.size() == 1)
        return false; // already at the attainable objective

    // DOS 0xbf811..0xbf887 / 0xc3940..0xc39b9: use a reachable
    // path tile near the leader's live position, otherwise the shared
    // farther reference tile. All path costs and AP are still real.
    const int index = spellcross_tactical::AISelectFollowerAdvance(path, leader->coor,
        enemy->action_points, joining,
        [](const AStarNode& step) { return step.pos; },
        [](const AStarNode& step) { return step.g_cost; });
    if (index >= 0)
    {
        if (index == 0)
            return false; // holding inside the recovered radius is intentional
        path.resize(static_cast<std::size_t>(index) + 1);
        return StartMoveOnPreparedPath(enemy, path);
    }

    // If separated from the leader, first try to close the actual gap
    // rather than blindly chase a farther precomputed waypoint. A blocked
    // rendezvous still falls back to the original shared reference.
    if (spellcross_tactical::AIGroupTileDistance(enemy->coor, leader->coor) >= (joining ? 6 : 5) &&
        MoveEnemyToRefuge(enemy, leader->coor))
        return true;
    return MoveEnemyToRefuge(enemy, group.phase_follower_goal);
}

bool SpellMap::MoveEnemyRandomly(MapUnit* enemy, const AITacticalGroup& group)
{
    (void)group;
    if (!enemy || enemy->action_points <= 0)
        return false;
    std::vector<MapXY> candidates;
    for (int dir = 0; dir < 8; ++dir)
    {
        MapXY t = GetNeighborTile8D(enemy->coor, dir);
        if (t.IsSelected())
            candidates.push_back(t);
    }
    while (!candidates.empty())
    {
        size_t idx = (size_t)(rand() % candidates.size());
        MapXY t = candidates[idx];
        candidates.erase(candidates.begin() + idx);
        if (StartMove_NoRangeCheck(enemy, t))
            return true;
    }
    return false;
}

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
		g_attack_map_dirty_for = nullptr;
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
	g_attack_map_dirty_for = nullptr;enemy_turn_prev_selection = nullptr;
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

	g_attack_map_dirty_for = nullptr;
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
                g_attack_map_dirty_for = enemy;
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
        const int defender_roll = GetReactionInitiative(shooter) + (rand() % 6);
        const int mover_roll = GetReactionInitiative(moving_unit) + (rand() % 6);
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
            spellcross_diag::Log(spellcross_diag::Level::Info, "COMBAT",
                "Reaction fire shooter=%d target=%d",
                entry.shooter->id, entry.target->id);
            return true;
        }
    }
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

// attack target (unit or object)
int SpellMap::Attack(MapXY pos, int prefer_air)
{
    if (IsQuickGroupActionRunning()) return 1;
    if (isGameMode() && (enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty()))
        return(1);

    if (IsGroupMode())
        return(0);

    // One shooter owns one attack sequence at a time. Rapid repeated clicks
    // must not reset SHOT/FLIGHT/HIT before the projectile lands: AP was
    // already charged on SHOT, but damage is applied only at FLIGHT impact.
    // Ignore extra input without spending AP; allow another shot once idle.
    if (IsUnitBusy(GetSelectedUnit()))
        return(1);

	if (!pos.IsSelected())
		return(1);
	auto pxy = ConvXY(pos);

	// A native UPPER/LOWER choice must never silently fire on the other
	// layer if its target disappeared in the meantime. Only generic ATTACK
	// (prefer_air == -1) is allowed to select an available layer.
	MapUnit* target = NULL;
	if (prefer_air == 1)
	{
		target = CanUnitAttackAir(pos);
		if (!target)
			return(1);
	}
	else if (prefer_air == 0)
	{
		target = CanUnitAttackLand(pos);
		if (!target && !CanUnitAttackObject(pos))
			return(1);
	}
	else
	{
		target = CanUnitAttackLand(pos);
		if (!target)
			target = CanUnitAttackAir(pos);
		if (!target && !CanUnitAttackObject(pos))
			return(1);
	}

	// get attacking unit
	auto* unit = GetSelectedUnit();
	if (!unit)
		return(1);


    if (!CanUnitFireFromTerrain(unit))
        return 1;

	// indirect fire: enforce minimum range (>= 3 hexes) for ground targets
	if (target && unit->unit && unit->unit->isIndirectFire() && target->unit && target->unit->isLand())
	{
		if (unit->coor.Distance(target->coor) <= 2)
			return(1);
	}

	spellcross_diag::Log(spellcross_diag::Level::Info, "PLAYER",
		"Attack requested attacker=%d target=%d tile=(%d,%d)",
		unit->id, target ? target->id : -1, pos.x, pos.y);

	RecordEnemyIncomingAttack(unit, target);

	unit->attack_target = NULL;
	unit->attack_target_obj.Clear();

	if (target && unit->unit->isActionKamikaze())
	{
        StartKamikazeAttack(unit, target);
		return(0);
	}

	// --- attack unit or object
	if (target)
		unit->attack_target = target;
	else
		unit->attack_target_obj = pos;
	int frame_stop;
	FSU_resource* fsu_anim = unit->GetShotAnim(target, &frame_stop);
	unit->in_animation = fsu_anim;
	unit->frame = 0;
	unit->frame_stop = frame_stop;
	unit->attack_state = MapUnit::ATTACK_STATE::DIR;

	unit->ResetTurnsCounter();
	return(0);
}


// Find the live, controllable Alliance unit on an exact air/ground layer.
// Include-current is used by the native two-choice selection popup: both
// occupants must remain available even if one is already selected.
MapUnit* SpellMap::GetSelectableUnit(MapXY pos, bool air, bool include_current)
{
	if (!isGameMode() || enemy_turn_running || panic_turn_running ||
		reaction_fire_active || !reaction_fire_queue.empty() || !pos.IsSelected() ||
		pos.x < 0 || pos.y < 0 || pos.x >= x_size || pos.y >= y_size)
		return nullptr;

	for (auto* candidate = Lunit[ConvXY(pos)]; candidate; candidate = candidate->next)
	{
		if (!candidate->unit || candidate->is_enemy || candidate->isDead() ||
			candidate->panic_turns > 0 || (!include_current && candidate == unit_selection))
			continue;
		if (candidate->unit->isAir() == static_cast<int>(air))
			return candidate;
	}
	return nullptr;
}

// Prefer the selected HUD layer for simple SELECT, but fall back to the
// other layer if this is the only unit which can actually be selected.
MapUnit* SpellMap::CanSelectUnit(MapXY pos)
{
	MapUnit* land = GetSelectableUnit(pos, false);
	MapUnit* air = GetSelectableUnit(pos, true);
	if (unit_sel_land_preference)
		return land ? land : air;
	return air ? air : land;
}

// Select the exact requested unit. Air/ground ambiguity is handled by I_TAB before this call.
MapUnit* SpellMap::SelectUnit(MapUnit* new_unit, bool scroll_to)
{
	// group mode: clicking player unit toggles membership; keep single selection unchanged
	if (IsGroupMode() && isGameMode() && new_unit && !new_unit->is_enemy)
	{
		ToggleUnitInActiveGroup(new_unit);
		return unit_selection;
	}


	// Explicit native layer selection must not toggle to the other layer
	// when the user chooses the already-selected unit.
	if (unit_selection == new_unit)
		return unit_selection;
	unit_selection = new_unit;
	// Selection changed: neither cursor-action map may use the previous unit.
	g_attack_map_dirty_for = unit_selection;
	g_move_range_dirty_for = unit_selection;
	// unit selected
	unit_selection_mod = true;

	// game mode: never allow placement-drag on selected units; also ensure player units are active
	if (isGameMode() && unit_selection)
	{
		unit_selection->in_placement = false;
		if (!unit_selection->is_enemy && unit_selection->unit)
		{
			unit_selection->ActivateUnit();
			// Keep cursor picking and the air/ground HUD layer in sync.
			unit_sel_land_preference = !unit_selection->unit->isAir();
		}
	}

	if (new_unit && new_unit->unit->sound_report)
		new_unit->PlayReport();

	// optional map scroll to the unit position
	if (scroll_to)
		ScrollToUnit(unit_selection);

	// return new selection
	return(unit_selection);
}

// check if unit was selected and eventually clear flag
int SpellMap::UnitChanged(int clear)
{
	int was_selected = unit_selection_mod;
	if (clear)
		unit_selection_mod = false;
	return(was_selected);
}

// get unit at cursor position
MapUnit* SpellMap::GetCursorUnit(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// find selection tiles
	auto msel = GetSelections(scroll);

	// no selection?
	if (!msel.size() || !msel[0].IsSelected())
		return(NULL);
	auto& pos = msel[0];

	MapUnit* cur_unit = NULL;
	for (auto* unit : units)
	{
		if (unit->coor != pos)
			continue;
		if (unit->isDead())
			continue;
		// An undiscovered stacked air/ground enemy must not mask a known contact.
		if (isGameMode() && unit->is_enemy &&
			(unit->hide || (!show_map_cheat && unit->is_visible < 2)))
			continue;
		if (!cur_unit || !unit->unit->isAir() == unit_sel_land_preference)
			cur_unit = unit;
	}
	if (!isGameMode())
	{
		for (auto& evt : events->GetEvents())
			for (auto& unit : evt->units)
			{
				if (unit.unit->coor != pos)
					continue;
				if (!cur_unit || !unit.unit->unit->isAir() == unit_sel_land_preference)
					cur_unit = unit.unit;
			}
	}
	return(cur_unit);
}

// Group-mode unit picking follows the EN shortcut contract rather than the
// ordinary air/land selection preference: normal LMB picks the land unit on a
// stacked square (falling back to air), Shift+LMB explicitly picks the air unit.
MapUnit* SpellMap::GetGroupCursorUnit(bool air_only, TScroll* scroll)
{
	if (!scroll)
		scroll = &scroller;

	auto msel = GetSelections(scroll);
	if (msel.empty() || !msel[0].IsSelected())
		return nullptr;
	const MapXY pos = msel[0];

	MapUnit* land = nullptr;
	MapUnit* air = nullptr;
	for (auto* u : units)
	{
		if (!u || u->is_enemy || u->isDead() || u->coor != pos)
			continue;
		if (u->unit && u->unit->isAir())
			air = u;
		else
			land = u;
	}

	if (air_only)
		return air;
	return land ? land : air;
}

// get currently selected unit
MapUnit* SpellMap::GetSelectedUnit()
{
	return(unit_selection);
}


// set mission HUD enable state
int SpellMap::SetHUDstate(int state)
{
	int old_state = hud_enabled;
	hud_enabled = state;
	return(old_state);
}
// get mission HUD state
int SpellMap::GetHUDstate()
{
	return(hud_enabled);
}


// return top most HUD pixel y-coordinate in surface coordinates system
int SpellMap::GetHUDtop(int screen_x)
{
	if (!hud_enabled || screen_x < 0 || static_cast<size_t>(screen_x) >= pic_y_buffer.size())
		return hud_surface_height;
	const int top = pic_y_buffer[screen_x];
	return top < 0 ? hud_surface_height : top;
}

// render game mode HUD
int SpellMap::RenderHUD(uint8_t* buf, uint8_t* buf_end, int buf_x_size, MapXY* cursor, MapUnit* cursor_unit,
	int screen_width, int screen_height, std::function<void(void)> hud_buttons_cb)
{
	const int surf_x = screen_width;
	const int surf_y = screen_height;
	const int surf_x_origin = 0;
	const int surf_y_origin = 0;
	static int last_hud_state = -1;
	static MapUnit* last_cursor_unit = NULL;
	static MapUnit* last_selected_unit = NULL;
	static int last_can_heal = -1;
	static MapSprite* last_destructible = NULL;
	static bool last_enemy_turn_hud = false;

	if (!hud_enabled)
	{
		// is disabled: just clear HUD buttons		
		ClearHUDbuttons();
		if (hud_buttons_cb)
			hud_buttons_cb();
		last_hud_state = hud_enabled;
		return(0);
	}

	// destructible object selected?
	MapSprite* destructible = NULL;
	if (cursor->IsSelected() && tiles[ConvXY(cursor)].isTarget())
		destructible = &tiles[ConvXY(cursor)];

	auto& gres = spelldata->gres;
	auto& font = spelldata->font;
	SpellGraphicItem* img;
	int x_ofs, y_ofs;

	// right panel x-offset (with exception of unit icon and experience indicators)
	const int x_rpan = 336;
	// right panel x-offset for icon and experience
	const int x_rpan_icon = 579;

	// clear y-buffer (for finding top most pixel of HUD (for mouse area cutoff))
	pic_y_buffer.assign(screen_width, -1);

	// Render the original enemy-turn HUD (LISTA_1) while AI owns the turn.
	// The DOS game deliberately hid all unit/AP/action details during this phase.
	// Placement always owns the HUD until the player confirms all START
    // squares. Never replace its finish button with the AI-only LISTA_1.
    const bool enemy_turn_hud = isGameMode() && enemy_turn_running && !deployment_mode;
	img = (enemy_turn_hud && gres.wm_hud_enemy) ? gres.wm_hud_enemy : gres.wm_hud;
	x_ofs = surf_x_origin + (std::max)(0, (surf_x - img->x_size) / 2);
	y_ofs = surf_y_origin + (std::max)(0, surf_y - img->y_size);
	img->Render(buf, buf_end, buf_x_size, x_ofs, y_ofs, false, pic_y_buffer.data());
	int hud_left = x_ofs;
	int hud_right = x_ofs + img->x_size;
	int hud_top = y_ofs;

	// render side fillings
	img = gres.wm_hud_sides;
	y_ofs = surf_y_origin + (std::max)(0, surf_y - img->y_size);
	x_ofs = hud_right;
	for (; x_ofs < surf_x_origin + surf_x; x_ofs += img->x_size)
		img->Render(buf, buf_end, buf_x_size, x_ofs, y_ofs, false, pic_y_buffer.data());
	if (x_ofs < surf_x)
		img->Render(buf, buf_end, buf_x_size, x_ofs, y_ofs, false, pic_y_buffer.data());
	x_ofs = hud_left - img->x_size;
	for (; x_ofs >= surf_x_origin; x_ofs -= img->x_size)
		img->Render(buf, buf_end, buf_x_size, x_ofs, y_ofs, false, pic_y_buffer.data());
	img->Render(buf, buf_end, buf_x_size, x_ofs, y_ofs, false, pic_y_buffer.data());

	// LISTA_1 is the complete original enemy-turn center HUD.  Do not render
	// selected/cursor unit data or interactive HUD buttons over it: AI selection
	// is an internal implementation detail and was hidden by the original game.
	if (enemy_turn_hud)
	{
		if (!last_enemy_turn_hud)
		{
			ClearHUDbuttons();
			if (hud_buttons_cb)
				hud_buttons_cb();
		}

		last_enemy_turn_hud = true;
		last_hud_state = hud_enabled;
		last_cursor_unit = NULL;
		last_selected_unit = NULL;
		last_can_heal = -1;
		last_destructible = NULL;
		return(0);
	}
	last_enemy_turn_hud = false;

	// During placement, the left panel is the next queued company,
	// even though that company has not appeared on the battlefield yet.
	MapUnit* hud_selected_unit = (deployment_mode && deployment_preview_unit)
		? deployment_preview_unit : unit_selection;

	// for left and right panels
	for (int pid = 0; pid < 2; pid++)
	{
		MapUnit* unit;
		int px_ref = 0;
		int ix_ref = 0;
		if (pid == 0 && hud_selected_unit)
			unit = hud_selected_unit;
		else if (pid == 1 && cursor_unit && !destructible)
		{
			unit = cursor_unit;
			px_ref = x_rpan;
			ix_ref = x_rpan_icon;
		}
		else if (pid == 1)
		{
			// no cursor unit: overlay right panel (when buttons active)
			img = gres.wm_hud_overlay;
			img->Render(buf, buf_end, buf_x_size, hud_left + 409, hud_top + 26);
			continue;
		}
		else
			continue;

		// render health bar
		//pos A: 118,54  size: 112,7
		//pos B: 454,54  size: 112,7
		//int men_max = unit->unit->cnt;
		//int men_active = unit->man;
		//int men_wound = unit->wounded;
		//int health_pix = men_active * 112 / men_max;
		//int wound_pix = (men_wound + men_active) * 112 / men_max;
		//for (int y = 0; y < 7; y++)
		//{
		//	memset(&buf[hud_left + px_ref + 118 + (hud_top + y + 54) * buf_x_size], 216, wound_pix);
		//	memset(&buf[hud_left + px_ref + 118 + (hud_top + y + 54) * buf_x_size], 235, health_pix);
		//}
		//// pos a: 133,61
		//font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 133, hud_top + 61, string_format("%02d", men_max), 216, 254, SpellFont::RIGHT_DOWN);
		//// pos a: 168,61
		//font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 168, hud_top + 61, string_format("%02d", men_active), 235, 254, SpellFont::RIGHT_DOWN);
		//// pos a: 204,61
		//font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 204, hud_top + 61, string_format("%02d", men_wound), 216, 254, SpellFont::RIGHT_DOWN);

		int men_max = unit->unit->cnt;
		int men_active = unit->man;
		int men_wound = unit->wounded;

		const auto healthBars = spellcross_health::GetBars(men_max, men_active,
            men_wound, unit->damage_remainder, 112);
        const int health_pix = healthBars.active;
        const int wound_pix = healthBars.present;

		for (int y = 0; y < 7; y++)
		{
			memset(&buf[hud_left + px_ref + 118 + (hud_top + y + 54) * buf_x_size], 216, wound_pix);
			memset(&buf[hud_left + px_ref + 118 + (hud_top + y + 54) * buf_x_size], 235, health_pix);
		}

		// render the 3 HUD numbers: total / active / wounded (or HP-style for single-man)
		font->Render(buf, buf_end, buf_x_size,
			hud_left + px_ref + 133, hud_top + 61,
			string_format("%02d", men_max), 216, 254, SpellFont::RIGHT_DOWN);

		font->Render(buf, buf_end, buf_x_size,
			hud_left + px_ref + 168, hud_top + 61,
			string_format("%02d", men_active), 235, 254, SpellFont::RIGHT_DOWN);

		font->Render(buf, buf_end, buf_x_size,
			hud_left + px_ref + 204, hud_top + 61,
			string_format("%02d", men_wound), 216, 254, SpellFont::RIGHT_DOWN);

		// pos a: 109,83
		int attack_light = unit->GetAttack(MapUnit::TARGET_TYPE::LIGHT);
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 109, hud_top + 83, string_format("%02d", attack_light), 232, 254, SpellFont::RIGHT_DOWN);
		if (pid == 0 && cursor_unit && cursor_unit->unit->isLight())
			RenderHUDrect(buf, buf_end, buf_x_size, hud_left + px_ref + 109 - 11, hud_top + 83, 27, 15, 253);

		// pos a: 145,83
		int attack_heavy = unit->GetAttack(MapUnit::TARGET_TYPE::ARMOR);
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 145, hud_top + 83, string_format("%02d", attack_heavy), 232, 254, SpellFont::RIGHT_DOWN);
		if (pid == 0 && cursor_unit && cursor_unit->unit->isArmored())
			RenderHUDrect(buf, buf_end, buf_x_size, hud_left + px_ref + 145 - 20, hud_top + 83, 37, 15, 253);

		// pos a: 181,83
		int attack_air = unit->GetAttack(MapUnit::TARGET_TYPE::AIR);
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 181, hud_top + 83, string_format("%02d", attack_air), 232, 254, SpellFont::RIGHT_DOWN);
		if (pid == 0 && cursor_unit && cursor_unit->unit->isAir())
			RenderHUDrect(buf, buf_end, buf_x_size, hud_left + px_ref + 181 - 20, hud_top + 83, 36, 15, 253);

		// pos a: 216,83
		int defense = unit->GetDefence();
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 216, hud_top + 83, string_format("%02d", defense), 232, 254, SpellFont::RIGHT_DOWN);
		if (pid == 1 && cursor_unit)
			RenderHUDrect(buf, buf_end, buf_x_size, hud_left + px_ref + 216 - 14, hud_top + 83, 31, 15, 253);




		// render dig level
		const struct { int x; int y; } dig_level[6] = { {97,79},{102,77},{106,73},{108,68},{109,63},{109,58} };
		
		int dig_count = (std::max)(0, (std::min)(unit->dig_level, 6));
		for (int k = 0; k < dig_count; k++)
		{
			auto pos = &dig_level[k];
			gres.yellow_led_on->Render(buf, buf_end, buf_x_size, hud_left + px_ref + pos->x, hud_top + pos->y);
		}

		// render unit experience
		// pos A: 5,77  size: 51,2
		int skill_fraction_pix = 0;
		if (unit->experience_level > 0 && unit->experience_level < 12)
		{
			int skill_frac_base = unit->unit->GetExperiencePts(unit->experience_level);
			int skill_frac_next = unit->unit->GetNextExperiencePts(unit->experience_level);
			if (skill_frac_next > skill_frac_base)
			{
				const auto xp = std::clamp(unit->experience, skill_frac_base, skill_frac_next);
				skill_fraction_pix = static_cast<int>(
					51LL * (xp - skill_frac_base) / (skill_frac_next - skill_frac_base));
			}
		}
		for (int y = 0; y < 2; y++)
			memset(&buf[hud_left + ix_ref + 5 + (hud_top + y + 77) * buf_x_size], 235, (std::min)((std::max)(skill_fraction_pix, 1), 51));

		const struct { int x; int y; } exp_mark[2][12] = { {	{1,81},{11,81},{21,81},{31,81},{41,81},{51,81},
															{1,90},{11,90},{21,90},{31,90},{41,90},{51,90}},
														 {	{580,81},{590,81},{600,81},{610,81},{620,81},{630,81},
															{580,90},{590,90},{600,90},{610,90},{620,90},{630,90}} };
		int skill_level = unit->experience_level;
		for (int k = 0; k < skill_level; k++)
			gres.wm_exp_mark->Render(buf, buf_end, buf_x_size, hud_left + exp_mark[pid][k].x, hud_top + exp_mark[pid][k].y);

		// render morale
		// pos A: 73,82  size: 6,48
		// pos B: 402,82  size: 6,48
		double morale = unit->morale;
		int morale_pix = (int)(morale * 48 / 100);
		for (int y = 0; y < morale_pix; y++)
			memset(&buf[hud_left + px_ref + 73 + (hud_top + 82 - y) * buf_x_size], 196, 6);
		// pos a: 75,70
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 75, hud_top + 70, string_format("%02.0f", morale), 252, 254, SpellFont::RIGHT_DOWN);

		// render action points
		// pos A: 81,70  size: 6,44
		// pos B: 417,70  size: 6,44
		int ap_max = unit->GetMaxAP();
		int ap = unit->action_points;
		int ap_pix = ap * 44 / ap_max;
		for (int y = 0; y < ap_pix; y++)
			memset(&buf[hud_left + px_ref + 81 + (hud_top + 70 - y) * buf_x_size], 228, 6);
		// pos a: 83,56
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 83, hud_top + 56, string_format("%02d", ap), 230, 254, SpellFont::RIGHT_DOWN);

		// fire count bar
		const struct { int x; int y; } fire_pos[6] = { {88,52},{88,47},{88,42},{88,37},{88,32},{88,27} };
		int ap_left = 0;
		if (cursor->IsSelected() && unit_range->ap_left[ConvXY(cursor)] >= 0)
			ap_left = unit_range->ap_left[ConvXY(cursor)];
		int fire_count = unit->GetFireCount();
		int max_fire_count = unit->GetMaxFireCount();
		for (int k = 0; k < max_fire_count; k++)
		{
			auto pos = &fire_pos[k];
			if (k < fire_count)
				gres.red_led_on->Render(buf, buf_end, buf_x_size, hud_left + px_ref + pos->x, hud_top + pos->y);
			else
				gres.red_led_off->Render(buf, buf_end, buf_x_size, hud_left + px_ref + pos->x, hud_top + pos->y);
		}

		// render state text
		// pos: 244,77  size: 150,16
		if ((pid == 0 && !cursor_unit) || (pid == 1 && hud_selected_unit))
			font->Render(buf, buf_end, buf_x_size, hud_left + 244, hud_top + 77, 150, 16, string_format("ab: %d / attack: %d", ap_left, fire_count), 232, 254, SpellFont::DIAG2);

		// render unit icon
		// pos a: 1,23  size: 60x50
		// pos b: 579,23  size: 60x50
		unit->unit->icon_glyph->Render(buf, buf_end, buf_x_size, hud_left + ((pid == 0) ? (1) : (579)), hud_top + 23);

		// The information panel identifies the commander carried by this unit.
		// Formation membership is shown separately on the battlefield plate.
		// pos a: 48,25
		// pos b: 626,25
		const auto host_mask = unit->formation_commander_mask;
		int command_level = unit->is_commander ? 1 : 0;
		if (host_mask & 0x04)
			command_level = 3;
		else if (host_mask & 0x02)
			command_level = 2;
		else if (host_mask & 0x01)
			command_level = 1;
		if (command_level && gres.wm_form[command_level - 1])
			gres.wm_form[command_level - 1]->Render(buf, buf_end, buf_x_size, hud_left + ix_ref + 48, hud_top + 25);

		// render freeze mark
		// pos a: 13,5
		// pos b: 593,5
		int freeze_mark = unit->freeze_turns > 0;
		if (freeze_mark)
			gres.wm_freeze->Render(buf, buf_end, buf_x_size, hud_left + ix_ref + (pid == 1) + 13, hud_top + 5);

		// render paralysed mark
		// pos a: 36,5
		// pos b: 616,5
		int paralyze_mark = unit->paralyze_turns > 0;
		if (paralyze_mark)
			gres.wm_paralyze->Render(buf, buf_end, buf_x_size, hud_left + ix_ref + (pid == 1) + 36, hud_top + 5);

		// render unit name
		// pos a: 95,25   size: 137,16
		string name = unit->name;
		if (name.empty())
			name = unit->unit->name; // show default unit name if no explicit provided
		font->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 95, hud_top + 28, 137, 16, name, 232, 254, SpellFont::DIAG2);

		// render unit ID
		if (!isGameMode())
		{
			std::string id_str = string_format("#%d", unit->id);
			if (spelldata->font7)
				spelldata->font7->Render(buf, buf_end, buf_x_size, hud_left + px_ref + 95 + 137, hud_top + 28, id_str, 252, 254, SpellFont::FontShadow::DIAG, SpellFont::FontAlign::RIGHT);
		}
	}

	// destructible object selected?
	if (destructible)
	{
		// yaha: render object info
		auto spec_obj = destructible->GetDestructible()->destructible;
		string name = spec_obj->name;
		font->Render(buf, buf_end, buf_x_size, hud_left + 415, hud_top + 26, name, 232, 254, SpellFont::DIAG2);

		int hp = spellcross_tactical::DestructibleHealthPercent(destructible->hp, spec_obj->hp);
		int stat_pos = font->Render(buf, buf_end, buf_x_size, hud_left + 415 + 5, hud_top + 26 + 16, "Object state: ", 234, 254, SpellFont::DIAG2);
		font->Render(buf, buf_end, buf_x_size, stat_pos, hud_top + 26 + 16, string_format("%d%%", hp), 232, 254, SpellFont::DIAG2);

		int def = spec_obj->defence;
		int def_pos = font->Render(buf, buf_end, buf_x_size, hud_left + 415 + 5, hud_top + 26 + 2 * 16, "Defence: ", 234, 254, SpellFont::DIAG2);
		font->Render(buf, buf_end, buf_x_size, def_pos, hud_top + 26 + 2 * 16, string_format("%d", def), 232, 254, SpellFont::DIAG2);
	}


	// can unit heal?
	int can_heal = 0;
	if (hud_selected_unit)
		can_heal = !hud_selected_unit->is_enemy && hud_selected_unit->isActive() &&
			hud_selected_unit->CanHeal();

	// modify HUD buttons?
	int state_changed = isRenderSurfModified() || cursor_unit != last_cursor_unit || hud_selected_unit != last_selected_unit || hud_enabled != last_hud_state ||
		last_can_heal != can_heal || last_destructible != destructible;

	if (state_changed && hud_buttons_cb)
	{
		t_xypos btn_top[4] = { {246,26},{246 + 36,26},{246 + 36 * 2,26},{246 + 36 * 3,26} };
		t_xypos btn_right[8] = { {413,29},{449,29},{485,29},{534,29}, {413,63},{449,63},{485,63},{534,63} };
		t_xypos hud_origin = { hud_left, hud_top };

		// invalidate but keep old buttons
		ClearHUDbuttons(true);

		if (deployment_mode)
		{
			// In the DOS game the third TOP slot (normally a special action) is
			// the flashing "UKONCEN" button. It is NOT the end-turn icon in
			// the right-side panel. Keep the first two native cycling glyphs.
			CreateHUDbutton(gres.wm_glyph_next_unused, hud_origin, btn_top[0],
				buf, buf_end, buf_x_size, HUD_ACTION_DEPLOY_NEXT_UNIT, NULL, NULL);
			CreateHUDbutton(gres.wm_glyph_next, hud_origin, btn_top[1],
				buf, buf_end, buf_x_size, HUD_ACTION_DEPLOY_NEXT_UNIT, NULL, NULL);
			// Keep the clickable control alive through both flashing phases.
			// Only the native glyph changes; mouse-up must never be lost.
			if (gres.wm_glyph_end_placement)
				CreateHUDbutton(deployment_blink_visible ? gres.wm_glyph_end_placement : nullptr,
					hud_origin, btn_top[2], buf, buf_end, buf_x_size,
					HUD_ACTION_DEPLOY_FINISH, NULL, NULL);
		}
		else
		{
			CreateHUDbutton(gres.wm_glyph_next_unused, hud_origin, btn_top[0], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDnextUnfinishedUnit, this), NULL);
			CreateHUDbutton(gres.wm_glyph_next, hud_origin, btn_top[1], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDnextUnit, this), NULL);
		}

		if (!deployment_mode && hud_selected_unit && hud_selected_unit->unit->hasSpecAction())
		{
			// render middle buttons (unit actions)
			int can_do_action = hud_selected_unit->CanSpecAction();
			if (hud_selected_unit->unit->isActionTurretDown() || hud_selected_unit->unit->isActionTurretUp())
				CreateHUDbutton(hud_selected_unit->unit->GetActionBtnGlyph(), hud_origin, btn_top[2], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDturretToggle, this), NULL, !can_do_action);
			else if (hud_selected_unit->unit->isActionToggleRadar())
				CreateHUDbutton(hud_selected_unit->unit->GetActionBtnGlyph(hud_selected_unit->radar_up), hud_origin, btn_top[2], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDradarToggle, this), NULL, !can_do_action);
			else if (hud_selected_unit->unit->isActionLand() || hud_selected_unit->unit->isActionTakeOff())
				CreateHUDbutton(hud_selected_unit->unit->GetActionBtnGlyph(), hud_origin, btn_top[2], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDairLandTakeOff, this), NULL, !can_do_action);
			else if (hud_selected_unit->unit->isActionToFortres() || hud_selected_unit->unit->isActionFromFortres())
				CreateHUDbutton(hud_selected_unit->unit->GetActionBtnGlyph(), hud_origin, btn_top[2], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDfortresToggle, this), NULL, !can_do_action);
			else if (hud_selected_unit->unit->isActionCreateUnit())
				CreateHUDbutton(hud_selected_unit->unit->GetActionBtnGlyph(), hud_origin, btn_top[2], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDcreateUnit, this), NULL, !can_do_action);
		}

		if (!deployment_mode && hud_selected_unit)
			CreateHUDbutton(gres.wm_glyph_heal, hud_origin, btn_top[3], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDhealUnit, this), NULL, !can_heal);

		if (!cursor_unit && !destructible)
		{
			// no unit under cursor: render 8 buttons in the right panel
			CreateHUDbutton(gres.wm_glyph_map, hud_origin, btn_right[0], buf, buf_end, buf_x_size, HUD_ACTION_MINIMAP, NULL, NULL);
			CreateHUDbutton((unit_sel_land_preference) ? (gres.wm_glyph_ground) : (gres.wm_glyph_air), hud_origin, btn_right[1], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDswitchAirLand, this), NULL);
			CreateHUDbutton(gres.wm_glyph_goto_unit, hud_origin, btn_right[2], buf, buf_end, buf_x_size, HUD_ACTION_UNITS, NULL, NULL);
			if (!deployment_mode)
				CreateHUDbutton(gres.wm_glyph_end_turn, hud_origin, btn_right[3],
					buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDswitchEndTurn, this), NULL);

			CreateHUDbutton(gres.wm_glyph_unit_info, hud_origin, btn_right[4], buf, buf_end, buf_x_size, 0, bind(&SpellMap::OnHUDswitchUnitHUD, this), NULL);
			CreateHUDbutton(gres.wm_glyph_info, hud_origin, btn_right[5], buf, buf_end, buf_x_size, HUD_ACTION_INFO, NULL, NULL);
			CreateHUDbutton(gres.wm_glyph_options, hud_origin, btn_right[6], buf, buf_end, buf_x_size, HUD_ACTION_MAP_OPTIONS, NULL, NULL);
			CreateHUDbutton(gres.wm_glyph_retreat, hud_origin, btn_right[7], buf, buf_end, buf_x_size, HUD_ACTION_RETREAT, NULL, NULL);
		}

		// cleanup leftover buttons
		CleanupInvalidHUDbuttons();

		// update GUI buttons
		hud_buttons_cb();
	}

	// store last units for change detection
	last_hud_state = hud_enabled;
	last_cursor_unit = cursor_unit;
	last_selected_unit = hud_selected_unit;
	last_can_heal = can_heal;
	last_destructible = destructible;



	return(0);
}

// render simple rectangle frame
int SpellMap::RenderHUDrect(uint8_t* buf, uint8_t* buf_end, int buf_x_size, int x1, int y1, int w, int h, uint8_t color)
{
	if (&buf[x1 + y1 * buf_x_size] >= buf_end || &buf[x1 + w - 1 + (y1 + h - 1) * buf_x_size] >= buf_end)
		return(1);
	memset(&buf[x1 + y1 * buf_x_size], color, w);
	memset(&buf[x1 + (y1 + h - 1) * buf_x_size], color, w);
	for (int y = y1 + 1; y < y1 + h - 1; y++)
	{
		buf[x1 + 0 + y * buf_x_size] = color;
		buf[x1 + w - 1 + y * buf_x_size] = color;
	}
	return(0);
}

// HUD button event handlers
void SpellMap::OnHUDnextUnit()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty())
		return;
	if (units.empty())
		return;

	int start_idx = -1;
	for (int uid = 0; uid < (int)units.size(); uid++)
	{
		if (units[uid] == unit_selection)
		{
			start_idx = uid;
			break;
		}
	}

	for (int step = 1; step <= (int)units.size(); step++)
	{
		int uid = (start_idx + step) % (int)units.size();
		auto* candidate = units[uid];
		if (!candidate || candidate->is_enemy || candidate->panic_turns > 0)
			continue;
		SelectUnit(candidate);
		return;
	}
}
void SpellMap::OnHUDnextUnfinishedUnit()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty())
		return;
	InvalidateHUDbuttons();
}
void SpellMap::OnHUDswitchAirLand()
{
	if (enemy_turn_running || panic_turn_running || reaction_fire_active ||
		!reaction_fire_queue.empty() || group_move_active)
		return;
	unit_sel_land_preference = !unit_sel_land_preference;
	// The original air/ground switch controls which layer is picked. On a
	// stacked friendly hex, switch the current unit immediately as well.
	if (isGameMode() && unit_selection && !unit_selection->is_enemy &&
		unit_selection->coor.IsSelected())
	{
		for (auto* candidate = Lunit[ConvXY(unit_selection->coor)]; candidate; candidate = candidate->next)
		{
			if (candidate != unit_selection && candidate->unit && !candidate->is_enemy &&
				!candidate->isDead() && candidate->panic_turns <= 0 &&
				static_cast<bool>(candidate->unit->isAir()) != static_cast<bool>(unit_sel_land_preference))
			{
				SelectUnit(candidate);
				break;
			}
		}
	}
	InvalidateHUDbuttons();
}
void SpellMap::OnHUDswitchUnitHUD()
{
	w_unit_hud = !w_unit_hud;
	InvalidateHUDbuttons();
}
void SpellMap::OnHUDswitchEndTurn()
{
	// Do not let player input advance phases while a scripted phase or defensive
	// fire sequence owns the tactical state machine.
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
        IsQuickGroupActionRunning())
		return;

	// End the player phase.  Do NOT finalize digging yet: Alliance units may
	// still spend their reserved AP on original-style defensive/reaction fire
	// during the enemy phase.  The full round is finalized in EndEnemyTurn().
	StartEnemyTurn();
}

// heal unit HUD button pressed
void SpellMap::OnHUDhealUnit()
{
	if (!isGameMode() || deployment_mode || group_move_active || enemy_turn_running ||
		panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
		IsQuickGroupActionRunning())
		return;
	auto unit = GetSelectedUnit();
	if (!unit || unit->is_enemy || !unit->isActive() || !unit->CanHeal())
		return;
	if (unit->Heal() > 0)
		RefreshIndividualUnitControls();
}
// turret toggle HUD button pressed
void SpellMap::OnHUDturretToggle()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
        IsQuickGroupActionRunning())
		return;
	auto unit = GetSelectedUnit();
	if (!unit)
		return;
    StartTurretAction(unit);
}

void SpellMap::StartTurretAction(MapUnit* unit)
{
	// reduce AP
	unit->action_points -= unit->unit->action_ap;

	// play action sound
	unit->PlayAction();

	if (unit->unit->isActionTurretDown())
	{
		// hide turret:
		unit->action_state = MapUnit::ACTION_STATE::TURRET_DOWN;
	}
	else
	{
		// show turret:
		unit->action_state = MapUnit::ACTION_STATE::TURRET_FINISH;
	}
	unit->ResetTurnsCounter();
}

// radar toggle HUD button pressed
void SpellMap::OnHUDradarToggle()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
        IsQuickGroupActionRunning())
		return;
	auto unit = GetSelectedUnit();
	if (!unit)
		return;
    StartRadarAction(unit);
}

void SpellMap::StartRadarAction(MapUnit* unit)
{
	// reduce AP
	unit->action_points -= unit->unit->action_ap;

	// play action sound
	unit->PlayAction();

	// go to animation state	
	unit->in_animation = unit->unit->gr_action;
	unit->frame_stop = unit->unit->action_fsu_frames;
	unit->azimuth = unit->in_animation->GetAnimAzim(unit->unit->gr_base->GetStaticAngle(unit->azimuth));

	// initiate animation
	if (unit->radar_up)
	{
		// hide radar:
		unit->frame = unit->frame_stop - 1;
		unit->action_state = MapUnit::ACTION_STATE::RADAR_DOWN;
	}
	else
	{
		// show radar:
		unit->frame = 0;
		unit->action_state = MapUnit::ACTION_STATE::RADAR_UP;
	}
	unit->ResetTurnsCounter();
}

// aircraft land/takeoff HUD button pressed
void SpellMap::OnHUDairLandTakeOff()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
        IsQuickGroupActionRunning())
		return;
	auto unit = GetSelectedUnit();
	if (!unit)
		return;
    StartAirAction(unit);
}

void SpellMap::StartAirAction(MapUnit* unit)
{
	// reduce AP
	unit->action_points -= unit->unit->action_ap;

	// play action sound
	unit->PlayAction();

	// initiate animation
	if (unit->unit->isAir())
	{
		// land:
		unit->altitude = 100;
		unit->action_state = MapUnit::ACTION_STATE::AIR_LAND;
	}
	else
	{
		// take off:
		auto target = spelldata->units->GetUnit(unit->unit->action_params[2]);
		unit->MorphUnit(target);
		unit->altitude = 0;
		unit->action_state = MapUnit::ACTION_STATE::AIR_TAKEOFF;
	}

	// go to animation state	
	unit->in_animation = unit->unit->gr_base;
	unit->frame_stop = unit->in_animation->anim.frames;
	unit->frame = 0;
	unit->azimuth = unit->in_animation->GetAnimAzim(unit->in_animation->GetStaticAngle(unit->azimuth));

	unit->ClearDigLevel();
	unit->ResetTurnsCounter();
}

// switch to/from fortres HUD button callback
void SpellMap::OnHUDfortresToggle()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
        IsQuickGroupActionRunning())
		return;
	auto unit = GetSelectedUnit();
	if (!unit)
		return;
    StartFortressAction(unit);
}

void SpellMap::StartFortressAction(MapUnit* unit)
{
	// reduce AP
	unit->action_points -= unit->unit->action_ap;

	// play action sound
	unit->PlayAction();

	// initiate animation
	if (unit->unit->isActionToFortres())
	{
		// morph to fortress:
		unit->in_animation = unit->unit->gr_action;
		unit->frame_stop = unit->unit->action_fsu_frames;
		unit->frame = 0;
		unit->azimuth = unit->in_animation->GetAnimAzim(unit->unit->gr_base->GetStaticAngle(unit->azimuth));
		unit->action_state = MapUnit::ACTION_STATE::TO_FORT;
	}
	else
	{
		// morph from fortress:
		unit->frame = unit->frame_stop - 1;
		unit->action_state = MapUnit::ACTION_STATE::FROM_FORT_TURRET;
	}

	unit->ResetTurnsCounter();
}

// create new unit HUD button pressed
void SpellMap::OnHUDcreateUnit()
{
	if (group_move_active || enemy_turn_running || panic_turn_running || reaction_fire_active || !reaction_fire_queue.empty() ||
        IsQuickGroupActionRunning())
		return;
	auto unit = GetSelectedUnit();
	if (!unit)
		return;

	// unly one child unit allowed
	if (unit->child)
		return;

	// reduce AP
	unit->action_points -= unit->unit->action_ap;

	// play action sound
	unit->PlayAction();

	// init animation
	unit->in_animation = unit->unit->gr_action;
	unit->frame_stop = unit->unit->action_fsu_frames;
	unit->frame = 0;
	unit->azimuth = unit->in_animation->GetAnimAzim(unit->unit->gr_base->GetStaticAngle(unit->azimuth));
	unit->action_state = MapUnit::ACTION_STATE::CREATE_UNIT;

	unit->ResetTurnsCounter();
}

// clear all HUD buttons (or invalidate only)
void SpellMap::ClearHUDbuttons(bool only_invalidate)
{
	if (only_invalidate)
	{
		for (auto& btn : hud_buttons)
			btn->Invalidate();
	}
	else
	{
		for (auto& btn : hud_buttons)
			delete btn;
		hud_buttons.clear();
	}
}
// cleanup invalidated HUD buttons
void SpellMap::CleanupInvalidHUDbuttons()
{
	for (int pid = hud_buttons.size() - 1; pid >= 0; pid--)
	{
		auto btn = hud_buttons[pid];
		if (btn->IsValid())
			continue;
		delete btn;
		hud_buttons.erase(hud_buttons.begin() + pid);
	}
}

// get list of HUD button
vector<SpellBtnHUD*>* SpellMap::GetHUDbuttons()
{
	return(&hud_buttons);
}
// get HUD button by id (assigned by GUI)
SpellBtnHUD* SpellMap::GetHUDbutton(int id)
{
	for (auto& btn : hud_buttons)
		if (btn->wx_id == id)
			return(btn);
	return(NULL);
}
// sets flag for refresh of HUD button in next render
void SpellMap::InvalidateHUDbuttons()
{
	surf_modified = true;
}
// create new HUD button
SpellBtnHUD* SpellMap::CreateHUDbutton(SpellGraphicItem* glyph, t_xypos& hud_pos, t_xypos& pos, uint8_t* buf, uint8_t* buf_end, int buf_x_size,
	int action_id, std::function<void(void)> cb_press, std::function<void(void)> cb_hover, int disabled_glyph)
{
	int x_pos = hud_pos.x + pos.x;
	int y_pos = hud_pos.y + pos.y;

	// button base graphics
	SpellGraphicItem* btn_gr_states[3] = { spelldata->gres.wm_btn_idle, spelldata->gres.wm_btn_hover, spelldata->gres.wm_btn_press };

	// for each button state:
	int x_size;
	int y_size;
	uint8_t* surf[3];
	for (int sid = 0; sid < 3; sid++)
	{
		auto* grb = btn_gr_states[sid];
		x_size = grb->x_size + grb->x_ofs;
		y_size = grb->y_size + grb->y_ofs;

		// make button background from current surface (wxWidgets cannot render semitransparents)
		surf[sid] = new uint8_t[x_size * y_size];
		std::memset(surf[sid], 0, x_size * y_size);
		const int height = static_cast<int>((buf_end - buf) / buf_x_size);
		const int first_x = (std::max)(0, x_pos);
		const int last_x = (std::min)(buf_x_size, x_pos + x_size);
		if (first_x < last_x)
			for (int y = 0; y < y_size; ++y)
				if (y_pos + y >= 0 && y_pos + y < height)
					std::memcpy(&surf[sid][y * x_size + first_x - x_pos],
						&buf[(y_pos + y) * buf_x_size + first_x], last_x - first_x);

		// render button base
		grb->Render(surf[sid], &surf[sid][x_size * y_size], x_size, 0, 0);

		// render overlay button glyph
		if (glyph)
			glyph->Render(surf[sid], &surf[sid][x_size * y_size], x_size, 0, (sid == 2) * 2, disabled_glyph);
	}

	// HUD controls are separate wxWidgets bitmaps, not part of the map's RGB output.
	// Use the same NightMission transform for idle, hover and pressed states.
	spellcross_night::Palette night_button_palette;
	const auto* button_palette = spellcross_night::SelectPalette(terrain->pal, night_button_palette, params.is_night);

	// try to find old button with matching position so we can override it
	SpellBtnHUD* btn = NULL;
	for (auto& cbtn : hud_buttons)
		if (cbtn->PositionMatch(x_pos, y_pos, x_size, y_size))
		{
			btn = cbtn;
			btn->Make(x_pos, y_pos, x_size, y_size, &button_palette[0][0], surf[0], surf[1], surf[2], action_id, cb_press, cb_hover);
			break;
		}
	if (!btn)
	{
		// create new button if not existed before
		btn = new SpellBtnHUD(x_pos, y_pos, x_size, y_size, &button_palette[0][0], surf[0], surf[1], surf[2], action_id, cb_press, cb_hover);
		hud_buttons.push_back(btn);
	}

	// store enabled/disabled state to block button press
	btn->is_disabled = disabled_glyph;

	// loose buffers
	for (int sid = 0; sid < 3; sid++)
		delete[] surf[sid];

	return(btn);
}


// ----------------------------------------------------------------------------
// Unit View/Attack Ranging Stuff (uses thread, so carefuly handle race conditions!)
// ----------------------------------------------------------------------------
SpellMap::ViewRange::ViewRange(SpellMap* map)
{
	this->map = map;

	was_new_contact = false;

	// Publish initialized control fields before starting the view worker.
	// The constructor immediately submits initial mask/visibility work.
	state = ThreadCtrl::IDLE;
	is_halted = true;
	was_halted = 1;
	thread = new std::thread(&SpellMap::ViewRange::Worker, this);

	// make initial z-mask map
	PrepareUnitsViewMask(true);
	ClearUnitsView(ClearMode::RESET, true);

	// init attack range
	AttackRangeInit();

	// worker allowed to do stuff
	is_halted = true;
	was_halted = 1;
}
SpellMap::ViewRange::~ViewRange()
{
	// terminate thread
	ctrl_lock.lock();
	state = EXIT;
	ctrl_lock.unlock();
	thread->join();
	delete thread;

	ClearTasks();
}

// clear all pending tasks in queue, current task may still be running (thread safe)
void SpellMap::ViewRange::ClearTasks()
{
	ctrl_lock.lock();
	while (!pending.empty())
		pending.pop_front();
	ctrl_lock.unlock();
}

// lock/release result variables (use when accessing ranging results outside ranging functions)
void SpellMap::ViewRange::ResultLock(bool lock)
{
	if (lock)
		result_lock.lock();
	else
		result_lock.unlock();
}

// is worker ready to process next command (IDLE?)
int SpellMap::ViewRange::isIdle()
{
	// Worker publishes its state and deque under ctrl_lock; an atomic state
	// alone does NOT make inspecting std::deque concurrently safe.
	std::lock_guard<std::mutex> guard(ctrl_lock);
	return state == ThreadCtrl::IDLE && pending.empty();
}

// wait to idle state (thread safe), optional stop, optional lock of new tasks
int SpellMap::ViewRange::WaitIdle()
{
	if (is_halted)
		return(1);

	// Never silently proceed while a worker is still using map/unit memory.
	// Report prolonged waits, without spamming a 10ms frame-by-frame log.
	auto next_warning = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!isIdle())
	{
		if (std::chrono::steady_clock::now() >= next_warning)
		{
			spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
				"ViewRange::WaitIdle waiting >5s (possible stalled visibility task)");
			next_warning = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		}
		std::this_thread::sleep_for(1ms);
	}
	return(0);
}
// wait to finish tasks, then lock addition of new tasks
/*void SpellMap::ViewRange::Lock()
{
	WaitIdle(false,true);
}*/
// unlock new tasks
/*void SpellMap::ViewRange::Unlock()
{
	queue_lock.unlock();
}*/
// halt execution of tasks, use it when changing anything in map arrays (map, units, events, ...)
//  optional clear_tasks=true will remove pending tasks from queue
//  returns previous state so it can be resumed
bool SpellMap::ViewRange::Halt(bool clear_tasks)
{
	ctrl_lock.lock();
	was_halted++;
	is_halted = true;
	ctrl_lock.unlock();

	// Do not free map/unit data while a view worker is still reading it.
	const auto start = std::chrono::steady_clock::now();
	bool warned = false;
	while (state == ThreadCtrl::BUSY)
	{
		if (!warned && std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
		{
			spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
				"ViewRange::Halt waiting over 5s for busy worker");
			warned = true;
		}
		std::this_thread::sleep_for(1ms);
	}

	if (clear_tasks)
		ClearTasks();

	return(was_halted);
}
// resume execution of tasks after Halt(), optional resume=false will restore state before Halt()
void SpellMap::ViewRange::Resume(bool resume)
{
	ctrl_lock.lock();
	if (resume)
	{
		is_halted = false;
		was_halted = 0;
	}
	else
	{
		// Halt() can be nested (e.g. unit deletion while another view task
		// is paused). Do not collapse the nesting counter to a boolean:
		// releasing one layer must not restart the worker prematurely.
		if (was_halted > 0)
			--was_halted;
		is_halted = was_halted > 0;
	}
	ctrl_lock.unlock();
}

// stop all pending calculations (thread safe)
/*void SpellMap::ViewRange::Stop()
{
	if(isIdle())
		return;

	// terminate pending operations and wait to idle
	WaitIdle(true, true);
	ClearTasks();
	Unlock();
}*/





// creates height map for unit view&fire range calculation, call this whenever map static content changes (destroyed walls), thread safe
int SpellMap::ViewRange::PrepareUnitsViewMask(bool immediate)
{
	// optional stop pending calculations
	if (immediate)
	{
		// cleanup pending tasks
		Halt(true);
	}

	// add task
	queue_lock.lock();
	ctrl_lock.lock();
	pending.emplace_back((MapUnit*)NULL, ClearMode::NONE, Action::MASK, false);
	ctrl_lock.unlock();
	queue_lock.unlock();

	// optional wait to finish
	if (immediate)
	{
		Resume();
		WaitIdle();
	}

	return(0);
}
// core function to be called from Worker() thread
int SpellMap::ViewRange::PrepareUnitsViewMaskCore()
{
	// allocate mask
	const int tile_size = VIEW_MASK_GRID;
	view_mask_x_size = (map->x_size) * tile_size + tile_size / 2 + 2;
	view_mask_y_size = (map->y_size + 1) * (tile_size / 2) + 2;
	if (!view_mask.size())
	{
		view_map.assign(view_mask_x_size * view_mask_y_size, 0);
		view_mask.assign(view_mask_x_size * view_mask_y_size, 0);
		view_mask_0.assign(view_mask_x_size * view_mask_y_size, 0);
	}

	// render mask
	for (int y = 0; y < map->y_size; y++)
	{
		for (int x = 0; x < map->x_size; x++)
		{
			int mxy = map->ConvXY(x, y);

			// tile origin (local coordinate system)
			int mxx = 1 + x * tile_size + (((y & 1) != 0) ? 0 : tile_size / 2);
			int myy = 1 + y * (tile_size / 2);

			// this tile L1 sprite
			Sprite* spr = map->tiles[mxy].L1;
			int flag = map->tiles[mxy].flags;

			// sprite origin (sprite coordinate system)
			double sxx = -40.0 + 0.5 * 80.0 / (tile_size - 1);
			double syy = -40.0 + 0.5 * 80.0 / (tile_size - 0);
			double ssx = 80.0 / (tile_size - 1);
			double ssy = 80.0 / (tile_size - 0);

			for (int n = 0; n < tile_size; n++)
			{
				for (int m = 0; m < tile_size - 1; m++)
				{
					if ((n < tile_size / 2 && m >= (tile_size / 2 - 1 - n) && m <= (tile_size / 2 - 1 + n)) || (n >= tile_size / 2 && m >= (n - tile_size / 2) && m <= (tile_size - 1 + tile_size / 2 - 1 - n)))
					{
						// get elevation of tile at this relative position
						double h = spr->GetTileZ(sxx + ssx * m, -(syy + ssy * n));
						// add terrain elevation
						h += map->tiles[mxy].elev * Sprite::TILE_ELEVATION;

						// store basic elevation (without objects)
						view_mask_0[mxx + m + (myy + n) * view_mask_x_size] = (unsigned)(std::max)(h, 0.0);
						view_map[mxx + m + (myy + n) * view_mask_x_size] = mxy;

						// include L2 objects to mask
						if (flag == 0x90)
						{
							// tree and stuff: elevate center part of tile
							const int rfrm = 1;
							if ((n >= rfrm + 1 && n < tile_size / 2 && m >= tile_size / 2 - 1 + rfrm - n && m <= tile_size / 2 - 1 - rfrm + n) ||
								(n >= tile_size / 2 && n <= tile_size - rfrm - 2 && m >= n - tile_size / 2 + rfrm - 0 && m <= tile_size - 1 + tile_size / 2 - 1 - n - (rfrm - 0)))
								h += 20.0;
						}
						else if (flag == 0x10 || flag == 0x20 || flag == 0x30)
						{
							// houses: elevete by hopefully height of object? this is unlear, but makes sense flag code is actual sprite z-size
							h += flag;
						}
						else if (flag == 0xA0 || flag == 0xB0 || flag == 0xC0 || flag == 0xD0 || flag == 0xE0 || flag == 0xF0)
						{
							// walls: full blocking
							if (n > 0 && n < tile_size - 1 && m > 0 && m < tile_size - 2)
								h += Sprite::TILE_ELEVATION;
						}
						view_mask[mxx + m + (myy + n) * view_mask_x_size] = (unsigned)(std::max)(h, 0.0);
					}
				}
			}
		}
	}
	return(0);
}

// render units view elevation map (mask) to bitmap (thread safe)
// do not forget destroy returned object!
wxBitmap* SpellMap::ViewRange::ExportUnitsViewZmap()
{
	// wait for valid data
	Halt();
	WaitIdle();
	ResultLock(true);
	Resume(false);

	// make raster for entire map
	wxBitmap* bmp = new wxBitmap(wxSize(view_mask_x_size, view_mask_y_size), 24);

	// get max Z
	int max_h = 0;
	for (auto& tile_h : view_mask)
		max_h = (std::max)(max_h, (int)tile_h);
	int gain = 65535 / max_h;

	// render 24bit RGB data to raw bmp buffer
	uint8_t* src = &view_mask[0];
	wxNativePixelData data(*bmp);
	wxNativePixelData::Iterator p(data);
	for (int y = 0; y < view_mask_y_size; y++)
	{
		uint8_t* scan = p.m_ptr;
		for (int x = 0; x < view_mask_x_size; x++)
		{
			uint8_t pix = (((uint32_t)*src * gain) >> 8);
			*scan++ = pix;
			*scan++ = pix;
			*scan++ = pix;
			src++;
		}
		p.OffsetY(data, 1);
	}

	ResultLock(false);

	return(bmp);
}

// get unit view map and mask <map tile ID, height>, where <x,y> are units_view...[] related coordinates (not equal to main render coordinates!)
tuple<int, int> SpellMap::ViewRange::GetUnitsViewMask(int x, int y, int plain_tile_id)
{
	int tile_id = view_map[x + y * view_mask_x_size];
	if (plain_tile_id == tile_id)
		return tuple(tile_id, view_mask_0[x + y * view_mask_x_size]);
	else
		return tuple(tile_id, view_mask[x + y * view_mask_x_size]);
}

// get unit view map/mask center coordinates <x,y,z> of tile (these are related to local units_vies... coordinates), the mxy or <x,y> are tile coordinates
tuple<int, int, int> SpellMap::ViewRange::GetUnitsViewTileCenter(MapXY mxy)
{
	return GetUnitsViewTileCenter(mxy.x, mxy.y);
}
tuple<int, int, int> SpellMap::ViewRange::GetUnitsViewTileCenter(int x, int y)
{
	// tile origin
	int mxx = 1 + x * VIEW_MASK_GRID + (((y & 1) != 0) ? 0 : VIEW_MASK_GRID / 2) + VIEW_MASK_GRID / 2;
	int myy = 1 + y * (VIEW_MASK_GRID / 2) + VIEW_MASK_GRID / 2;
	return tuple(mxx, myy, view_mask_0[mxx + myy * view_mask_x_size]);
}

// get unit view map/mask pixel coordinates <x,y,z> of tile (these are related to local units_vies... coordinates), the mxy or <x,y> are tile coordinates
vector<Txyz> SpellMap::ViewRange::GetUnitsViewTilePixels(MapXY mxy, int all)
{
	return(GetUnitsViewTilePixels(mxy.x, mxy.y, all));
}
vector<Txyz> SpellMap::ViewRange::GetUnitsViewTilePixels(int x, int y, int all)
{
	const int tile_size = VIEW_MASK_GRID;
	// tile origin
	int mxx = 1 + x * tile_size + (((y & 1) != 0) ? 0 : tile_size / 2);
	int myy = 1 + y * (tile_size / 2);

	// make list of all belonging pixels
	vector<Txyz> list;
	if (all)
	{
		list.reserve(tile_size * tile_size);
		for (int n = 0; n < tile_size; n++)
		{
			for (int m = 0; m < tile_size - 1; m++)
			{
				if ((n < tile_size / 2 && m >= (tile_size / 2 - 1 - n) && m <= (tile_size / 2 - 1 + n)) || (n >= tile_size / 2 && m >= (n - tile_size / 2) && m <= (tile_size - 1 + tile_size / 2 - 1 - n)))
				{
					list.emplace_back(mxx + m, myy + n, (int)(unsigned)view_mask_0[mxx + m + (myy + n) * view_mask_x_size]);
				}
			}
		}
	}
	else
	{
		// only selection of points (center + corners)
		list.reserve(5);
		list.emplace_back(mxx + tile_size / 2, myy + tile_size / 2, (int)(unsigned)view_mask_0[mxx + tile_size / 2 + (myy + tile_size / 2) * view_mask_x_size]);
		list.emplace_back(mxx + tile_size / 2, myy + 0, (int)(unsigned)view_mask_0[mxx + tile_size / 2 + (myy + 0) * view_mask_x_size]);
		list.emplace_back(mxx + tile_size / 2, myy + tile_size - 1, (int)(unsigned)view_mask_0[mxx + tile_size / 2 + (myy + tile_size - 1) * view_mask_x_size]);
		list.emplace_back(mxx + 0, myy + tile_size / 2, (int)(unsigned)view_mask_0[mxx + 0 + (myy + tile_size / 2) * view_mask_x_size]);
		list.emplace_back(mxx + tile_size - 2, myy + tile_size / 2, (int)(unsigned)view_mask_0[mxx + tile_size - 2 + (myy + tile_size / 2) * view_mask_x_size]);
	}
	return(list);
}


// immediate reset units view state to desired state (stops pending calculations first)
int SpellMap::ViewRange::ClearUnitsView(ClearMode clear, bool immediate)
{
	if (immediate)
	{
		// immediate mode
		Halt(true);
		ctrl_lock.lock();
		ResultLock(true);
		ClearUnitsViewCore(clear);
		ResultLock(false);
		ctrl_lock.unlock();
		Resume(false);
	}
	else
	{
		// task mode
		queue_lock.lock();
		ctrl_lock.lock();
		pending.emplace_back((MapUnit*)NULL, clear, Action::CLEAR, false);
		ctrl_lock.unlock();
		queue_lock.unlock();
	}

	return(0);
}
// reset units view state to desired state (core function without mutex locks to be called from Worker() only)
int SpellMap::ViewRange::ClearUnitsViewCore(ClearMode clear, std::vector<int>* p_view)
{
	// update result directly (default)?
	if (!p_view)
		p_view = &view;

	if (clear == ClearMode::RESET)
	{
		// all tiles to never seen state
		p_view->assign(map->x_size * map->y_size, 0);

		// no units seen yet
		for (auto& unit : map->units)
		{
			unit->was_seen = false;
			unit->is_visible = 0;
			unit->attack_contact_restore = -1;
		}
	}
	else if (clear == ClearMode::HIDE || clear == ClearMode::HIDE_ALL)
	{
		// all visible to seen, but not visible
		if (p_view->size() != map->x_size * map->y_size)
			p_view->assign(map->x_size * map->y_size, 0);
		for (auto& pos : *p_view)
			if (pos == 2)
				pos = 1;
	}
	if (clear == ClearMode::HIDE_UNITS || clear == ClearMode::HIDE_ALL || clear == ClearMode::HIDE_ENEMY)
	{
		if (p_view->size() != map->x_size * map->y_size)
			p_view->assign(map->x_size * map->y_size, 0);

		// hide units
		for (auto& unit : map->units)
			if (unit->is_visible > 1 && (clear != ClearMode::HIDE_ENEMY || unit->is_enemy) && p_view->at(map->ConvXY(unit->coor)) != 2)
				unit->is_visible = 1;
	}

	

	// HIDE is terrain-only. Every living allied radar is recalculated by
	// AddUnitsView/Worker with the same sight/contact rules as other units.
	// Do not inject a second radar radius here: that bypasses discovery,
	// ignores elevation and can leak an opposing radar into the player map.

	return(0);
}

// clear unread detected events
void SpellMap::ViewRange::ClearEvents(bool cleanup)
{
	if (cleanup)
		Halt(true);

	ResultLock(true);
	was_new_contact = false;
	event_list.clear();
	ResultLock(false);

	Resume(false);
}

// add unit to task list with filtering of duplicite tasks (thread safe)
int SpellMap::ViewRange::AddViewUnitTask(MapUnit* unit, ClearMode clear, bool rec_events, bool report_contact)
{
	queue_lock.lock();
	ctrl_lock.lock();
	for (int k = pending.size() - 1; k >= 0; k--)
	{
		auto* task = &pending.at(k);
		if (task->action != Action::NONE)
			break;
		if (!task->unit)
			continue;
		if (task->unit->id != unit->id)
			continue;
		if (task->unit->coor != unit->coor)
			continue;
		if (task->clear != clear)
			continue;
		// Keep event detection when merging with a pending view-only task.
		task->detect_events = task->detect_events || rec_events;
		task->report_contact = task->report_contact || report_contact;
		ctrl_lock.unlock();
		queue_lock.unlock();
		return(1);
	}
	// no dupla found: add task	
	pending.emplace_back(unit, clear, Action::NONE, rec_events);
	pending.back().report_contact = report_contact;
	ctrl_lock.unlock();
	queue_lock.unlock();

	return(0);
}

// calculate unit view range, returns true if new contact detected and returns activated events list (thread safe)
//  with events new_contact waits to complete operation
void SpellMap::ViewRange::AddUnitView(MapUnit* unit, ClearMode clear, int* new_contact, vector<SpellMapEventRec*>* events)
{
	// Allied visibility must trigger events even when results are collected later.
	AddViewUnitTask(unit, clear, map->isGameMode() && !unit->is_enemy, new_contact != nullptr);

	// wait for results?
	if (!new_contact && !events)
		return;

	int contact = WaitResults(events);
	if (new_contact)
		*new_contact = contact;
}

// calculate unit view (thread safe), immediate = true wait for result
int SpellMap::ViewRange::CalcAttackRange(MapUnit* unit, bool immediate)
{
	queue_lock.lock();
	ctrl_lock.lock();
	pending.emplace_back(unit, ClearMode::NONE, Action::FIRE, false);
	ctrl_lock.unlock();
	queue_lock.unlock();

	// optional wait to finish
	if (immediate)
		WaitIdle();

	return(0);
}


// Side-effect-free direct-sight test for a single tile.  Defensive fire in the
// original game is a visibility event first and a weapon-range event second, so
// indirect-fire attack maps alone are not sufficient here.  This deliberately
// uses the same terrain mask, range rule and multisampled ray test as Worker().
bool SpellMap::ViewRange::HasDirectSight(MapUnit* unit, MapXY pos)
{
    return HasSightOrFireLineFrom(unit, unit ? unit->coor : MapXY(), pos, false);
}

bool SpellMap::ViewRange::HasFiringLineFrom(MapUnit* unit, MapXY from, MapXY pos)
{
    return HasSightOrFireLineFrom(unit, from, pos, true);
}

bool SpellMap::ViewRange::HasSightOrFireLineFrom(MapUnit* unit, MapXY ref_pos, MapXY pos, bool firing)
{
	if (!map || !unit || !unit->unit || !pos.IsSelected() || !ref_pos.IsSelected())
		return(false);
	if (pos.x >= map->x_size || pos.y >= map->y_size ||
        ref_pos.x >= map->x_size || ref_pos.y >= map->y_size)
		return(false);

    const int ref_mxy = map->ConvXY(ref_pos);
    const int next_mxy = map->ConvXY(pos);
    if (ref_mxy < 0 || next_mxy < 0 || ref_mxy >= (int)map->tiles.size() || next_mxy >= (int)map->tiles.size())
        return(false);
    const int ref_alt = map->tiles[ref_mxy].elev;
    const int next_alt = map->tiles[next_mxy].elev;

    if (firing)
    {
        // The conventional preview deliberately excludes the exceptional
        // radar and same-tile kamikaze fire-map modes.
        if (unit->unit->isActionKamikaze() ||
            (unit->radar_up && unit->unit->isActionToggleRadar()))
            return false;
        const auto* sprite = map->tiles[ref_mxy].L1;
        if (!sprite || ((unit->unit->fire_flags & SpellUnitRec::FIRE_NOT_SLOPES) &&
            map->tiles[ref_mxy].L1->GetSlope() != 'A'))
            return false;
        const bool indirect = unit->unit->isIndirectFire();
        if (!spellcross_tactical::AIPositionWithinWeaponRange(ref_pos, pos, unit->GetFireRange(),
            ref_alt, next_alt, indirect))
            return false;
        if (indirect)
            return true; // the normal indirect FIRE map does not cast rays
    }

	// Keep the height mask coherent with the normal view worker.  Map loading and
	// terrain edits normally prepare it already; the fallback is only for unusual
	// direct calls before the first view task has run.
	WaitIdle();
	if (view_mask.empty() || view_map.empty())
	{
		PrepareUnitsViewMask(true);
		WaitIdle();
	}
	if (view_mask.empty() || view_map.empty())
		return(false);

    if (!firing)
    {
        if (ref_pos == pos)
            return true;

        // Preserve the existing visibility rules; weapon previews use their
        // own range above, not the company's sight distance.
        if (unit->radar_up && unit->unit->isActionToggleRadar())
        {
            const int radar_range = unit->unit->action_params[2] +
                (std::max)(ref_alt - next_alt, 0);
            return (pos.Distance(ref_pos) - 0.5) <= radar_range;
        }
        const int view = unit->unit->sdir + (std::max)(ref_alt - next_alt, 0);
        if ((pos.Distance(ref_pos) - 0.5) > view)
            return false;
    }

	const int msx_ofs[4] = { 0,-1,-1, 0 };
	const int msy_ofs[4] = { 0, 0,-1,-1 };
	const int ms_count = 4;
	const int ms_count_min = 1;
	const int msx_org_ofs[4] = { 0,-1,-1, 0 };
	const int msy_org_ofs[4] = { 0, 0,-1,-1 };
	const int ms_org_count = 4;

	auto target_pix = GetUnitsViewTilePixels(pos, false);
	for (auto& target_pos : target_pix)
	{
		int rays_hit = 0;
		for (int org = 0; org < ms_org_count; ++org)
		{
			auto [x0b, y0b, z0b] = GetUnitsViewTileCenter(ref_pos);
			int x0 = x0b + msx_org_ofs[org];
			int y0 = y0b + msy_org_ofs[org];
			int z0 = (int)z0b + (unit->unit->isAir() ? 100 : 15);

			int x1 = target_pos.x;
			int y1 = target_pos.y;
			int z1 = target_pos.z + 8;

			int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
			int dy = abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
			int dz = abs(z1 - z0), sz = z0 < z1 ? 1 : -1;
			int dm = (std::max)((std::max)(dx, dy), dz), i = dm;
			x1 = y1 = z1 = dm / 2;

			for (;;)
			{
				// These offsets stay inside the one-pixel padded view mask for all
				// points generated by GetUnitsViewTilePixels().
				auto [tile_id, ignored_h] = GetUnitsViewMask(x0, y0, ref_mxy);
				int pass = 0;
				for (int k = 0; k < ms_count; ++k)
				{
					auto [ms_tile_id, ms_hx] = GetUnitsViewMask(x0 + msx_ofs[k], y0 + msy_ofs[k], ref_mxy);
					(void)ms_tile_id;
					if (z0 >= ms_hx)
					{
						if (++pass >= ms_count_min)
							break;
					}
				}

				if (tile_id == next_mxy)
				{
					++rays_hit;
					break;
				}
				if (pass < ms_count_min)
					break;

				if (i-- == 0)
					break;
				x1 -= dx; if (x1 < 0) { x1 += dm; x0 += sx; }
				y1 -= dy; if (y1 < 0) { y1 += dm; y0 += sy; }
				z1 -= dz; if (z1 < 0) { z1 += dm; z0 += sz; }
			}

			// Worker() considers a target tile visible once two origin rays make
			// it through to any sampled target point.
			if (rays_hit >= 2)
				return(true);
		}
	}

	return(false);
}

// return new contact and optional unread events, does not wait to complete calcs (thread safe)
int SpellMap::ViewRange::GetResults(std::vector<SpellMapEventRec*>* events)
{
	// get events
	result_lock.lock();
	int new_contact = was_new_contact;
	was_new_contact = false;
	if (events)
	{
		*events = event_list;
		event_list.clear();
	}
	result_lock.unlock();

	return(new_contact);
}

// wait for pending tasks, return new contact and optional unread events (thread safe)
int SpellMap::ViewRange::WaitResults(std::vector<SpellMapEventRec*>* events)
{
	// wait to finish all tasks
	WaitIdle();
	// get'em		
	return(GetResults(events));
}

// add view range of all moved units of given type, clear moved flags (assynchronous), thread safe
int SpellMap::ViewRange::AddUnitsView(int unit_type, int clear, MapUnit* except_unit)
{
	for (auto& unit : map->units)
	{
		// filter unit types to view
		if (unit->is_enemy && !(unit_type & UNIT_TYPE_OS) || !unit->is_enemy && !(unit_type & UNIT_TYPE_ALIANCE))
			continue;
		if (except_unit == unit)
			continue;
		if (clear)
			unit->was_moved = false;

		// add view mask
		AddUnitView(unit, ClearMode::NONE);
	}

	return(0);
}

// initialize unit attack range (thread safe)
int SpellMap::ViewRange::AttackRangeInit()
{
	// clear current mask	
	if (attack_map.size() != map->x_size * map->y_size)
	{
		ResultLock(true);
		attack_map.assign(map->x_size * map->y_size, 0);
		ResultLock(false);
	}

	return(0);
}

// view/attack calculator worker thread
void SpellMap::ViewRange::Worker()
{
	while (true)
	{
		// task data
		MapUnit* target = NULL;
		ClearMode clear = ClearMode::NONE;
		Action action = Action::NONE;
		int detect_events = false;
		bool report_contact = false;

		// new task?
		ctrl_lock.lock();
		if (state == EXIT)
		{
			// terminate thread
			state = IDLE;
			ctrl_lock.unlock();
			return;
		}
		else if (is_halted)
		{
			// halted state
			state = HALTED;
		}
		else if (!pending.empty())
		{
			// new task
			state = BUSY;
			target = pending.front().unit;
			clear = pending.front().clear;
			action = pending.front().action;
			detect_events = pending.front().detect_events;
			report_contact = pending.front().report_contact;
			pending.pop_front();
		}
		else
		{
			// nothing to do...
			state = IDLE;
		}
		ctrl_lock.unlock();
		if (!target && action == Action::NONE)
		{
			std::this_thread::sleep_for(2ms);
			continue;
		}

		// fire range calculation mode?
		int is_fire = (action == Action::FIRE);
		if (is_fire)
		{
			// fire range mode
			AttackRangeInit();
			clear = ClearMode::NONE;
			detect_events = false;
		}

		if (action == Action::MASK)
		{
			// update view mask
			PrepareUnitsViewMaskCore();
			continue;
		}

		// get current view/attack map (all units combined view)
		std::vector<int> units_view;
		if (is_fire)
			units_view.assign(map->x_size * map->y_size, 0);
		else
			units_view = view;

		// this unit view/attack map
		vector<int> this_unit_view(map->x_size * map->y_size, 0);

		// clear view before new calculation?
		if (clear != ClearMode::NONE)
		{
			// ###todo: maybe exclusive lock to units before this?
			ClearUnitsViewCore(clear, &units_view);

			if (!target)
			{
				ResultLock(true);
				view = units_view;
				ResultLock(false);
			}
		}


		if (action == Action::STORE)
		{
			// store view mask?
			ResultLock(true);
			view_mem = view;
			ResultLock(false);
		}
		else if (action == Action::RESTORE)
		{
			// restore view mask?
			ResultLock(true);
			RestoreUnitsViewCore();
			ResultLock(false);
		}

		if (!target)
			continue;

		// The shared map belongs to Alliance only; AI uses independent LOS.
		if (!is_fire && map->isGameMode() &&
			(target->is_enemy || target->hide || target->isDead() || !target->isActive()))
			continue;
		if (!target->unit || !target->coor.IsSelected() ||
			target->coor.x < 0 || target->coor.y < 0 ||
			target->coor.x >= map->x_size || target->coor.y >= map->y_size)
			continue;

		// no new contact
		int new_contact = false;
		// no events detected
		std::vector<SpellMapEventRec*> events_list;

		// get unit view/attack range in tiles
		int is_radar = false;
		int ref_view;
		if (is_fire)
			ref_view = target->GetFireRange();
		else
			ref_view = target->unit->sdir;
		if (is_fire && ref_view < 1)
			ref_view = 1; // melee/adjacent attacks: minimum range 1 tile

		// reference position
		MapXY ref_pos = target->coor;
		int ref_mxy = map->ConvXY(ref_pos);
		int ref_alt = map->tiles[map->ConvXY(ref_pos)].elev;
		int ref_slope = map->tiles[ref_mxy].L1->GetSlope();

		if (target->radar_up && target->unit->isActionToggleRadar())
		{
			// radar mode
			ref_view = target->unit->action_params[2];
			is_radar = true;
		}

		if (is_fire && !map->CanUnitFireFromTerrain(target))
		{
			// cannot fire from slopes: finito
			ResultLock(true);
			attack_map = units_view;
			target->attack_map = units_view;
			ResultLock(false);
			continue;
		}

		if (is_fire && target->unit->isActionKamikaze())
		{
			// kamikaze can attack only to target directly below
			ResultLock(true);
			units_view[ref_mxy] = 2;
			attack_map = units_view;
			target->attack_map = units_view;
			ResultLock(false);
			continue;
		}

		// list of units in view range
		std::vector<int> seen_units;
		seen_units.reserve(100);

		// Radar, ray, building and stacked air/ground share the same contact bit.
		auto observe_tile = [&](int index)
		{
			if (is_fire || index < 0 || static_cast<size_t>(index) >= map->Lunit.size())
				return;
			for (MapUnit* observed = map->Lunit[index]; observed; observed = observed->next)
			{
				if (!observed->unit || (map->isGameMode() && (observed->hide || observed->isDead())))
					continue;
				if (observed->is_enemy != target->is_enemy)
				{
					seen_units.push_back(observed->id);
					const int previous_contact = observed->attack_contact_restore >= 0
						? observed->attack_contact_restore : observed->is_visible;
					if (detect_events && !target->is_enemy &&
						spellcross_tactical::IsNewEnemyContact(previous_contact))
						new_contact = true;
				}
				if (detect_events)
					for (auto& trig_event : observed->trig_events)
						if (trig_event->isSeeUnit() && !trig_event->is_done && !trig_event->hide)
						{
							trig_event->is_done = true;
							events_list.push_back(trig_event);
						}
				MarkObservedUnit(observed);
			}
		};

		// recursion buffer
		vector<int> dirz;
		vector<MapXY> posz;
		dirz.reserve(500);
		posz.reserve(500);

		// first tile
		if (!dirz.size())
		{
			dirz.push_back(0);
			posz.push_back(ref_pos);
		}



		// mark my position as visible
		units_view[map->ConvXY(ref_pos)] = 2;
		this_unit_view[map->ConvXY(ref_pos)] = 2;
		observe_tile(ref_mxy);
		if (!is_fire && detect_events && map->events->CheckEventMap(ref_mxy))
		{
			auto list = map->events->GetEvents(ref_mxy, true);
			events_list.insert(events_list.end(), list.begin(), list.end());
		}


		// proceed recoursively till max visibility
		int count = 0;
		while (true)
		{
			/*if(state == STOP)
				break;*/


				// go to next direction
			dirz.back()++;
			if (dirz.back() > 4)
			{
				// this recursion level is done: revert back
				dirz.erase(dirz.end() - 1);
				posz.erase(posz.end() - 1);
				if (!dirz.size())
					break; // all done
				continue;
			}
			MapXY this_pos = posz.back();

			// try look for next position
			MapXY next_pos = map->GetNeighborTile(this_pos, dirz.back() - 1);
			if (!next_pos.IsSelected())
				continue;
			int next_mxy = map->ConvXY(next_pos);

			// skip if already done
			if (units_view[next_mxy] > 2)
				continue;

			// next tile elevation
			int next_alt = map->tiles[next_mxy].elev;
			// Original manual: +1 tile of sight or firing distance for each
			// elevation level above the target, including deployed radar sight.
			// Radar still ignores intervening terrain rays (unlike normal sight).
			// Elevation extends projectile fire/sight, never physical melee.
			const int height_bonus = (is_fire && target->GetFireRange() <= 1)
				? 0 : (std::max)(ref_alt - next_alt, 0);
			const int view = ref_view + height_bonus;

			// visible?
			if ((next_pos.Distance(ref_pos) - 0.5) > view)
				continue; // nope: goto next tile
			// mark this tile as potentially visible (to stop recursion)
			units_view[next_mxy] += 3;
			this_unit_view[next_mxy] += 3;

			// -- send ray to target tile to find out if it is visible:				
			if (is_radar)
			{
				// in case of radar do not bother sending rays: all tiles in range visible
				units_view[next_mxy] = 5;
				this_unit_view[next_mxy] = 5;

				observe_tile(next_mxy);

				// events on tile
				if (!is_fire && detect_events && map->events->CheckEventMap(next_mxy))
				{
					auto list = map->events->GetEvents(next_mxy, true);
					events_list.insert(events_list.end(), list.begin(), list.end());
				}

			}
			else if (is_fire && target->unit->isIndirectFire())
			{
				// indirect fire: no need to check direct sight, only min distance
				if ((next_pos.Distance(ref_pos) - 0.5) > 2.0)
				{
					// min range ok
					units_view[next_mxy] += 3;
					this_unit_view[next_mxy] += 3;
				}
			}
			else if (!is_fire || !is_radar && units_view[next_mxy] < 5) // only if was not visible before
			{
				// multisampling mode (target)
				//const int msx_ofs[5] = {0,1,-1,0,0};
				//const int msy_ofs[5] = {0,0,0,1,-1};
				const int msx_ofs[5] = { 0,-1,-1, 0 };
				const int msy_ofs[5] = { 0, 0,-1,-1 };
				const int ms_count = 4;
				const int ms_count_min = 1;

				// multisampling mode (origin)
				const int msx_org_ofs[4] = { 0,-1,-1, 0 };
				const int msy_org_ofs[4] = { 0, 0,-1,-1 };
				const int ms_org_count = 4;

				// get list of all points belonging target tile (in view mask coordinate system)
				auto target_pix = GetUnitsViewTilePixels(next_pos, false);
				// for each target point: send ray and check if the tartget point is visible, if at least one ray is, mark tile as visible

				for (auto& target_pos : target_pix)
				{
					int rays_hit = 0;
					for (int org = 0; org < ms_org_count; org++)
					{
						// get view ray initial coordinates (unit)
						auto [x0b, y0b, z0b] = GetUnitsViewTileCenter(ref_pos);
						int x0 = x0b + msx_org_ofs[org];
						int y0 = y0b + msy_org_ofs[org];
						int z0 = (int)z0b;
						if (target->unit->isAir())
							z0 += 100; // air-unit height estimate
						else
							z0 += 15; // unit height estimate

						count++;

						// get target coordinates
						int x1 = target_pos.x;
						int y1 = target_pos.y;
						int z1 = target_pos.z;
						z1 += 8; // target height estimate

						// based on: http://members.chello.at/easyfilter/bresenham.html
						int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
						int dy = abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
						int dz = abs(z1 - z0), sz = z0 < z1 ? 1 : -1;
						int dm = (std::max)((std::max)(dx, dy), dz), i = dm; // maximum difference
						x1 = y1 = z1 = dm / 2; // error offset

						int last_tile_id = -1;
						for (;;) {  // loop

							// multisampling test (tries to send ray with +-1pixel offset)
							auto [tile_id, ms_hx] = GetUnitsViewMask(x0, y0, ref_mxy);
							int pass = 0;
							for (int k = 0; k < ms_count; k++)
							{
								auto [ms_tile_id, ms_hx] = GetUnitsViewMask(x0 + msx_ofs[k], y0 + msy_ofs[k], ref_mxy);
								if (z0 >= ms_hx/* && ms_tile_id == tile_id*/)
								{
									pass++;
									if (pass >= ms_count_min)
										break;
								}
							}
							if (pass < ms_count_min)
								pass = 0;

							if (tile_id == next_mxy)
							{
								// target reached: mark tile as visible and done
								//units_view[next_mxy] = 5;
								rays_hit++;
								break;
							}
							// at least one pixel of crossed tile must be visible
							if (!pass)
								break;

							last_tile_id = tile_id;

							if (i-- == 0) break;
							x1 -= dx; if (x1 < 0) { x1 += dm; x0 += sx; }
							y1 -= dy; if (y1 < 0) { y1 += dm; y0 += sy; }
							z1 -= dz; if (z1 < 0) { z1 += dm; z0 += sz; }
						}

						// done if ray passed to target
						/*if(units_view[next_mxy] == 5)
							break;*/
						if (rays_hit >= 2)
						{
							units_view[next_mxy] = 5;
							this_unit_view[next_mxy] = 5;

							observe_tile(next_mxy);
							if (!is_fire && detect_events && map->events->CheckEventMap(next_mxy))
							{
								// possibly some event here: get all undone events							
								auto list = map->events->GetEvents(next_mxy, true);
								events_list.insert(events_list.end(), list.begin(), list.end());
							}

							break;
						}
					}
					break;
				}
			}

			// -- expand view to entire objects (houses)
			if (!is_fire)
			{
				vector<int> hdir;
				vector<MapXY> hpos;
				hdir.push_back(0);
				hpos.push_back(next_pos);
				int mxy = map->ConvXY(next_pos);
				if (map->tiles[mxy].flags == 0x10 || map->tiles[mxy].flags == 0x20 || map->tiles[mxy].flags == 0x30)
				{
					while (1)
					{
						// go to next direction
						hdir.back()++;
						if (hdir.back() > 4)
						{
							// this recursion level is done: revert back
							hdir.erase(hdir.end() - 1);
							hpos.erase(hpos.end() - 1);
							if (!hdir.size())
								break; // all done
							continue;
						}
						MapXY hthis_pos = hpos.back();

						// try look for next position
						MapXY hnext_pos = map->GetNeighborTile(hthis_pos, hdir.back() - 1);
						if (!hnext_pos.IsSelected())
							continue;
						int hnext_mxy = map->ConvXY(hnext_pos);

						// skip if already done
						if (units_view[hnext_mxy] > 2)
							continue;

						// skip if not house
						if (map->tiles[hnext_mxy].flags != 0x10 && map->tiles[hnext_mxy].flags != 0x20 && map->tiles[hnext_mxy].flags != 0x30)
							continue;

						// mark as seen
							units_view[hnext_mxy] = 5;
							this_unit_view[hnext_mxy] = 5;

							observe_tile(hnext_mxy);
							if (detect_events && map->events->CheckEventMap(hnext_mxy))
							{
								// possibly some event here: get all undone events
								auto list = map->events->GetEvents(hnext_mxy, true);
								events_list.insert(events_list.end(), list.begin(), list.end());
							}

						// proceed to next position
						hdir.push_back(0);
						hpos.push_back(hnext_pos);
					}
				}
			}


			// proceed to next position allowed
			dirz.push_back(0);
			posz.push_back(next_pos);
		}


		// clear potentially visible tiles (temps)
		if (is_fire)
		{
			// fire range mode: keep only tiles with confirmed LOS (5) or indirect fire (6+)
			for (auto& tile : units_view)
				if (tile < 5)
					tile = 0;
			// no can fire to my own pos
			units_view[map->ConvXY(ref_pos)] = 0;


			// indirect fire: enforce minimum range (>= 3 hexes)
			if (target && target->unit && target->unit->isIndirectFire())
			{
				int x0 = ref_pos.x - 2; if (x0 < 0) x0 = 0;
				int x1 = ref_pos.x + 2; if (x1 > map->x_size - 1) x1 = map->x_size - 1;
				int y0 = ref_pos.y - 2; if (y0 < 0) y0 = 0;
				int y1 = ref_pos.y + 2; if (y1 > map->y_size - 1) y1 = map->y_size - 1;

				for (int y = y0; y <= y1; ++y)
				{
					for (int x = x0; x <= x1; ++x)
					{
						MapXY p(x, y);
						if (p.Distance(ref_pos) <= 2)
							units_view[map->ConvXY(p)] = 0;
					}
				}
			}

			// copy results
			result_lock.lock();
			attack_map = units_view;
			target->attack_map = units_view;
			result_lock.unlock();
		}
		else
		{
			// view range mode:
			for (auto& tile : units_view)
				if (tile > 2)
					tile -= 3;
			for (auto& tile : this_unit_view)
				if (tile > 2)
					tile -= 3;

			std::sort(seen_units.begin(), seen_units.end());
			seen_units.erase(std::unique(seen_units.begin(), seen_units.end()), seen_units.end());
			// detect newly seen oponents
			for (auto& id : seen_units)
				if (std::find(target->units_in_view.begin(), target->units_in_view.end(), id) == target->units_in_view.end())
				{
					// newly seen oponent: ###todo: implement oponent fire events?
				}
			target->units_in_view = seen_units;

			// copy results
			result_lock.lock();
			view = units_view;
			target->view_map = this_unit_view;
			was_new_contact |= report_contact && new_contact;
			event_list.insert(event_list.end(), events_list.begin(), events_list.end());
			result_lock.unlock();
		}
	}
}


// store/restore units view to mem (thread safe)
int SpellMap::ViewRange::StoreUnitsView(bool immediate)
{
	// optional wait to idle
	if (immediate)
	{
		// immediate mode
		WaitIdle();
		ctrl_lock.lock();
		result_lock.lock();
		view_mem = view;
		result_lock.unlock();
		ctrl_lock.unlock();
	}
	else
	{
		// task mode
		queue_lock.lock();
		ctrl_lock.lock();
		pending.emplace_back((MapUnit*)NULL, ClearMode::NONE, Action::STORE, false);
		ctrl_lock.unlock();
		queue_lock.unlock();
	}
	return(0);
}
// restore view from mem (thread safe)
int SpellMap::ViewRange::RestoreUnitsView(bool immediate)
{
	if (immediate)
	{
		// immediate mode
		Halt(true);
		result_lock.lock();
		RestoreUnitsViewCore();
		result_lock.unlock();
		Resume(false);
	}
	else
	{
		// task mode
		queue_lock.lock();
		ctrl_lock.lock();
		pending.emplace_back((MapUnit*)NULL, ClearMode::NONE, Action::RESTORE, false);
		ctrl_lock.unlock();
		queue_lock.unlock();
	}
	return(0);
}
// core function
int SpellMap::ViewRange::RestoreUnitsViewCore()
{
	if (view_mem.size() == view.size())
	{
		for (int tid = 0; tid < view_mem.size(); tid++)
		{
			if (view[tid] >= 1 && !view_mem[tid])
				view_mem[tid] = 1;
		}
		view = view_mem;
	}
	return(0);
}


// Toggle rendering only; real visibility continues to track normal gameplay.
void SpellMap::SetShowMapCheat(bool enabled)
{
	LockMap();
	show_map_cheat = enabled;
	surf_modified = true;
	ReleaseMap();
}

// set debug mode for units view (runtime selected unit view)
void SpellMap::SetUnitsViewDebugMode(bool debug)
{
	units_view_debug_mode = debug;
}
bool SpellMap::isUnitsViewDebugMode()
{
	return(units_view_debug_mode);
}





// check if target can be attacked by current unit
int SpellMap::CanUnitAttack(MapUnit* target)
{
	if (!target || !target->unit || !unit_view)
		return(false);

	// dead units cannot be targeted
	if (target->isDead())
		return(false);

	// attacking unit (selected)
	auto attacker = GetSelectedUnit();
	if (!attacker || !attacker->unit || IsUnitBusy(attacker))
		return(false);

	if (!CanUnitFireFromTerrain(attacker))
		return false;

	// only opposite side targets
	if (attacker->is_enemy == target->is_enemy)
		return(false);

	if (!target->coor.IsSelected() || target->coor.x < 0 ||
		target->coor.y < 0 || target->coor.x >= x_size || target->coor.y >= y_size)
		return(false);
	const auto pos = ConvXY(target->coor);

	// Attack range is a weapon/terrain map, not a contact map. In
	// particular, direct-fire UDES can reach tiles beyond its own sight.
	// Use the combined Alliance fog and current unit visibility, not
	// the selected shooter's personal LOS. Retained contact on explored fog
	// is targetable. Both cursor and actual Attack()
	// resolve targets through this check, including the air/ground popup.
	unit_view->ResultLock(true);
	const bool in_range = pos >= 0 &&
		static_cast<size_t>(pos) < unit_view->attack_map.size() &&
		unit_view->attack_map[pos] != 0;
	const int tile_visibility = pos >= 0 &&
		static_cast<size_t>(pos) < unit_view->view.size()
		? unit_view->view[pos] : 0;
	const bool visible = !isGameMode() || attacker->is_enemy ||
		spellcross_tactical::CanTargetVisibleOpponent(show_map_cheat,
			target->hide, target->is_visible, tile_visibility);
	unit_view->ResultLock(false);
	if (!visible || !in_range)
		return(false);

	// has some attacks left?
	if (!attacker->GetFireCount())
		return(false);

	// allowed attack target?
	if (!attacker->unit->canAttack(target->unit))
		return(false);


	// indirect fire: minimum range (>= 3 hexes) for ground targets
	if (attacker->unit && attacker->unit->isIndirectFire() && target->unit && target->unit->isLand())
	{
		if (attacker->coor.Distance(target->coor) <= 2)
			return(false);
	}
	return(true);
}

// can selected unit attack land unit (only if there is some)?
MapUnit* SpellMap::CanUnitAttackLand(MapXY pos)
{
	if (!pos.IsSelected() || pos.x < 0 || pos.y < 0 ||
		pos.x >= x_size || pos.y >= y_size)
		return(NULL);

	auto pxy = ConvXY(pos);
	auto unit = Lunit[pxy];
	while (unit)
	{
		if (unit->unit && unit->unit->isLand() && CanUnitAttack(unit))
			return(unit);
		unit = unit->next;
	}
	return(NULL);
}
// can selected unit attack air unit (only if there is some)?
MapUnit* SpellMap::CanUnitAttackAir(MapXY pos)
{
	if (!pos.IsSelected() || pos.x < 0 || pos.y < 0 ||
		pos.x >= x_size || pos.y >= y_size)
		return(NULL);

	auto pxy = ConvXY(pos);
	auto unit = Lunit[pxy];
	while (unit)
	{
		if (unit->unit && unit->unit->isAir() && CanUnitAttack(unit))
			return(unit);
		unit = unit->next;
	}
	return(NULL);
}
// can selected unit attack object (only if there is some)?
int SpellMap::CanUnitAttackObject(MapXY pos)
{
	if (!pos.IsSelected())
		return(false);

	auto pxy = ConvXY(pos);

	// attackable target?
	if (!tiles[pxy].isTarget())
		return(false);

	// already destroyed?
	if (!tiles[pxy].hp)
		return(false);

	// attacking unit
	auto unit = GetSelectedUnit();
	if (!unit || IsUnitBusy(unit))
		return(false);

    if (!CanUnitFireFromTerrain(unit))
        return false;

	// within range?
	if (!unit_view->attack_map[pxy])
		return(false);

	// has some attacks left?
	if (!unit->GetFireCount())
		return(false);

	// allowed attack target?
	if (!unit->unit->canAttackObject())
		return(false);

	return(true);
}




// finish units action before end of turn (dig levels, morale, ...)
int SpellMap::FinishUnits()
{
	for (auto& unit : units)
	{
		if (!unit || !unit->unit)
			continue;

		// DOS rule: an idle round is identified by untouched AP at round end.
		// There is no separate synthetic "acted" flag in the original routine.
		const bool full_ap = (unit->action_points == unit->GetMaxAP());
		if (full_ap)
		{
			unit->dig_turns = (std::max)(0, unit->dig_turns);
			unit->idle_turns = (std::max)(0, unit->idle_turns);
			unit->IncrementTurnsCounter();
			unit->UpdateDigLevel();
		}
		else
		{
			unit->dig_turns = 0;
			unit->idle_turns = 0;
		}

		// Original morale recovery routine: 6 + 2*experience-rank per round.
		// Alliance recovery stops after the long-idle threshold, while Other Side
		// keeps recovering at x4 regardless of idle time (unless paralyzed).
		const int rank = _morale_rank(unit);
		if (unit->paralyze_turns <= 0 && (unit->is_enemy || unit->idle_turns <= 16))
		{
			int recovery = 6 + 2 * rank;
			if (unit->is_enemy) recovery *= 4;
			unit->UpdateModale((double)recovery);
		}

		// Original long-entrenchment/inactivity penalty (Alliance companies).
		// It starts at 16 idle rounds and doubles after round 22.  On Easy/Normal
		// the decay stops once morale has reached the original 60-point floor; on
		// Hard it may continue all the way to zero.
		if (!unit->is_enemy && unit->idle_turns >= 16)
		{
			const int floor_morale = (game_difficulty == GameDifficulty::HARD) ? 0 : 60;
			if (unit->morale > floor_morale)
			{
				int base_loss = ((12 - rank) / 2) + 4;
				if (unit->idle_turns > 22) base_loss *= 2;
				unit->UpdateModale(-(double)_dos_morale_jitter(base_loss));
			}
		}

		// Low morale remains a live condition, not a one-shot threshold crossing.
		// The original turn code tests morale <= 20 directly every phase.
		if (unit->morale <= 20.0)
			unit->panic_turns = 2;
		else if (unit->panic_turns == 2)
			unit->panic_turns = 0;

		unit->ActivateUnit();
	}
	return(0);
}

void SpellMap::QueueCommanderDeathNotification(const MapUnit* host)
{
    if (!isGameMode() || !host || host->is_enemy || !spelldata)
        return;
    const unsigned int mask = static_cast<unsigned int>(host->formation_commander_mask) & 7u;
    const int count = ((mask & 1u) != 0) + ((mask & 2u) != 0) + ((mask & 4u) != 0);
    if (!count) return;
    // OTHER: 40 = died, 41 = Commander (both CZ and EN retail tables).
    const auto title = spelldata->GetOriginalText("OTHER", 41);
    const auto died = spelldata->GetOriginalText("OTHER", 40);
    if (title.empty() || died.empty()) return; // do not invent a replacement text
    const auto names = commander_death_names ? commander_death_names(host->strategic_uid)
                                            : std::vector<std::string>{};
    for (int i = 0; i < count; ++i)
    {
        std::string text = title + " ";
        if (static_cast<size_t>(i) < names.size() && !names[i].empty())
            text += names[i] + " ";
        text += died;
        m_commander_death_queue.push_back(std::make_unique<SpellTextRec>(
            text, spelldata->GetTextLanguage(), "COMMANDER_DIED"));
    }
}

void SpellMap::CheckCommanderDeathNotifications()
{
    if (!isGameMode() || !m_msg_creator) return;
    if (m_msg_checker && m_msg_checker()) return;
    if (m_commander_death_active)
    {
        m_commander_death_active = false;
        if (!m_commander_death_queue.empty())
            m_commander_death_queue.erase(m_commander_death_queue.begin());
    }
    if (!m_commander_death_queue.empty())
    {
        m_commander_death_active = true;
        m_msg_creator(m_commander_death_queue.front().get(), false, nullptr);
    }
}

void SpellMap::ApplyCommanderDeathMorale(MapUnit* host)
{
	if (!host || host->is_enemy || host->formation_id < 1 || host->formation_id > 8)
		return;
	const unsigned int mask = (unsigned int)host->formation_commander_mask & 0x07u;
	if (!mask) return;

	const int dead_b = host->formation_id;
	const int dead_reg = (dead_b - 1) / 2;
	const int dead_brig = (dead_b - 1) / 4;

	for (auto* u : units)
	{
		if (!u || u == host || u->is_enemy || u->isDead() || u->formation_id < 1 || u->formation_id > 8)
			continue;
		int shock = 0;
		if ((mask & 0x01u) && u->formation_id == dead_b)
			shock += _dos_morale_jitter(20);
		if ((mask & 0x02u) && ((u->formation_id - 1) / 2) == dead_reg)
			shock += _dos_morale_jitter(30);
		if ((mask & 0x04u) && ((u->formation_id - 1) / 4) == dead_brig)
			shock += _dos_morale_jitter(40);
		if (shock > 0)
			u->UpdateModale(-(double)shock);
	}
}

void SpellMap::RecalculateTacticalFormations()
{
	// formation_id is the permanent battalion membership copied from the
	// strategic hierarchy. commander_id is only the currently ACTIVE formation
	// number shown by the original HUD, so it may disappear and later reappear.
	std::array<int, 9> alive_count{};
	std::array<bool, 9> battalion_host{};
	std::array<bool, 5> regiment_host{};
	std::array<bool, 3> brigade_host{};

	for (auto* u : units)
	{
		if (!u || u->is_enemy || u->isDead())
			continue;
		const int b = u->formation_id;
		if (b < 1 || b > 8)
			continue;
		++alive_count[(size_t)b];
		if (u->formation_commander_mask & 0x01)
			battalion_host[(size_t)b] = true;
		const int r = (b - 1) / 2 + 1;
		const int br = (b - 1) / 4 + 1;
		if (u->formation_commander_mask & 0x02)
			regiment_host[(size_t)r] = true;
		if (u->formation_commander_mask & 0x04)
			brigade_host[(size_t)br] = true;
	}

	std::array<bool, 9> battalion_active{};
	std::array<bool, 5> regiment_active{};
	std::array<bool, 3> brigade_active{};
	for (int b = 1; b <= 8; ++b)
		battalion_active[(size_t)b] = alive_count[(size_t)b] >= 3 && battalion_host[(size_t)b];
	for (int r = 1; r <= 4; ++r)
	{
		const int b0 = (r - 1) * 2 + 1;
		regiment_active[(size_t)r] = regiment_host[(size_t)r] &&
			battalion_active[(size_t)b0] && battalion_active[(size_t)(b0 + 1)];
	}
	for (int br = 1; br <= 2; ++br)
	{
		const int r0 = (br - 1) * 2 + 1;
		brigade_active[(size_t)br] = brigade_host[(size_t)br] &&
			regiment_active[(size_t)r0] && regiment_active[(size_t)(r0 + 1)];
	}

	for (auto* u : units)
	{
		if (!u || u->is_enemy)
			continue;
		const int b = u->formation_id;
		if (b < 1 || b > 8 || u->isDead())
		{
			if (b >= 1 && b <= 8)
			{
				u->commander_id = 0;
				u->formation_level = 0;
				u->formation_attack_bonus = 0;
				u->formation_defence_bonus = 0;
			}
			continue;
		}

		const int r = (b - 1) / 2 + 1;
		const int br = (b - 1) / 4 + 1;
		int level = 0;
		if (battalion_active[(size_t)b]) level = 1;
		if (regiment_active[(size_t)r]) level = 2;
		if (brigade_active[(size_t)br]) level = 3;
		const auto bonus = spellcross_strategy::FormationBonusForLevel(level);

		u->formation_level = level;
		u->formation_attack_bonus = bonus.attack;
		u->formation_defence_bonus = bonus.defence;
		u->commander_id = level > 0 ? b : 0;
		u->is_commander = u->formation_commander_mask != 0 ? 1 : 0;
	}
}

// A dead unit may still be owned by an active attack/action state machine.
// In particular the attacker keeps attack_target alive through HIT/DIE/UPDATE so
// the original hit/death animation can finish before the target is removed.
// Deleting such a unit from the generic end-of-tick cleanup creates a classic
// use-after-free: the next Tick() still dereferences attack_target.
bool SpellMap::IsUnitProtectedFromCleanup(const MapUnit* candidate) const
{
	if (!candidate)
		return false;

	for (auto* owner : units)
	{
		if (!owner || owner == candidate || owner->isDead() ||
			owner->attack_target != candidate)
			continue;

		if (owner->attack_state != MapUnit::ATTACK_STATE::IDLE ||
			owner->action_state == MapUnit::ACTION_STATE::KAMIKAZE ||
			owner->action_state == MapUnit::ACTION_STATE::KAMIKAZE_EXPLOSION)
			return true;
	}

	return false;
}

// Stop an attack whose unit target disappeared through an external path (event,
// scripted removal, cleanup, etc.).  This is a safety net; the normal attack
// UPDATE path still owns and removes its target itself.
void SpellMap::AbortAttackOnMissingTarget(MapUnit* attacker)
{
	if (!attacker)
		return;

	attacker->attack_target = nullptr;
	attacker->attack_target_obj.Clear();
	attacker->attack_fire_pnm = nullptr;
	attacker->attack_fire_frame = 0;
	attacker->attack_proj_step = 0;
	attacker->attack_proj_delay = 0;
	attacker->in_animation = nullptr;
	attacker->frame = 0;
	attacker->frame_stop = 0;
	attacker->attack_state = MapUnit::ATTACK_STATE::IDLE;
	FinishTemporaryEnemyReveal(this, unit_view, attacker);
}

// Remove transient raw-pointer references before a MapUnit leaves the tactical
// roster.  Queued reaction entries are raw pointers too, so drop those entries
// rather than allowing a later defensive-fire pass to observe freed storage.
void SpellMap::InvalidateRuntimeReferencesToUnit(MapUnit* victim, MapUnit* preserve_owner)
{
	if (!victim)
		return;

	reaction_fire_queue.erase(
		std::remove_if(reaction_fire_queue.begin(), reaction_fire_queue.end(),
			[victim](const ReactionFireEntry& e)
			{
				return e.shooter == victim || e.target == victim;
			}),
		reaction_fire_queue.end());

	if (reaction_fire_restore_selection == victim)
		reaction_fire_restore_selection = nullptr;
	if (enemy_turn_prev_selection == victim)
		enemy_turn_prev_selection = nullptr;
    // Keep indices stable for the running scheduler, including its bounded
    // retry pass. A freed pointer could otherwise be reused by an event-created
    // company before the roster reaches this slot.
    for (auto*& queued : enemy_turn_list)
        if (queued == victim)
            queued = nullptr;
    if (!victim->is_enemy)
        ai_alliance_contacts.erase(std::remove_if(ai_alliance_contacts.begin(),
            ai_alliance_contacts.end(), [victim](const AIAllianceContact& entry) {
                return entry.unit_id == victim->id;
            }), ai_alliance_contacts.end());
	if (panic_turn_restore_selection == victim)
		panic_turn_restore_selection = nullptr;

	for (auto* owner : units)
	{
		if (!owner || owner == victim || owner == preserve_owner || owner->attack_target != victim)
			continue;

		// A special kamikaze sequence also uses attack_target directly from its
		// ACTION_STATE path.  If the target is removed externally, cancel that
		// sequence instead of leaving another dangling pointer.
		if (owner->action_state == MapUnit::ACTION_STATE::KAMIKAZE ||
			owner->action_state == MapUnit::ACTION_STATE::KAMIKAZE_EXPLOSION)
		{
			owner->action_state = MapUnit::ACTION_STATE::IDLE;
			owner->hide = false;
			owner->altitude = 100;
		}

		AbortAttackOnMissingTarget(owner);
	}

	// Persistent group slots must never retain IDs of units that leave the tactical roster.
	RemoveUnitFromAllGroups(victim->id);
	if (group_move_unit_id == victim->id)
		group_move_unit_id = -1;

	if (unit_selection == victim)
	{
		unit_selection = nullptr;
		unit_selection_mod = true;
	}
}

// Remove any dead units (man==0) still lingering in the units list.
// Must be called outside of iteration over the units vector.
void SpellMap::CleanupDeadUnits()
{
	std::vector<MapUnit*> dead_list;
	for (auto* u : units)
	{
		if (u && u->isDead() && !IsUnitProtectedFromCleanup(u))
			dead_list.push_back(u);
	}
	for (auto* dead : dead_list)
	{
		spellcross_diag::Log(spellcross_diag::Level::Info, "COMBAT",
			"Company destroyed id=%d enemy=%d at=(%d,%d) remaining=%llu",
			dead->id, static_cast<int>(dead->is_enemy), dead->coor.x, dead->coor.y,
			static_cast<unsigned long long>(units.size()));
		RecordMissionLoss(dead);
		ApplyCommanderDeathMorale(dead);
		auto extracted = ExtractUnit(dead);
		if (extracted)
			extracted->Kill(event_list);
	}
	if (!dead_list.empty())
    {
		SortUnits();
        // Refresh derived leader/speed immediately after casualties, while
        // leaving the active roster and persistent group IDs untouched.
        if (enemy_turn_running)
            RefreshEnemyAIGroupStats();
    }
}

// returns true when tile is in the normally visible area of map, false for the dark map bevel
bool SpellMap::TileIsVisible(int x, int y)
{
	int is_even = !!(y & 1);
	int x_ok = (x >= (1 + is_even)) && (x < x_size - 3);
	return(x_ok && y >= 8 && y < (y_size - 14));
}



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
	if (duration >= rnd_sound_delay)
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
				owner->is_enemy,
				owner->move_state != MapUnit::MOVE_STATE::IDLE,
				owner->attack_state != MapUnit::ATTACK_STATE::IDLE,
				owner->action_state != MapUnit::ACTION_STATE::IDLE,
				owner->attack_target != nullptr,
				owner->attack_target_obj.IsSelected()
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

// call this to set function inteface for creating message and polling state
void SpellMap::SetMessageInterface(SpellMessageCraeteFunPtr create_msg, SpellMessagePollingFunPtr msg_checker)
{
	m_msg_creator = create_msg;
	m_msg_checker = msg_checker;
}

// get unit by its id
MapUnit* SpellMap::GetUnit(int id)
{
	for (auto& unit : units)
		if (unit->id == id)
			return(unit);
	return(NULL);
}

// remove all units
int SpellMap::RemoveAllUnits()
{
	for (auto& unit : units)
		delete unit;
	units.clear();
	unit_selection = NULL;
	return(0);
}

// removes unit from map list and optionally from events 
int SpellMap::RemoveUnit(MapUnit* unit, bool from_events)
{
	if (!unit)
		return(1);

	// try find unit in the list
	auto uid = find(units.begin(), units.end(), unit);
	if (uid == units.end() && !from_events)
		return(1); // not found

	HaltUnitRanging(true);
	LockMap();
	if (uid != units.end())
	{
		// Clear every transient raw pointer before freeing the MapUnit.
		InvalidateRuntimeReferencesToUnit(unit);
		delete unit;
		units.erase(uid);
	}
	else if (from_events)
	{
		// look for event spawned units
		for (auto& evt : events->GetEvents())
		{
			auto evt_unit = evt->ExtractUnit(unit);
			if (evt_unit)
			{
				InvalidateRuntimeReferencesToUnit(unit);
				delete unit;
				break;
			}
		}
	}

	// cleanup events in case trigger unit was removed
	events->CleanupEvents();

	ReleaseMap();
	ResumeUnitRanging(false);

	// resort units
	SortUnits();
	if (game_mode)
		RecalculateTacticalFormations();

	return(0);
}

// extracts unit from map units list, but not deletes it (used to move unit elsewhere)
MapUnit* SpellMap::ExtractUnit(MapUnit* unit, MapUnit* preserve_owner)
{
	HaltUnitRanging(true);

	// try find unit in the list
	auto uid = find(units.begin(), units.end(), unit);
	if (uid == units.end())
	{
		ResumeUnitRanging(false);
		return(NULL); // not found
	}

	// Remove transient raw-pointer references before this object can be moved
	// elsewhere or deleted by the caller.
	InvalidateRuntimeReferencesToUnit(unit, preserve_owner);

	// remove from list
	units.erase(uid);

	ResumeUnitRanging(false);

	// resort units
	SortUnits();
	if (game_mode && unit && unit->formation_id > 0)
		RecalculateTacticalFormations();

	return(unit);
}

// create new map unit (optionally by parent unit)
MapUnit* SpellMap::CreateUnit(MapUnit* parent, SpellUnitRec* new_type)
{
	HaltUnitRanging(true);

	MapUnit* unit;
	if (parent)
	{
		// copy creator from parent
		unit = new MapUnit(*parent);

		// morhp to new type
		unit->MorphUnit(new_type, 100);
	}
	else
	{
		// make new unit
		unit = new MapUnit(this);

		// define unit type
		int type_id = 0;
		if (new_type)
			type_id = new_type->type_id;
		unit->unit = spelldata->units->GetUnit(type_id);

		// default position
		unit->coor = GetSelection();

		// default params
		unit->morale = 100;
	}

	// set some initial parameters
	unit->spec_type = MapUnitType::MissionUnit;
	unit->ResetAP();
	unit->ClearDigLevel();
	unit->ResetHealth();

	// Runtime-created child/mission units are not new permanent strategic
	// companies. A parent copy must therefore NOT clone its roster UID,
	// formation membership or commander-host marker; otherwise a deployed child
	// could incorrectly keep a formation alive after the real host is killed.
	unit->strategic_uid = 0;
	unit->formation_id = 0;
	unit->formation_commander_mask = 0;
	unit->commander_id = 0;
	unit->is_commander = 0;
	unit->formation_level = 0;
	unit->formation_attack_bonus = 0;
	unit->formation_defence_bonus = 0;

	// The editor may place freely, but runtime summons must be on tiles
	// accepted by the tactical pathfinder, including fallback BFS results.
	if (PlaceUnit(unit, isGameMode()))
	{
		spellcross_diag::Log(spellcross_diag::Level::Error, "UNIT",
			"CreateUnit failed to find navigable tile type=%d at=(%d,%d)",
			unit->unit ? unit->unit->type_id : -1, unit->coor.x, unit->coor.y);
		delete unit;
		ResumeUnitRanging(false);
		return(NULL);
	}

	spellcross_diag::Log(spellcross_diag::Level::Info, "UNIT",
		"Spawn company=%d parent=%d at=(%d,%d)",
		unit->id, parent ? parent->id : -1, unit->coor.x, unit->coor.y);
	// make link between parent and child
	if (parent)
	{
		unit->parent = parent;
		parent->child = unit;
	}

	ResumeUnitRanging(false);

	return(unit);
}

// add unit to map list (assuming there is no conflict)
int SpellMap::AddUnit(MapUnit* unit)
{
	// Stop range/view workers before acquiring the map mutex: a worker may
	// still be reading the unit roster and must be allowed to finish first.
	// The v0.9.5 deployment crash resolves through this function's
	// ResumeUnitRanging() call (map.cpp:15208 in build dfbbac9).
	HaltUnitRanging(true);
	LockMap();
	units.push_back(unit);
	ReleaseMap();
	// Resume only after the new roster has been committed and unlocked.
	ResumeUnitRanging(false);
	if (game_mode && unit && unit->formation_id > 0)
		RecalculateTacticalFormations();
	return(0);
}

// try to place new unit to map (looks for nearest suitable place)
int SpellMap::PlaceUnit(MapUnit* unit, bool require_tactical_tile)
{
	// Event and summoned units can originate near an edge. The breadth-first
	// search below indexes map-sized vectors, so reject invalid seed positions
	// rather than accidentally treating ConvXY() == -1 as an array index.
	if (!unit || !unit->unit || ConvXY(unit->coor) < 0)
		return(1);

	// resort units map for fast colision checks
	SortUnits();

	// The original DEF can deliberately mark START/ESCAPE/TARGET squares in
	// the retail border, which IsTacticalMovementTile() correctly exempts.
	// An exception is safe for a MOBILE scripted unit only when legal tiles
	// connect that square back to the normal navigation area. Otherwise the
	// unit would spawn on a tile that the A* search cannot leave.
	auto has_navigation_exit = [&](MapXY candidate) -> bool
	{
		if (!require_tactical_tile || !m_retail_nav_padding ||
			unit->GetWalkAP() <= 0 ||
			spellcross_tactical::IsWithinRetailNavigationEnvelope(
				candidate.x, candidate.y, x_size, y_size, true))
			return true;

		std::vector<uint8_t> checked(static_cast<size_t>(x_size) * y_size, 0);
		std::deque<MapXY> frontier;
		const int origin = ConvXY(candidate);
		if (origin < 0)
			return false;
		checked[origin] = 1;
		frontier.push_back(candidate);
		while (!frontier.empty())
		{
			const MapXY current = frontier.front();
			frontier.pop_front();
			for (int dir = 0; dir < 8; ++dir)
			{
				const MapXY next = GetNeighborTile8D(current, dir);
				if (!IsTacticalMovementTile(next, true))
					continue;
				// ConvXY(MapXY&) is legacy non-const; use its x/y overload.
				const int idx = ConvXY(next.x, next.y);
				if (idx < 0 || checked[idx])
					continue;
				checked[idx] = 1;
				// Match the worker's basic terrain restrictions; pathfinding
				// (and unit occupancy/AP) remains the final movement authority.
				if (!unit->unit->isAir() && !unit->unit->usingTeleportMove())
				{
					const int flag = tiles[idx].flags;
					const bool bridge = flag == 0x70;
					const bool forest = flag == 0x90;
					if (unit->unit->isHover())
					{
						if ((flag && !bridge) && flag != 0x60)
							continue;
					}
					else if ((flag && !bridge && !forest) ||
						(forest && !unit->unit->isWalk()))
						continue;
				}
				if (spellcross_tactical::IsWithinRetailNavigationEnvelope(
					next.x, next.y, x_size, y_size, true))
					return true;
				frontier.push_back(next);
			}
		}
		return false;
	};

	vector<int> used(x_size * y_size, 0);
	vector<MapXY> cand_list;
	cand_list.push_back(unit->coor);
	while (true)
	{
		int placed = false;
		for (auto& cand : cand_list)
		{
			auto pos_mxy = ConvXY(cand);
			if (pos_mxy < 0)
				continue;
			// On generated battles, both the initial seed and every fallback tile
			// must satisfy the tactical pathfinder's navigation boundary.
			// Authored DEF/event placements retain their existing behavior.
			if (require_tactical_tile && !IsTacticalMovementTile(cand, true))
				continue;
			// mark as tested position
			used[pos_mxy] = 1;

			// check colision with other untis
			MapUnit* obst = Lunit[pos_mxy];
			int fail = false;
			while (obst)
			{
				if (unit->unit->isAir() == obst->unit->isAir() || !unit->unit->isAir() == !obst->unit->isAir())
					fail = true;
				obst = obst->next;
			}
			if (fail)
				continue;

			if (!unit->unit->isAir())
			{
				// land unit: check obstacles
				if (!unit->unit->isWalk() && tiles[pos_mxy].flags == 0x90)
					continue;
				if (!unit->unit->isHover() && tiles[pos_mxy].flags == 0x60)
					continue;
				if (tiles[pos_mxy].flags && tiles[pos_mxy].flags != 0x90 && tiles[pos_mxy].flags != 0x60)
					continue;
			}

			// Scenario-authored border marks may be legal but isolated from
			// normal A*. Do not create another mobile stranded company there.
			if (!has_navigation_exit(cand))
				continue;

			// found viable position: place new unit and leave
			unit->coor = cand;
			placed = true;
			break;
		}
		if (placed)
			break;

		// not found yet: look around
		auto cand_temp = cand_list;
		cand_list.clear();
		for (auto& cand : cand_temp)
		{
			for (int k = 0; k < 4; k++)
			{
				auto n_pos = GetNeighborTile(cand, k);
				const int n_mxy = ConvXY(n_pos);
				// GetNeighborTile() deliberately returns (-1,-1) at the border.
				// Never index used[-1]: this previously wrote before the vector
				// and could corrupt unrelated unit/map state.
				if (n_mxy < 0 || used[n_mxy])
					continue;
				used[n_mxy] = 1;
				cand_list.push_back(n_pos);
			}
		}
		if (cand_list.empty())
		{
			// not suitable place found in whole map
			return(1);
		}
	}

	// store new unit
	units.push_back(unit);

	// Assign unique ID if unit has no valid unique ID.
	// Event-spawned units have id == -1, freshly created units have id == 0.
	// Both need unique IDs for group selection and other runtime features.
	if (unit->id <= 0)
	{
		// Check if the current ID is truly unique among all map units
		bool need_id = (unit->id < 0);
		if (!need_id)
		{
			// id == 0: check if another unit already has this ID
			for (auto* u : units)
				if (u != unit && u->id == unit->id)
				{
					need_id = true;
					break;
				}
		}
		if (need_id)
		{
			// Find max existing ID and assign next
			int max_id = 49; // start above reserved range (0-49 used by DEF/events)
			for (auto* u : units)
				if (u != unit && u->id > max_id)
					max_id = u->id;
			if (events)
				for (auto* ev : events->GetEvents())
					for (auto& eu : ev->units)
						if (eu.unit->id > max_id)
							max_id = eu.unit->id;
			unit->id = max_id + 1;
		}
	}

		// v10: units placed during game mode should be immediately active & playable
	if (isGameMode())
	{
		unit->ActivateUnit();
		unit->ResetAP();
		unit->was_moved = true; // force range/view refresh
	}

	// resort units map
	SortUnits();
	return(0);
}

// try to assign new unit number not colliding with existing
int SpellMap::AssignUnitID(MapUnit* unit)
{
	// make list of existing IDs from map and all events
	std::vector<int> list;
	for (auto u : units)
		list.push_back(u->id);
	for (auto ev : events->GetEvents())
		for (auto u : ev->units)
			list.push_back(u.unit->id);

	// find first possible ID
	int ret = 0;
	int id = 0;
	while (true)
	{
		if (!unit->is_event)
		{
			// non event units - start at 50
			id = (std::max)(id, 50);
		}
		else
		{
			// event units start at 0, 48-49 reserved for SpecUnit, then continues from 100
			if (unit->spec_type == MapUnitType::Values::SpecUnit)
			{
				id = (std::max)(id, 48);
				if (id > 49)
				{
					// ###error - original spelcros cannot handle more than two SpecUnits!
					ret = 1;
				}
			}
			if (id >= 50 && id < 100)
				id = 100;
		}
		// is unique?
		if (std::find(list.begin(), list.end(), id) == list.end())
			break;
		// nope, try next
		id++;
	}

	// assign new ID
	unit->id = id;

	// fix eventual SeeUnit event ID
	for (auto& trig_event : unit->trig_events)
		trig_event->trig_unit_id = id;

	// fix eventual map event ID
	if (unit->creator_event)
		unit->creator_event->trig_unit_id = id;

	return(ret);
}

// try reassign unit IDs for all map and event units
int SpellMap::SortUnitIDs()
{
	// move all IDs safely high before reassigning new ones
	int id = 1000000;
	for (auto u : units)
		u->id = id++;
	for (auto ev : events->GetEvents())
		for (auto u : ev->units)
			u.unit->id = id++;

	// assign new IDs
	int ret = 0;
	for (auto u : units)
		ret += AssignUnitID(u);
	for (auto ev : events->GetEvents())
		for (auto u : ev->units)
			ret += AssignUnitID(u.unit);
	return(ret);
}



// get pixel position of position origin in rendered map
tuple<int, int> SpellMap::GetPosOrigin(MapXY pos)
{
	if (!pos.IsSelected())
		return tuple(-1, -1);

	// this tile
	Sprite* spr = tiles[ConvXY(pos)].L1;
	int sof = tiles[ConvXY(pos)].elev;

	// tile center (in 2D)
	int x_org = spr->x_ofs + spr->x_size / 2;
	int y_org = spr->y_ofs + spr->y_size / 2;

	// calculate origin withing the map surface
	int mxx = pos.x * 80 + (((pos.y & 1) != 0) ? 0 : 40) + x_org;
	int myy = pos.y * 24 - sof * 18 + MSYOFS + 50 + y_org;

	return tuple(mxx, myy);
}

// Calculates angle from reference unit to taret unit in 2D rendered map
double SpellMap::GetUnitsAngle(MapUnit* ref, MapUnit* target)
{
	if (!ref || !target)
		return(0.0);

	auto [x_ref, y_ref] = GetPosOrigin(ref->coor);
	auto [x_targ, y_targ] = GetPosOrigin(target->coor);

	if (ref->unit->isAir())
		y_ref -= SpellUnitRec::AIR_UNIT_FLY_HEIGHT;
	if (target->unit->isAir())
		y_targ -= SpellUnitRec::AIR_UNIT_FLY_HEIGHT;

	return atan2(y_ref - y_targ, x_targ - x_ref) * 180.0 / M_PI;
}


// ----------------------------------------------------------------------------
// Events handling
// ----------------------------------------------------------------------------

// remove event created units from list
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

// get first event at cursor position or NULL if not found
SpellMapEventRec* SpellMap::GetCursorEvent(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// find selection tiles
	auto pos = GetSelection(scroll);

	// no selection?
	if (!pos.IsSelected())
		return(NULL);

	// try to get event
	auto evt = events->GetEvent(pos);
	if (!evt)
	{
		// not found: check if there is MissionStart event unit		
		auto unit = Lunit[ConvXY(pos)];
		while (unit)
		{
			if (unit->creator_event && unit->creator_event->isMissionStart())
			{
				// found some
				evt = unit->creator_event;
				break;
			}
			unit = unit->next;
		}
	}

	return(evt);
}

// select/deselect event
int SpellMap::SelectEvent(SpellMapEventRec* evt)
{
	selected_event = evt;
	return(0);
}
SpellMapEventRec* SpellMap::GetSelectEvent()
{
	return(selected_event);
}

// moves unit from map list to event or back
int SpellMap::UpdateEventUnit(SpellMapEventRec* evt, MapUnit* unit)
{
	// it the unit in map?
	auto free_unit = ExtractUnit(unit);
	if (free_unit)
	{
		// yaha: move unit from map to event
		evt->AddUnit(unit);
		SortUnits();
		events->ResetEvents();
		return(0);
	}

	// nope: look for it in event	
	free_unit = evt->ExtractUnit(unit);
	if (free_unit)
	{
		AddUnit(free_unit);
		SortUnits();
		events->ResetEvents();
		return(0);
	}




	// unit is not found, most likely belongs to other event, do nothing
	return(1);
}


// update destructible tiles after HP modification (changes graphics, eventually alters surrounding tiles (bridges))
vector<MapXY> SpellMap::UpdateDestructible(MapXY target_pos)
{
	// Never index tiles with an invalid/sentinel map position.  ConvXY() returns
	// -1 for out-of-map coordinates; the old code turned that into tiles[-1],
	// which later surfaced as an access violation in MapSprite::UpdateDestructible().
	int mxy = ConvXY(target_pos);
	if (mxy < 0 || mxy >= (int)tiles.size())
		return {};

	// target tile
	auto* tile = &tiles[mxy];

	// list of destroyed positions
	vector<MapXY> destroyed_list;

	if (tile->flags != 0x70)
	{
		// non bridge: just destruct object
		if (tile->UpdateDestructible())
			destroyed_list = { target_pos };
		return(destroyed_list);
	}

	vector<MapXY> list = { target_pos };
	vector<int> proc(x_size * y_size, 0);
	proc[mxy] = true;
	vector<MapXY> update_list = { target_pos };

	// bridge object: copy HP to surorunding tiles, destruct all	
	do {
		vector<MapXY> next;
		for (auto& pos : list)
		{
			for (int nid = 0; nid < 4; nid++)
			{
				auto n_pos = GetNeighborTile(pos, nid);
				int nxy = ConvXY(n_pos);
				if (!n_pos.IsSelected())
					continue;

				// skip if already processed
				if (proc[nxy])
					continue;
				proc[nxy] = true;

				if (tiles[nxy].flags == 0x70)
				{
					// other desctructible part of bridge: copy HP and list for update
					tiles[nxy].hp = tile->hp;
					update_list.push_back(n_pos);
					next.push_back(n_pos);
				}
				else if (tiles[nxy].flags == 0x60)
				{
					// non-destructible part of bridge: just list for update
					tiles[nxy].hp = tile->hp;
					update_list.push_back(n_pos);
				}
			}
		}
		list = next;
	} while (!list.empty());

	// update tiles
	for (auto& u_tile : update_list)
	{
		auto* mod_tile = &tiles[ConvXY(u_tile)];
		if (mod_tile->UpdateDestructible())
			destroyed_list.push_back(u_tile);
	}

	return(destroyed_list);
}

// get destructible list matching target position (mainly used for exploding bridges)
vector<MapSprite*> SpellMap::GetDestructibleList(MapXY target_pos)
{
	// target tile
	int mxy = ConvXY(target_pos);
	auto* tile = &tiles[mxy];

	// affected tiles
	vector<MapSprite*> update_list;

	if (tile->flags != 0x70)
	{
		// non bridge: just destruct object
		return(update_list);
	}

	vector<MapXY> list = { target_pos };
	vector<int> proc(x_size * y_size, 0);
	proc[mxy] = true;

	// bridge object: copy HP to surorunding tiles, destruct all	
	do {
		vector<MapXY> next;
		for (auto& pos : list)
		{
			for (int nid = 0; nid < 4; nid++)
			{
				auto n_pos = GetNeighborTile(pos, nid);
				int nxy = ConvXY(n_pos);
				if (!n_pos.IsSelected())
					continue;

				// skip if already processed
				if (proc[nxy])
					continue;
				proc[nxy] = true;

				if (tiles[nxy].flags == 0x70)
				{
					// other desctructible part of bridge: copy HP and list for update
					update_list.push_back(&tiles[nxy]);
					next.push_back(n_pos);
				}
			}
		}
		list = next;
	} while (!list.empty());

	return(update_list);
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





int SpellMap::EditElevNbrQuad(int x, int y, int elv, int* min)
{
	int i, j;

	// no quad yet
	int hquad[4];

	// --- for each possible quad ---
	for (j = 0; j < 4; j++)
	{
		// total neighbours higher than center tile
		int hcnt = 0;

		for (i = 0; i < 3; i++)
		{
			// for every tile in quad
			int tile = (7 + i + j * 2) % 8;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// skip if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// neighbour higher?
			int nelv = tiles[ConvXY(nxy)].elev;
			if (nelv > elv)
				hcnt++;
		}

		// store count
		hquad[j] = hcnt;
	}

	// --- decide which quad needs to be aligned ---
	// find minimum
	int qmin = 4;
	int qminid;
	for (i = 0; i < 4; i++)
	{
		if (hquad[i] < qmin)
		{
			qmin = hquad[i];
			qminid = i;
		}
	}

	// return min count if requested
	if (min)
		*min = qmin;

	// and its id
	return(qminid);
}

int SpellMap::EditElevNbrDbl(int x, int y, int elv)
{
	int j, k;
	int hdbl[4] = { 0,0,0,0 };

	// --- for each corner ---
	for (j = 0; j < 4; j++)
	{
		for (k = 0; k < 3; k++)
		{
			// neighbour tile id
			int tile = (7 + k + j * 2) % 8;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// done if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// higher?
			int nelv = tiles[ConvXY(nxy)].elev;
			hdbl[j] |= (nelv > elv);
		}
	}

	return((hdbl[0] & hdbl[2] & !hdbl[1] & !hdbl[3]) || (hdbl[1] & hdbl[3] & !hdbl[0] & !hdbl[2]));
}

void SpellMap::EditElevNbrRule(uint8_t* flag, TTileElevMod* mod, int x, int y, int elv)
{
	int mxy = ConvXY(x, y);

	// check neigbouring quads for valid one
	int qmin;
	EditElevNbrQuad(x, y, elv, &qmin);
	// neighbor pair?
	int dbl = EditElevNbrDbl(x, y, elv);

	// is there some valid?
	if (qmin > 0 || dbl)
	{
		// nope, increase center tile
		elv++;

		// store it
		tiles[mxy].elev = elv;
		// tile modified flag
		flag[mxy] = 1;

		// and mark as modified
		mod->x = x;
		mod->y = y;
		mod->elev = elv;
		mod->edir = +1;
	}
}

void SpellMap::EditElevNbr(uint8_t* flag, int elv, int edir, int x, int y)
{
	int i;

	if (edir != 0)
		flag[ConvXY(x, y)] = 1;

	// no modified neighbour yet
	TTileElevMod mod[8];
	for (i = 0; i < 8; i++)
		mod[i].elev = -1;

	// === check slopes for each neighbour ===
	for (i = 0; i < 8 && edir != 0; i++)
	{
		// neighbour position
		MapXY nxy = GetNeighborTile8D(x, y, i);

		// done if outside map
		if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
			continue;

		// get neighbour elev
		int nelv = tiles[ConvXY(nxy)].elev;
		int nelv_o = nelv;

		// limit diference to +/-1
		if (nelv - elv > 1)
			nelv = elv + 1;
		else if (nelv - elv < -1)
			nelv = elv - 1;

		// modified?
		if (nelv != nelv_o)
		{
			// yaha
			tiles[ConvXY(nxy)].elev = nelv;
			flag[ConvXY(nxy)] = 1;

			// set neighbour modified flag
			mod[i].x = nxy.x;
			mod[i].y = nxy.y;
			mod[i].elev = nelv;
			mod[i].edir = nelv - nelv_o;
		}
	}


	// === check quads for center tile ===
	int qmin;
	int qminid = EditElevNbrQuad(x, y, elv, &qmin);

	// terrain lowered and quad invalid?
	if (qmin > 0 && edir < 0)
	{
		// yaha, fix quad

		// for every tile in quad
		for (i = 0; i < 3; i++)
		{
			// tile
			int tile = (7 + i + qminid * 2) % 8;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// done if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// neighbour elevation
			int nelv = tiles[ConvXY(nxy)].elev;

			// align if neighbour higher
			tiles[ConvXY(nxy)].elev = elv;
			flag[ConvXY(nxy)] = 1;

			// set neighbour modified flag
			mod[tile].x = nxy.x;
			mod[tile].y = nxy.y;
			if (nelv > elv)
				mod[tile].edir = -1;
			else
				mod[tile].edir = 0;
			mod[tile].elev = elv;
		}
	}

	// === check invalid pattern ===
	int dbl = EditElevNbrDbl(x, y, elv);
	if (dbl && edir <= 0)
	{
		for (i = 0; i < 2; i++)
		{
			int tile = 4 + i * 2;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// done if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// neighbour elevation
			int nelv = tiles[ConvXY(nxy)].elev;

			if (nelv > elv)
			{
				// align if neighbour higher
				tiles[ConvXY(nxy)].elev = elv;
				flag[ConvXY(nxy)] = 1;

				// set neighbour modified flag
				mod[tile].x = nxy.x;
				mod[tile].y = nxy.y;
				mod[tile].edir = -1;
				mod[tile].elev = elv;
			}
		}
	}


	// === check quads for every neighbouring tile ===
	for (i = 0; i < 8; i++)
	{
		// neighbour position
		MapXY nxy = GetNeighborTile8D(x, y, i);

		// done if outside map
		if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
			continue;

		// get neighbour elev
		int nelv = tiles[ConvXY(nxy)].elev;

		// and check/fix
		if (edir > 0)
		{
			EditElevNbrRule(flag, &mod[i], nxy.x, nxy.y, nelv);
		}
		else if (edir < 0)
		{
			int dbl = EditElevNbrDbl(nxy.x, nxy.y, nelv);
			if (dbl)
			{
				mod[i].x = nxy.x;
				mod[i].y = nxy.y;
				mod[i].elev = nelv;
				mod[i].edir = 0;
			}
		}
	}


	// === now repeat for all modified tiles ===
	for (i = 0; i < 8; i++)
	{
		if (mod[i].elev >= 0)
		{
			// modified
			EditElevNbr(flag, mod[i].elev, mod[i].edir, mod[i].x, mod[i].y);
		}
	}
}

void SpellMap::EditElevSlope(uint8_t* flag)
{
	int i, j, k, m;

	const char slopes[16] = { 'A','K','C','M','E','A','D','B','H','J','A','L','G','I','F','A' };

	// === mark modified area ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			// for each neighbour
			for (k = 0; k < 8 && flag[ConvXY(i, j)] == 1; k++)
			{
				// neighbour position				
				MapXY nxy = GetNeighborTile8D(i, j, k);

				// done if outside map
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// mark neigbours
				if (flag[ConvXY(nxy)] != 1)
					flag[ConvXY(nxy)] = 2;
			}
		}
	}

	// === find land slopes for each modified tile ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			if (flag[ConvXY(i, j)] > 0)
			{
				// center tile alt
				int alt = tiles[ConvXY(i, j)].elev;

				// corners
				int corn = 0x00;

				// check corner alts
				for (k = 0; k < 4; k++)
				{
					for (m = 0; m < 3; m++)
					{
						// neighbour tile id
						int tile = (7 + m + k * 2) % 8;

						// neighbour position
						MapXY nxy = GetNeighborTile8D(i, j, tile);

						// done if outside map
						if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
							continue;

						// current alt
						int nalt = tiles[ConvXY(nxy)].elev;
						if (nalt > alt)
							break;
					}

					// store corner alt
					corn |= (((m != 3) ? 1 : 0) << k);
				}
				char slp = slopes[corn];

				// try to get some tile of requested slope
				char sprname[9] = "PLx00_00"; // this should exist in each terrain
				sprname[2] = slp;
				Sprite* sprite = terrain->GetSprite(sprname);
				if (!sprite)
					continue; // skip if not found, but this should not happen

				// assign new sprite to L1
				tiles[ConvXY(i, j)].SetL1(sprite);

				// remove objects?
				if (slp != 'A')
				{
					tiles[ConvXY(i, j)].SetL2(NULL, 0);
				}
			}
		}
	}
}

// fix textures after elevation change (only basic, need to implement full map retexture)
void SpellMap::EditElevText(uint8_t* flag)
{
	int i, j, k;

	// === mark modified area ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			// for each neighbour
			for (k = 0; k < 8 && flag[ConvXY(i, j)] == 2; k++)
			{
				// neighbour position
				MapXY nxy = GetNeighborTile8D(i, j, k);

				// done if outside map
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// mark neigbours
				if (flag[ConvXY(nxy)] == 0)
					flag[ConvXY(nxy)] = 3;
			}
		}
	}

	// === find land slopes for each modified tile ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			if (flag[ConvXY(i, j)] > 0)
			{
				// center tile alt
				int alt = tiles[ConvXY(i, j)].elev;

				Sprite* sprite = tiles[ConvXY(i, j)].L1;
				char slp = sprite->GetSlope();

				int msk = 0;
				int mskh = 0;
				if (slp == 'A')
				{
					// --- A slope ---
					for (k = 0; k < 4; k++)
					{
						// neighbour tile
						int tile = (7 + k * 2) % 8;
						MapXY nxy = GetNeighborTile8D(i, j, tile);

						// center tile alt
						int nalt = tiles[ConvXY(nxy)].elev;

						// build mask
						msk |= (nalt < alt ? 1 : 0) << k;
					}
				}
				else if (slp == 'D' || slp == 'G' || slp == 'J' || slp == 'M')
				{
					int sid = (slp - 'D') / 3;
					int did = (7 + 2 * sid) % 8;
					int uid = (7 + 2 * (sid + 2)) % 8;

					MapXY dxy = GetNeighborTile8D(i, j, did);
					MapXY uxy = GetNeighborTile8D(i, j, uid);
					//MapXY sxy = GetTileNeihgborXY(i,j,uid);

					if (tiles[ConvXY(dxy)].elev == alt)
						msk |= (1 << sid);

					Sprite* sprite = tiles[ConvXY(uxy)].L1;
					if (sprite->GetSlope() == 'A')
						msk |= (1 << ((sid + 2) % 4));

				}
				else if (slp == 'C' || slp == 'E' || slp == 'H' || slp == 'K')
				{
					int sid = (slp == 'C') ? 0 : ((slp - 'E') / 3 + 1);
					int dna = (5 + sid * 2) % 8;
					int dnb = (7 + sid * 2) % 8;
					int uid = (2 + sid * 2) % 8;

					MapXY dnaxy = GetNeighborTile8D(i, j, dna);
					MapXY dnbxy = GetNeighborTile8D(i, j, dnb);
					MapXY uxy = GetNeighborTile8D(i, j, uid);

					if (tiles[ConvXY(dnaxy)].elev == alt)
						msk |= (1 << ((sid + 3) % 4));
					if (tiles[ConvXY(dnbxy)].elev == alt)
						msk |= (1 << ((sid + 0) % 4));

					Sprite* sprite = tiles[ConvXY(uxy)].L1;
					if (sprite->GetSlope() == 'A')
						mskh |= (1 << ((sid + 2) % 4));
				}
				else
				{
					int sid = (slp == 'B') ? 2 : ((slp == 'F') ? 3 : ((slp - 'I') / 3));

					int una = (5 + sid * 2) % 8;
					int unb = (7 + sid * 2) % 8;
					int did = (2 + sid * 2) % 8;

					MapXY axy = GetNeighborTile8D(i, j, una);
					Sprite* spr1 = tiles[ConvXY(axy)].L1;
					MapXY bxy = GetNeighborTile8D(i, j, unb);
					Sprite* spr2 = tiles[ConvXY(bxy)].L1;
					if (spr1->GetSlope() == 'A' && spr2->GetSlope() == 'A')
					{
						msk |= (1 << ((sid + 0) % 4));
						msk |= (1 << ((sid + 3) % 4));
					}

					MapXY dxy = GetNeighborTile8D(i, j, did);
					if (tiles[ConvXY(dxy)].elev == alt)
						mskh |= (1 << ((sid + 2) % 4));
				}

				// search suitable sprite
				char name[9] = "PLxdd_??";
				name[2] = slp;
				name[3] = msk + '0' + ((msk > 9) ? ('A' - '0' - 10) : 0);
				name[4] = mskh + '0' + ((mskh > 9) ? ('A' - '0' - 10) : 0);
				Sprite* spr = terrain->GetSpriteWild(name, Terrain::RANDOM);

				if (spr)
				{
					// update sprite
					tiles[ConvXY(i, j)].SetL1(spr);
				}


			}
		}
	}


}




// get neighboring map tile pos
MapXY SpellMap::GetNeighborTile(MapXY xy, int quad)
{
	return(GetNeighborTile(xy.x, xy.y, quad));
}
MapXY SpellMap::GetNeighborTile(int x, int y, int quad)
{
	MapXY tile;
	if (quad > 4 || quad < 0)
		return(tile);

	// get neighbor
	const int y_ofs[4] = { -1,-1,+1,+1 };
	if (y & 1)
	{
		// odd row
		const int x_ofs[4] = { 0,-1,-1,0 };
		tile.x = x + x_ofs[quad];
	}
	else
	{
		// even row
		const int x_ofs[4] = { 1,0,0,1 };
		tile.x = x + x_ofs[quad];
	}
	tile.y = y + y_ofs[quad];

	// check range
	if (tile.y < 0 || tile.y >= y_size || tile.x < 0 || tile.x >= x_size)
	{
		tile.x = -1;
		tile.y = -1;
	}
	return(tile);
}


// returns XY of tiles neighboring the XY tile at angle = <0;7>
MapXY SpellMap::GetNeighborTile8D(MapXY mxy, int angle)
{
	return(GetNeighborTile8D(mxy.x, mxy.y, angle));
}
MapXY SpellMap::GetNeighborTile8D(int x, int y, int angle)
{
	const int xlsta[8] = { +1,+1, 0, 0,-1, 0, 0,+1 };
	const int xlstb[8] = { +1, 0, 0,-1,-1,-1, 0, 0 };
	const int ylst[8] = { 0,-1,-2,-1, 0,+1,+2,+1 };
	MapXY nxy;
	nxy.x = x + ((y & 1) ? xlstb[angle] : xlsta[angle]);
	nxy.y = y + ylst[angle];
	if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
		nxy = { -1,-1 };
	return(nxy);
}

// change elevation of terrain by step for all selected tiles
int SpellMap::EditElev(int step, TScroll* scroll)
{
	int i, j;

	// leave if map not loaded
	if (!IsLoaded())
		return(1);

	// default scroller
	if (!scroll)
		scroll = &scroller;

	// update map L1 flags
	SyncL1flags();

	// get selection tiles
	auto msel = GetSelections(scroll);
	if (!msel[0].IsSelected())
		return(2);

	// === for each selected ===
	int min = ELEV_MAX;
	int max = ELEV_MIN;
	for (i = 0; i < msel.size(); i++)
	{
		// selected tile
		int mxy = ConvXY(msel[i]);
		Sprite* sprite = tiles[mxy].L1;

		// tile slope
		char sn = sprite->name[2];

		// normal tile - use its alt
		int elv = tiles[mxy].elev;
		if (elv > max)
			max = elv;
		if (elv < min)
			min = elv;

		// find min/max
		if (sn != 'A' && step < 0)
		{
			// shaped tile - check neighbours
			for (j = 0; j < 8; j++)
			{
				MapXY nxy = GetNeighborTile8D(msel[i], j);

				// done if outside map
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// tile alt
				int nalt = tiles[ConvXY(nxy)].elev;

				if (nalt > max)
					max = nalt;
				if (nalt < min)
					min = nalt;
			}
		}
	}


	vector<TTileElevMod> elist;
	for (i = 0; i < msel.size(); i++)
	{
		// selected tile
		int mxy = ConvXY(msel[i]);
		Sprite* sprite = tiles[mxy].L1;

		// tile slope
		char sn = sprite->name[2];

		if (step > 0 || sn == 'A')
		{
			// update alt
			int elv = tiles[mxy].elev;
			int elv_o = elv;
			if ((step > 0 && elv == min) || (step < 0 && elv == max))
			{
				elv += step;
				if (elv < ELEV_MIN)
					elv = ELEV_MIN;
				if (elv > ELEV_MAX - 1)
					elv = ELEV_MAX - 1;
				tiles[mxy].elev = elv;

				// add tile to list of modified
				TTileElevMod pel;
				pel.x = msel[i].x;
				pel.y = msel[i].y;
				pel.edir = elv - elv_o; // delta elevation
				elist.push_back(pel);
			}
		}
		else
		{
			// shaped tile
			for (j = 0; j < 8; j++)
			{
				// skip if outside map
				MapXY nxy = GetNeighborTile8D(msel[i], j);
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// tile alt down
				int alt = tiles[ConvXY(nxy)].elev;
				int alt_o = alt;

				if (alt == max)
				{
					alt += step;
					if (alt < ELEV_MIN)
						alt = ELEV_MIN;
					if (alt > ELEV_MAX - 1)
						alt = ELEV_MAX - 1;
					tiles[ConvXY(nxy)].elev = alt;

					// add tile to list of modified
					TTileElevMod pel;
					pel.x = nxy.x;
					pel.y = nxy.y;
					pel.edir = alt - alt_o; // delta elevation
					elist.push_back(pel);
				}
			}
		}
	}

	// allocate modification flag array
	uint8_t* flag = new uint8_t[x_size * y_size];
	std::memset((void*)flag, 0x00, x_size * y_size * sizeof(uint8_t));

	for (i = 0; i < elist.size(); i++)
	{
		// selected tile
		int x = elist[i].x;
		int y = elist[i].y;

		// modify heigth
		int elv = tiles[ConvXY(x, y)].elev;

		if (elist[i].edir != 0)
		{
			// update elevations
			EditElevNbr(flag, elv, elist[i].edir, x, y);

			// update land slopes
			EditElevSlope(flag);
		}
	}
	for (i = 0; i < elist.size(); i++)
	{
		if (elist[i].edir != 0)
		{
			// update land slopes
			EditElevSlope(flag);
		}
	}
	/*for(i = 0; i < elist.size(); i++)
	{
		if(elist[i].edir != 0)
		{
			// update land textures
			EditElevText(flag);
		}
	}*/

	// apply textures
	ReTexture(flag);


	// loose memory
	delete[] flag;

	//DrawCMapSectorForce();

	return(0);
}

// this routine tries to fix textures of modified tiles
int SpellMap::ReTexture(uint8_t* modz, std::function<void(std::string)> status_cb)
{

	if (status_cb)
		status_cb("Texturing...");

	// shuffle context alternatives before texturing
	//terrain->ShuffleSpriteContext();

	SyncShading();

	dbg_ord.clear();

	// clear filter mask (using it to show failed textures)
	filter.assign(x_size * y_size, NULL);

	int mode = 0;

	if (mode == 0)
	{
		bool fail = false;

		vector<vector<Sprite*>> cand_map(x_size * y_size);
		vector<MapXY> tlist;
		vector<vector<MapXY>> tile_lists;

		while (!fail)
		{
			// all to non-assigned
			for (int k = 0; k < x_size * y_size; k++)
			{
				if (modz[k])
					modz[k] = 1;
				cand_map[k].clear();
			}

			// build ordered list of tiles to assign
			// using spiral order from outside from tile with most assigned neighbors			
			tlist.clear();
			tile_lists.clear();
			while (true)
			{
				// count fixed neghbors count for each unassigned tile
				vector<MapXY> mlist;
				vector<int> mcnt;
				for (int k = 0; k < x_size * y_size; k++)
				{
					if (modz[k] == 1)
					{
						MapXY mxy(k % x_size, k / x_size);
						mlist.push_back(mxy);
						int count = 0;
						for (int eid = 0; eid < 4; eid++)
						{
							MapXY nxy = GetNeighborTile(mxy, eid);
							if (nxy.IsSelected() && modz[ConvXY(nxy)] == 0)
								count++;
						}
						mcnt.push_back(count);
					}
				}
				if (!mlist.size())
					break; // done

				// add tile group to list of tile lists
				tile_lists.emplace_back();

				// max number of neghbors - start with this tile
				//int max_neig_cnt = *max_element(tncnt.begin(), tncnt.end());
				int max_neig = max_element(mcnt.begin(), mcnt.end()) - mcnt.begin();
				MapXY mxy = mlist[max_neig];

				// now spiral from initial tile to center ccw
				while (true)
				{
					// search first invalid edge (needed to follow inner edge of unassigned area)
					int edge_init = 0;
					for (int eid = 0; eid < 4; eid++)
					{
						MapXY nxy = GetNeighborTile(mxy, eid);
						if (nxy.IsSelected() && modz[ConvXY(nxy)] != 1)
						{
							edge_init = eid;
							break;
						}
					}
					// tile assigned
					modz[ConvXY(mxy)] = 2;
					tlist.push_back(mxy);
					tile_lists.back().push_back(mxy);

					// not find next tile of spiral
					int found = false;
					for (int eid = 0; eid < 4; eid++)
					{
						MapXY nxy = GetNeighborTile(mxy, (eid + edge_init) & 3);
						if (!nxy.IsSelected())
							continue;
						if (modz[ConvXY(nxy)] != 1)
							continue;
						mxy = nxy;
						found = true;
						break;
					}
					if (!found)
						break;
				}
				// repeat just in case there are several isolated islands of tiles to assign
			}
			// all to non-assigned
			for (int k = 0; k < x_size * y_size; k++)
				if (modz[k])
					modz[k] = 1;

			dbg_ord = tlist;


			// make map of possible candidates			
			for (auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);
				if (modz[mxy] == 0)
					continue;

				Sprite* spr = tiles[mxy].L1;
				auto ref_class = L1_flags[mxy];
				int ref_slope = spr->GetSlope();
				auto ref_obj_class = spr->GetToolClass();
				auto ref_obj_grp = spr->GetToolClassGroup();

				vector<Sprite*> cand_list;
				vector<Sprite*> cand_list2;
				cand_list.reserve(terrain->GetSpriteCount());
				cand_list2.reserve(terrain->GetSpriteCount());
				cand_list.clear();

				// -- for each search phase (1. har assigned reference, 2. candidates reference, 3. lookahead filter)
				int first_neighbor;
				int next_first_neighbor = true;
				for (int phase = 0; phase < 3; phase++)
				{
					// -- for each tile edge (neighbor):
					for (int eid = 0; eid < 4; eid++)
					{
						// neighboring tile
						MapXY o_nxy = GetNeighborTile(tile_xy, eid);
						if (!o_nxy.IsSelected())
							continue; // outside map					
						int nxy = ConvXY(o_nxy);

						// neighbor tile
						Sprite* neig = tiles[nxy].L1;
						auto neig_class = L1_flags[nxy];
						auto neig_obj_class = neig->GetToolClass();
						auto neig_obj_grp = neig->GetToolClassGroup();

						// neighbor edge index
						int eid180 = (eid + 2) & 3;

						cand_list2.clear();

						first_neighbor = next_first_neighbor;

						if (phase == 0)
						{
							// -- 1. phase: make candidate list based on hard assigned neihbors only						
							if (modz[nxy] == 0)
							{
								// for each context sprite:
								for (int k = 0; k < neig->GetContextCount(eid180, ref_slope); k++)
								{
									Sprite* cspr = neig->GetContext(eid180, ref_slope, k);
									int is_object = cspr->GetFlags() & Sprite::IS_OBJECT;
									//int is_object = true;
									// skip if class not match
									if (cspr->GetFlags() != ref_class)
										continue;
									if (is_object && cspr->GetToolClass() != ref_obj_class)
										continue;
									if (is_object && ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
										continue;
									if (!CheckTileShading(tile_xy, cspr))
										continue;

									if (first_neighbor)
									{
										// checking first neighbor: just add candidate to list
										next_first_neighbor = false;
										cand_list.push_back(cspr);
									}
									else
									{
										// checking next neighbor: select only previous candidate that matches the new one (if there is some)
										if (find(cand_list.begin(), cand_list.end(), cspr) != cand_list.end())
											cand_list2.push_back(cspr);
									}
								}
								if (!first_neighbor)
									cand_list = cand_list2; // move temp candidate list to working one for next edge test
							}
						}
						else if (phase == 1)
						{
							// -- 2. phase: filter candidate list by previously assigned candidates
							if (cand_map[nxy].size())
							{
								// process each candidate:
								for (auto& cand : cand_map[nxy])
								{
									// for each context sprite of neighbor:
									for (int k = 0; k < cand->GetContextCount(eid180, ref_slope); k++)
									{
										Sprite* cspr = cand->GetContext(eid180, ref_slope, k);
										int is_object = cspr->GetFlags() & Sprite::IS_OBJECT;
										//int is_object = true;
										// skip if class not match
										if (cspr->GetFlags() != ref_class)
											continue;
										if (is_object && cspr->GetToolClass() != ref_obj_class)
											continue;
										if (is_object && ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
											continue;
										if (!CheckTileShading(tile_xy, cspr))
											continue;

										if (first_neighbor)
										{
											next_first_neighbor = false;
											// checking first neighbor: just add candidate to list
											if (find(cand_list.begin(), cand_list.end(), cspr) == cand_list.end())
												cand_list.push_back(cspr); // add only if no exist in list
										}
										else
										{
											// checking next neighbor: select only previous candidate that matches the new one (if there is some)
											if (find(cand_list.begin(), cand_list.end(), cspr) != cand_list.end())
												if (find(cand_list2.begin(), cand_list2.end(), cspr) == cand_list2.end())
													cand_list2.push_back(cspr);
										}
									}
								}
								if (!first_neighbor)
									cand_list = cand_list2; // move temp candidate list to working one for next edge test
							}
						}
						else if (phase == 2)
						{
							// 3. phase: look ahead to yet not assigned tiles and filter by their classes and stuff...

							/*for(const auto & cspr : terrain->sprites)
							{
								// skip nor matching types
								bool is_object = cspr->GetFlags() & Sprite::IS_OBJECT;
								if(cspr->GetSlope() != ref_slope)
									continue;
								if(cspr->GetFlags() != ref_class)
									continue;
								if(is_object && cspr->GetToolClass() != ref_obj_class)
									continue;
								if(is_object && ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
									continue;

								// for each context of this candidate in current direction (edge):
								// check if at least one context has required classes
								bool pass = false;
								for(int k = 0; k < cspr->GetContextCount(eid,ref_slope); k++)
								{
									Sprite* pspr = cspr->GetContext(eid,ref_slope,k);
									bool is_object = pspr->GetFlags() & Sprite::IS_OBJECT;
									// skip if class not match
									if(pspr->GetFlags() != neig_class)
										continue;
									if(is_object && pspr->GetToolClass() != neig_obj_class)
										continue;
									if(is_object && ref_obj_class && pspr->GetToolClassGroup() != neig_obj_grp)
										continue;
									pass = true;
									break;
								}
								if(!pass)
									continue;


								if(first_neighbor)
								{
									// checking first neighbor: just add candidate to list
									cand_list.push_back(cspr);
								}
								else
								{
									// checking next neighbor: select only previous candidate that matches the new one (if there is some)
									for(const auto& cc : cand_list)
									{
										if(cc == cspr)
										{
											cand_list2.push_back(cspr);
											break;
										}
									}
								}
							}*/
						}
					}
				}

				if (!cand_list.size())
				{
					// FAILED: no candidate found for this tile
					// this is likely caused by invalid surounding

					// mask red failed tile
					filter[mxy] = terrain->filter.redpal;

					fail = true;
					continue;
				}

				// store candidate list to candidate map
				cand_map[mxy] = cand_list;

			}
			if (fail)
			{
				if (status_cb)
					status_cb("Texturing ... failed initial search of tile candidates! Try invalidate region.");
				return(1);
			}

			// remove alternative candiates (pick one)
			for (auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);

				auto cand_list = cand_map[mxy];
				cand_map[mxy].clear();
				int count = cand_list.size();

				vector<int> done(count, false);
				vector<Sprite*> cand_list2;
				cand_list2.reserve(count);

				for (int cid = 0; cid < count; cid++)
				{
					auto& cand = cand_list[cid];
					if (done[cid])
						continue;
					// mark this candidate done
					done[cid] = true;
					cand_list2.push_back(cand);

					// mark all alternatives as done
					for (int aid = cid + 1; aid < count; aid++)
					{
						auto& alt = cand_list[aid];
						if (!done[aid] && cand->CompareSpriteContextAlt(alt))
						{
							done[aid] = true;
							cand_list2.push_back(alt);
						}
					}
					// select random altarnative and store to candidates map
					int count2 = cand_list2.size();
					if (count2 > 1)
						cand_map[mxy].push_back(cand_list2[rand() % count2]);
					else
						cand_map[mxy].push_back(cand_list2[0]);
				}
			}

			/*for(auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);
				if(modz[mxy] == 0)
					continue;

				Sprite* spr = L1[mxy];
				auto ref_class = L1_flags[mxy];
				int ref_slope = spr->GetSlope();
				auto ref_obj_class = spr->GetToolClass();
				auto ref_obj_grp = spr->GetToolClassGroup();

				// initial list of candidates
				vector<Sprite*> cand_list;
				cand_list = cand_map[mxy];
				cand_map[mxy].clear();

				// process each candidate:
				for(auto & cand : cand_list)
				{
					// for each tile edge (neighbor):
					int pass = true;
					for(int eid = 0; eid < 4; eid++)
					{
						// neighboring tile
						MapXY o_nxy = GetNeighborTile(tile_xy.x,tile_xy.y,eid);
						if(!o_nxy.IsSelected())
							continue; // outside map
						int nxy = ConvXY(o_nxy);
						if(modz[nxy] != 1)
							continue; // not unassined tile

						// neighbor edge index
						int eid180 = (eid + 2)&3;

						// for each neighbor candidate:
						int found = false;
						for(auto & neig : cand_map[nxy])
						{
							// for each context sprite of neighbor:
							for(int k = 0; k < neig->GetContextCount(eid180,ref_slope); k++)
							{
								Sprite* cspr = neig->GetContext(eid180,ref_slope,k);
								if(cspr == cand)
								{
									// at least one potential neighbor allowed at this edge
									found = true;
									break;
								}
							}
							if(found)
								break;
						}
						if(!found)
						{
							// this edge's nighbor does not allow this tile candidate
							pass = false;
							break;
						}
					}
					if(pass)
					{
						// place only allowed candidates to filtered list
						cand_map[mxy].push_back(cand);
					}
				}

				if(!cand_map[mxy].size())
				{
					// FAILED: no candidate found for this tile
					// this is likely caused by invalid surounding

					// mask red failed tile
					filter[mxy] = terrain->filter.redpal;

					fail = true;
				}
			}*/
			if (fail)
			{
				if (status_cb)
					status_cb("Texturing ... failed filtering of tile candidates! Try invalidate region.");
				return(1);
			}


			// -- hard assign tiles where only one candidate exists:
			int repeat = false;
			for (auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);
				if (modz[mxy] == 0)
					continue;
				if (cand_map[mxy].size() <= 1)
				{
					// single candidate: hard assign, mark as assigned
					tiles[mxy].SetL1(cand_map[mxy][0]);
					modz[mxy] = 0;
					repeat = true;
				}
			}
			if (!repeat)
				break;
		}

		// -- build minimalist list of possible neighbors for each possible candidate of each map tile to assing:
		vector<vector<vector<vector<Sprite*>>>> cand_map_neig(x_size * y_size);
		for (auto& tile_xy : tlist)
		{
			int mxy = ConvXY(tile_xy);
			auto& cand_list = cand_map[mxy];

			// allocate list for each candidate
			cand_map_neig[mxy].resize(cand_list.size());

			// for each candidate in list:			
			for (int cid = 0; cid < cand_list.size(); cid++)
			{
				Sprite* cand = cand_list[cid];

				// allocate list for each edge
				cand_map_neig[mxy][cid].resize(4);

				// for each edge:
				for (int eid = 0; eid < 4; eid++)
				{
					MapXY nxy_pos = GetNeighborTile(tile_xy.x, tile_xy.y, eid);
					if (!nxy_pos.IsSelected())
						continue;
					int nxy = ConvXY(nxy_pos);

					// skip hard assigned tile edges
					if (modz[nxy] == 0)
						continue;

					/*Sprite* spr = L1[nxy];
					auto ref_class = L1_flags[nxy];
					int ref_slope = spr->GetSlope();
					auto ref_obj_class = spr->GetToolClass();
					auto ref_obj_grp = spr->GetToolClassGroup();*/

					// neighbor slope
					auto neig_slope = tiles[nxy].L1->GetSlope();

					// for each neighbor candidate of this candidate:
					for (int nid = 0; nid < cand->GetContextCount(eid, neig_slope); nid++)
					{
						Sprite* neig = cand->GetContext(eid, nid);

						// check match with local map neghbors candidates:
						for (const auto& nspr : cand_map[nxy])
						{
							if (neig == nspr)
							{
								// add candidate to list
								cand_map_neig[mxy][cid][eid].push_back(neig);
								break;
							}
						}
					}
				}
			}
		}

		string str = "";
		for (auto& cmap : cand_map)
		{
			if (cmap.size())
			{
				str = str + string_format("%d ", cmap.size());
			}
		}
		if (status_cb)
			status_cb("Texturing ... candidate list: " + str);

		//return(0);

		// randomizer seed
		unsigned seed = std::chrono::system_clock::now().time_since_epoch().count();

		// -- texturing start: for each isolated tiles group
		for (const auto& tile_list : tile_lists)
		{

			// reset all to non-assigned again
			for (int k = 0; k < x_size * y_size; k++)
			{
				if (modz[k])
					modz[k] = 1;
			}

			// candidate index map (points to candidate in cand_map[][index])
			vector<int> index_map(x_size * y_size, -1);
			vector<vector<int>> cand_lists(x_size * y_size);



			int level = 0;
			while (true)
			{
				// this tile
				auto tile_xy = tile_list[level];
				int mxy = ConvXY(tile_xy);

				// this tile candidate index
				int& index = index_map[mxy];

				// this tile
				if (index < 0)
				{
					// this level is still empty: fill in all possible tiles based on known tiles and known classes around

					// local candidate buffers (temp data, two swappable buffers)
					vector<Sprite*> cand_buf[2];
					auto* cand1 = &cand_buf[0];
					auto* cand2 = &cand_buf[1];

					// start with entire candidate list
					*cand1 = cand_map[mxy];
					cand2->reserve(cand1->size());
					cand2->clear();

					// for each edge (neighbor)
					for (int eid = 0; eid < 4; eid++)
					{
						int eid180 = (eid + 2) & 3;
						// neighbor xy
						MapXY nxy_pos = GetNeighborTile(tile_xy, eid);
						if (!nxy_pos.IsSelected())
							continue;
						int nxy = ConvXY(nxy_pos);
						// test only assigned tiles, but not hard assigned
						if (modz[nxy] != 2)
							continue;

						// filter candidate list by neighbor list						
						int neig_index = cand_lists[nxy][index_map[nxy]];
						auto& neig_list = cand_map_neig[nxy][neig_index][eid180];
						cand2->assign(cand1->size(), NULL);
						for (int k = 0; k < cand1->size(); k++)
						{
							if (cand1->at(k) && find(neig_list.begin(), neig_list.end(), cand1->at(k)) != neig_list.end())
								cand2->at(k) = cand1->at(k);
						}
						auto temp = cand1;
						cand1 = cand2;
						cand2 = temp;
					}

					// store candidate list (storing indexes of candidates selected from cand_map[][])
					cand_lists[mxy].reserve(cand1->size());
					cand_lists[mxy].clear();
					for (int k = 0; k < cand1->size(); k++)
					{
						if (cand1->at(k))
							cand_lists[mxy].push_back(k);
					}

					// shuffle candidates					
					std::shuffle(cand_lists[mxy].begin(), cand_lists[mxy].end(), std::default_random_engine(seed));

					// reset candidate index
					index = 0;
				}


				if (index >= cand_lists[mxy].size())
				{
					// all candidates tested (unsuccessfully) 

					// mark current position back as not assigned
					modz[mxy] = 1;

					// invalidate this level
					index = -1;

					// move level back
					level--;

					// move previous level index
					if (level >= 0)
					{
						auto tile_xy = tile_list[level];
						int mxy = ConvXY(tile_xy);
						index_map[mxy]++;
					}



				}
				else
				{
					// some candidate found
					Sprite* spr = cand_map[mxy][cand_lists[mxy][index]];

					// put new sprite to current position
					tiles[mxy].SetL1(spr);
					// mark it as temporarily assigned
					modz[mxy] = 2;

					// move to next level					
					level++;
				}

				if (level < 0)
				{
					// search failed:

					if (status_cb)
						status_cb("Texturing ... failed!");

					break;
				}
				if (level >= tile_list.size())
				{
					// texturing done with success:

					if (status_cb)
						status_cb("Texturing ... done!");

					break;
				}
			}

		}


	}
	else if (mode == 1)
	{
		// make list of modified tiles (zig-zag order)
		vector<MapXY> tlist;
		MapXY mxy;
		/*mxy.x = 0;
		mxy.y = 0;
		while(mxy.y < y_size)
		{
			while(mxy.x < x_size)
			{
				if(modz[ConvXY(mxy)])
				{
					tlist.push_back(mxy);
					modz[ConvXY(mxy)] = 1;
				}
				mxy.x++;
			}
			mxy.y++;
			if(mxy.y >= y_size)
				break;
			while(mxy.x > 0)
			{
				mxy.x--;
				if(modz[ConvXY(mxy)])
				{
					tlist.push_back(mxy);
					modz[ConvXY(mxy)] = 1;
				}
			}
			mxy.y++;
		}*/
		// all to non-assigned
		for (int k = 0; k < x_size * y_size; k++)
		{
			if (modz[k])
				modz[k] = 1;
		}
		// search initial tile
		for (int k = 0; k < x_size * y_size; k++)
		{
			if (modz[k])
			{
				mxy.x = k % x_size;
				mxy.y = k / x_size;
				tlist.push_back(mxy);
				modz[k] = 2; // assigned
				break;
			}
		}
		// now spiral from initial tile to center ccw
		while (true)
		{
			bool found = false;
			for (int eid = 0; eid < 4; eid++)
			{
				MapXY nxy = GetNeighborTile(mxy, eid);
				if (modz[ConvXY(nxy)] != 1)
					continue;
				mxy = nxy;
				tlist.push_back(mxy);
				modz[ConvXY(nxy)] = 2; // assigned
				found = true;
				break;
			}
			if (!found)
				break;
		}
		// reset all to non-assigned again
		for (int k = 0; k < x_size * y_size; k++)
		{
			if (modz[k])
				modz[k] = 1;
		}



		// make local candidate flags array
		Sprite** cand = new Sprite * [terrain->GetSpriteCount()];
		Sprite** cand2 = new Sprite * [terrain->GetSpriteCount()];


		vector<SpellMapTxt> seq;

		int level = 0;
		while (1)
		{
			if (level >= seq.size())
			{
				// new level
				SpellMapTxt rec;
				seq.push_back(rec);
			}

			// this level
			SpellMapTxt* rec = &seq[level];

			// this tile
			MapXY mxy = tlist[level];
			if (!rec->TilesCount())
			{
				// this level is still empty: fill in all possible tiles based on known tiles and known classes around

				// ref tile
				Sprite* spr = tiles[ConvXY(mxy)].L1;
				uint32_t ref_flags = L1_flags[ConvXY(mxy)];
				uint32_t ref_obj_class = spr->GetToolClass();
				uint32_t ref_obj_grp = spr->GetToolClassGroup();

				// step 1: make list based on already assigned tiles
				int cand_N = 0;
				for (int eid = 0; eid < 4; eid++)
				{
					// checking first neghbor?
					bool first_neighbor = (cand_N == 0);
					// neighbor tile
					MapXY nxy = GetNeighborTile(mxy, eid);
					if (!nxy.IsSelected())
						continue;
					// skip if not yet assigned
					if (modz[ConvXY(nxy)] == 1)
						continue;
					// neighbor edge index
					int eid180 = (eid + 2) & 3;
					// neighbor tile
					Sprite* neig = tiles[ConvXY(nxy)].L1;

					int neig_slope = spr->GetSlope();

					// for each context sprite:
					std::memset((void*)cand2, 0, cand_N * sizeof(Sprite*));
					for (int k = 0; k < neig->GetContextCount(eid180, neig_slope); k++)
					{
						Sprite* cspr = neig->GetContext(eid180, neig_slope, k);
						// skip if class not match
						if (cspr->GetFlags() != ref_flags)
							continue;
						if (cspr->GetToolClass() != ref_obj_class)
							continue;
						if (ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
							continue;


						if (first_neighbor)
						{
							// checking first neighbor: just add candidate to list
							cand[cand_N++] = cspr;
						}
						else
						{
							// checking next neighbor: need to check overlap with previous neighbor						
							for (int m = 0; m < cand_N; m++)
							{
								if (cand[m] == cspr)
									cand2[m] = cspr;
							}
						}
					}
					if (!first_neighbor)
					{
						Sprite** temp = cand;
						cand = cand2;
						cand2 = temp;
					}
				}

				// step 2: reduce list using remaining unassigned neighbors based on their classes
				//         this is kind of look ahead to get rid of candidates that at not assignable anyways
				//         so each of the candidates from step 1 must have at least one own candidate neighbor
				//   for each candidate:
				for (int cid = 0; cid < cand_N; cid++)
				{
					// skip unassigned candidate items
					Sprite* cspr = cand[cid];
					if (!cspr)
						continue;

					// for each neighbor:
					for (int eid = 0; eid < 4; eid++)
					{
						// neighbor tile
						MapXY nxy = GetNeighborTile(mxy, eid);
						if (!nxy.IsSelected())
							continue;
						// skip if assigned
						if (modz[ConvXY(nxy)] != 1)
							continue;

						int neig_slope = tiles[ConvXY(nxy)].L1->GetSlope();

						// for each context of candidate:
						bool allow = false;
						for (int k = 0; k < cspr->GetContextCount(eid, neig_slope); k++)
						{
							Sprite* nspr = cspr->GetContext(eid, neig_slope, k);
							// skip if neighbor class not match what should be in the position
							if (nspr->GetFlags() != L1_flags[ConvXY(nxy)])
								continue;
							allow = true;
							break;
						}
						if (!allow)
						{
							// not possible candidate: remove it from list
							cand[cid] = NULL;
							break;
						}
					}
				}
				// make condensed candidate list
				for (int m = 0; m < cand_N; m++)
				{
					if (cand[m])
						rec->AddTile(cand[m]);
				}
				// reset candidate index
				rec->Shuffle();
				rec->SetIndex();
			}

			// get candidate
			Sprite* spr = rec->GetTile();
			// move to next tile
			rec->NextIndex();
			if (!spr)
			{
				// all candidates tested (unsuccessfully) 

				// mark current position back as not assigned
				modz[ConvXY(mxy)] = 1;

				// move level back
				level--;
				// remove last level from stack
				seq.pop_back();
			}
			else
			{
				// some match found

				// put new sprite to current position
				tiles[ConvXY(mxy)].SetL1(spr);
				// mark it as temporarily assigned
				modz[ConvXY(mxy)] = 2;

				// move to next level
				level++;

				// reset search index
				/*if(level < seq.size())
					seq[level].SetIndex();*/
			}

			if (level < 0)
			{
				// search failed:

				if (status_cb)
					status_cb("Texturing ... failed!");

				break;
			}
			if (level >= tlist.size())
			{
				// texturing done with success:

				if (status_cb)
					status_cb("Texturing ... done!");

				break;
			}
		}

		delete[] cand;
		delete[] cand2;

	}



	return(0);
}


// invalidate region of map (retexture)
int SpellMap::IvalidateTiles(vector<MapXY> tiles, std::function<void(std::string)> status_cb)
{
	// leave if map not loaded
	if (!IsLoaded())
		return(1);

	// get selection tiles
	if (!tiles.size() || !tiles[0].IsSelected())
		return(2);

	// update map L1 flags
	SyncL1flags();

	// allocate modification flag array
	vector<uint8_t> flag(x_size * y_size, 0);

	// === for each selected ===
	for (auto& xy : tiles)
	{
		// selected tile
		int mxy = ConvXY(xy);
		// set modified flag
		flag[mxy] = 1;
	}

	// apply textures
	ReTexture(flag.data(), status_cb);

	return(0);
}



int SpellMapTxt::TilesCount()
{
	return(tile_list.size());
}
// add tile to list
void SpellMapTxt::AddTile(Sprite* tile)
{
	tile_list.push_back(tile);
}
// clear tile list
void SpellMapTxt::ClearTiles()
{
	tile_list.clear();
}
// set tile index in the list
int SpellMapTxt::SetIndex(int id)
{
	if (id >= tile_list.size())
		return(1);
	index = id;
	return(0);
}
// shuffle candidates order
void SpellMapTxt::Shuffle()
{
	unsigned seed = std::chrono::system_clock::now().time_since_epoch().count();
	std::shuffle(tile_list.begin(), tile_list.end(), std::default_random_engine(seed));
}
// move tile index forward, return 1 if outside
int SpellMapTxt::NextIndex()
{
	index++;
	if (index >= tile_list.size())
		return(1);
	return(0);
}
// get current tile from list or -1 if empty
Sprite* SpellMapTxt::GetTile(int id)
{
	if (!tile_list.size() || index >= tile_list.size())
		return(NULL);
	if (id >= 0)
		return(tile_list[id]);
	else
		return(tile_list[index]);
}


// update L1 class flags using current L1 sprite array (should be called whenever L1 was modified)
void SpellMap::SyncL1flags()
{
	// for each tile:
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			L1_flags[ConvXY(x, y)] = tiles[ConvXY(x, y)].L1->GetFlags();
		}
	}
}

// update map shading flags
void SpellMap::SyncShading()
{
	shading.assign(x_size * y_size, 0);
	shading_mask.assign(x_size * y_size, 0);

	Sprite ref;
	Sprite neig;

	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			int mxy = ConvXY(x, y);
			for (int eid = 0; eid < 4; eid++)
			{
				int eid180 = (eid + 2) & 3;
				auto nxy_pos = GetNeighborTile(x, y, eid);
				int nxy = ConvXY(nxy_pos);

				if (nxy_pos.IsSelected())
				{
					// make two fake sprites					
					ref.name.assign(9, '_');
					ref.name[2] = tiles[mxy].L1->name[2];
					neig.name.assign(9, '_');
					neig.name[2] = tiles[nxy].L1->name[2];

					if (ref.name[2] == 'M')
						ref.name[2] *= 1;

					// try to find valid edge shading combination
					ref.SetShadingFlags(0xFF00 | 0);
					neig.SetShadingFlags(0xFF00 | 0);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 0 << eid;
						continue;
					}
					ref.SetShadingFlags(0xFF00 | 1 << eid);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 1 << eid;
						continue;
					}
					neig.SetShadingFlags(0xFF00 | 1 << eid180);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 1 << eid;
						continue;
					}
					ref.SetShadingFlags(0xFF00 | 0);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 0 << eid;
						continue;
					}
				}
				else
				{
					// undecided
					shading_mask[mxy] |= 1 << eid;
				}
			}
		}
	}

}
// check tile candidate has allowed shading
int SpellMap::CheckTileShading(MapXY& pos, Sprite* spr)
{
	int mxy = ConvXY(pos);
	int ref_flag = shading[mxy] & 0x0F;
	int ref_mask = shading[mxy] & 0x0F;
	int spr_flag = spr->GetShadingFlags() & 0x0F;
	int spr_mask = spr->GetShadingMask() & 0x0F;

	// ignore edges that are masked by reference
	ref_flag &= ~ref_mask;
	spr_flag &= ~ref_mask;
	// ignore edge that are masked by sprite
	ref_flag &= ~spr_mask;
	spr_flag &= ~spr_mask;
	return(ref_flag == spr_flag);
}

// update sprite context based on selected map tiles
int SpellMap::BuildSpriteContext()
{
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			// for each selection
			int mxy = ConvXY(x, y);
			if (!select[mxy])
				continue;

			// get center tile
			auto& this_tile = tiles[mxy];
			Sprite* tile = tiles[mxy].L1;
			int tid = terrain->GetSpriteID(tile);
			if (tid < 0)
				return(1);

			// for each neighbor
			for (int qid = 0; qid < 4; qid++)
			{
				// get neighbor
				auto nxy = GetNeighborTile(x, y, qid);
				if (nxy.IsSelected())
				{
					// add to list
					Sprite* sprite = tiles[ConvXY(nxy)].L1;
					terrain->sprites[tid]->AddContext(qid, sprite);
				}
			}

			// get map layer 2 flags from all sprites
			if (this_tile.flags && this_tile.L2)
			{
				// layer 2 object exist
				this_tile.L2->SetMapFlags(this_tile.flags);
			}
			else if (this_tile.flags)
			{
				// layer 1 only exist
				this_tile.L1->SetMapFlags(this_tile.flags);
			}
		}
	}

	return(0);
}

// auto scan map for objects consisting of DMA?_??? sprites, make non-duplicate objects
int SpellMap::BuildHouseObjects()
{
	// make or get target toolset
	std::string toolset_name = "DMA?_??? objects";
	auto toolset_id = terrain->GetToolSetID(toolset_name);
	if (toolset_id < 0)
	{
		terrain->AddToolSet(toolset_name, "Auto generated DMA?_??? objects");
		toolset_id = terrain->GetToolSetID(toolset_name);
		terrain->SetToolSetGlyphScalingMode(toolset_id, SpellToolsGroup::SCALE_MEAN);
		terrain->SetToolSetGlyphScaling(toolset_id, 100, 80);
	}
	SpellTool tool;
	tool.Set(toolset_id, -1);
	int house_id = 1 + terrain->GetToolObjects(tool).size();

	// used tiles flags
	std::vector<int> used(tiles.size(), 0);

	// for each tile:
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			int pxy = ConvXY(x, y);
			if (used[pxy])
				continue;
			auto tile = tiles[pxy];

			std::vector<MapXY> xylist;
			int found = BuildHouseObjectsScan(used, xylist, x, y);
			if (!found)
				continue;
			// found some house object



			// make list of object sprites
			auto L1_list = GetL1sprites(xylist);
			auto L2_list = GetL2sprites(xylist);
			auto flag_list = GetFlags(xylist);
			auto pnm_list = GetPNMs(xylist);

			// make object
			std::string name = string_format("House #%02d", house_id);
			if (!pnm_list.empty())
				name += " + PNM";
			SpellObject* obj = new SpellObject(xylist, L1_list, L2_list, flag_list, pnm_list, (uint8_t*)terrain->pal, name);

			// check duplicates
			if (terrain->CheckObjectDuplicates(obj, false))
			{
				delete obj;
				continue;
			}

			// add to list
			terrain->AddObject(obj);
			obj->SetToolClass(toolset_id + 1);
			house_id++;
		}
	}

	return(0);
}
int SpellMap::BuildHouseObjectsScan(std::vector<int>& used, std::vector<MapXY>& list, int x, int y)
{
	// add this tile to list
	int pxy = ConvXY(x, y);
	auto tile = tiles[pxy];
	if (!wildcmp("DMA?_???", tile.L1->name.c_str()))
		return(0);

	// we have suspect house tile
	used[pxy] = 1;
	list.emplace_back(x, y);
	int found = 1;

	// for each neighbor
	for (int q = 0; q < 4; q++)
	{
		if (tile.L1->GetEdgeClass(q))
			continue; // skip non-generic edge directions
		auto npos = GetNeighborTile(x, y, q);
		if (!npos.IsSelected())
			continue; // skip map outsiders
		int nxy = ConvXY(npos);
		if (used[nxy])
			continue; // skip already tested tiles
		// try look further
		found += BuildHouseObjectsScan(used, list, npos.x, npos.y);
	}

	return(found);
}


// place/remove start/escape tiles to map data
int SpellMap::PlaceStartEscape(vector<MapXY>& posxy, std::vector<MapXY>& start, std::vector<MapXY>& escape, std::vector<MapXY>& target, int spec_tile_type)
{
	if (posxy.empty())
		return(1);

	std::vector<MapXY>* list;
	std::vector<std::vector<MapXY>*> other_lists;
	if (spec_tile_type == SpellMap::SPEC_TILE_START)
	{
		list = &start;
		other_lists = { &escape, &target };
	}
	else if (spec_tile_type == SpellMap::SPEC_TILE_ESCAPE)
	{
		list = &escape;
		other_lists = { &start, &target };
	}
	else if (spec_tile_type == SpellMap::SPEC_TILE_TARGET)
	{
		list = &target;
		other_lists = { &start, &escape };
	}
	else
		return(1);

	std::vector<MapXY> new_list = *list;
	for (auto& new_pos : posxy)
	{
		if (new_pos.x < 0 || new_pos.y < 0 || new_pos.x >= x_size || new_pos.y >= y_size)
			continue;
		auto old_pos = std::find(new_list.begin(), new_list.end(), new_pos);
		bool is_there = old_pos != new_list.end();
		if (!is_there)
		{
			// add new tile
			new_list.push_back(new_pos);

			// make sure the same tile is not in the other lists!
			for (auto other_list : other_lists)
			{
				auto other_pos = std::find(other_list->begin(), other_list->end(), new_pos);
				if (other_pos != other_list->end())
					other_list->erase(other_pos);
			}
		}
		else
		{
			// remove tile
			new_list.erase(old_pos);
		}
	}
	*list = new_list;
	return(0);
}

// Edit map class
int SpellMap::EditClass(vector<MapXY>& selection, SpellTool* tool, std::function<void(std::string)> status_cb)
{
	// leave if map not loaded
	if (!IsLoaded())
		return(1);




	// update map L1 flags
	SyncL1flags();

	if (tool->isObject())
		return(1);

	// get tool sprites
	/*auto tool_sprites = terrain->GetToolSprites(*tool);
	if(!tool_sprites.empty() && tool_sprites[0]->land_type == 0)
	{
		if(tool_sprites[0] == start_sprite)
		{
			PlaceStartEscape(selection, SpellMap::SPEC_TILE_START);
			return(0);
		}
		if(tool_sprites[0] == escape_sprite)
		{
			PlaceStartEscape(selection,SpellMap::SPEC_TILE_ESCAPE);
			return(0);
		}
		if(tool_sprites[0] == target_sprite)
		{
			PlaceStartEscape(selection,SpellMap::SPEC_TILE_TARGET);
			return(0);
		}

		// is objects layer tool
		PasteRandSprites(tiles, selection, tool_sprites, true);
		return(0);
	}*/


	if (status_cb)
		status_cb("Changing terrain class...");

	// get tool selection
	auto [tool_id, item_id] = tool->GetTool();

	Sprite* tspr = NULL;
	for (auto const& sid : terrain->sprites)
	{
		if (sid->GetToolClass() == tool_id + 1 &&
			sid->GetToolClassGroup() == item_id + 1 &&
			(sid->GetGlyphFlags() & Sprite::IS_TOOL_ITEM_GLYPH))
		{
			// matching sprite found: 
			tspr = sid;
			break;
		}
	}

	if (!tspr)
		return(1);


	// make modified flags array
	uint8_t* modz = new uint8_t[x_size * y_size];
	std::memset((void*)modz, 0, x_size * y_size);


	typedef struct {
		MapXY pos;
		uint32_t flags;
	}Task;
	vector<Task> task_list;

	// make initial list of tasks to do
	for (auto& tsel : selection)
	{
		Task task = { tsel, tspr->GetFlags() };
		task_list.push_back(task);
	}

	for (int tid = 0; tid < task_list.size(); tid++)
	{
		Task task = task_list[tid];

		uint32_t tool_flags = task.flags;

		uint32_t terr_base = (Sprite::CLASS_DARK_GRASS | Sprite::IS_SAND | Sprite::IS_MUD | Sprite::IS_SWAPM | Sprite::IS_BLOOD | Sprite::IS_WATER);
		uint32_t mask_others = terr_base & ~tool_flags;

		if (task.pos.IsSelected())
		{
			int pxy = ConvXY(task.pos);

			if (modz[pxy])
				continue;

			auto flag = L1_flags[pxy];

			if (tool_flags & Sprite::IS_GRASS)
			{
				if (flag & Sprite::IS_GRASS)
				{
					flag = tool_flags;
				}
				else
				{
					flag |= tool_flags;
					flag &= ~Sprite::IS_RIDGE;
				}
			}
			else if (tool_flags & terr_base)
			{
				if (flag & tool_flags)
				{
					flag &= ~Sprite::IS_GRASS;
				}
				else
				{
					if (flag & mask_others)
						flag |= Sprite::IS_GRASS;
					flag |= tool_flags;
					flag &= ~mask_others;
				}
			}

			//L1[pxy] = tspr;
			L1_flags[pxy] = flag;
			tiles[pxy].SetL1(terrain->GetTileGlyph(tspr, flag));
			if (!tiles[pxy].L1)
				tiles[pxy].SetL1(terrain->GetSprite("START"));

			// tile definitive
			modz[pxy] = 1;



			// --- fix neighbors


			uint32_t ref_flags = flag;

			// for all 8 neighbors check:
			for (int nid = 0; nid < 8; nid++)
			{
				// neighbor tile agnle (45, 135, 225, 315, 0, 90, 180, 270)
				int n_angle = (nid & 3) * 2 + !(nid >> 2);
				MapXY n_pos = GetNeighborTile8D(task.pos, n_angle);
				if (!n_pos.IsSelected())
					continue;
				int nxy = ConvXY(n_pos);

				// skip if already assigned
				if (modz[nxy])
					continue;

				uint32_t n_flags = L1_flags[ConvXY(n_pos)];
				uint32_t new_flags = n_flags;

				if (!(ref_flags & Sprite::IS_GRASS))
				{
					// ref tile is single class: need to make transition to neighbors

					if ((ref_flags & terr_base) != (n_flags & terr_base))
					{
						new_flags = ref_flags & terr_base;
						Task task = { n_pos, new_flags };
						task_list.push_back(task);
					}
				}
				else if ((n_flags & terr_base) != (ref_flags & terr_base) && !(n_flags & Sprite::IS_GRASS))
				{
					// neighbor is single class, but different than desired: base

					new_flags = Sprite::IS_GRASS;

					Task task = { n_pos, new_flags };
					task_list.push_back(task);
				}

			}

		}

	}


	// expand modified area by 1 (possibly not enough for many terrains?)
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			for (int nid = 0; nid < 8; nid++)
			{
				MapXY n_pos = GetNeighborTile8D(x, y, nid);
				int nxy = ConvXY(n_pos);

				if (!n_pos.IsSelected())
					continue;

				if (modz[ConvXY(x, y)] != 1)
					continue;

				if (modz[nxy] != 0)
					continue;

				modz[nxy] = 2;
			}
		}
	}

	// try retexture
	ReTexture(modz, status_cb);

	delete[] modz;

	return(0);
}

