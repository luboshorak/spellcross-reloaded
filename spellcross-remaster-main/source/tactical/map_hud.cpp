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
#include "../other.h"
#include "../spellcross.h"
#include "../runtime_diagnostics.h"
#include "../night_palette.h"
#include "../unit_health_display.h"
#include "../destructible_health.h"
#include "../tactical_range_input.h"
#include "../tactical_navigation_rules.h"
#include "../tactical_reaction_fire_rules.h"
#include "../display_settings.h"
#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>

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


