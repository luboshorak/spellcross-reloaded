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

