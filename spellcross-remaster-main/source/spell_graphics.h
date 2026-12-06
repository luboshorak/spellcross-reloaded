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

// -----------------------------------------------------------------------------
// Original code from the Spellcross Map Editor project:
// (c) 2022 - 2026, Stanislav Maslan, s.maslan@seznam.cz
// https://github.com/smaslan/spellcross-map-edit
// See docs/legal/LICENSES/MIT-Maslan.txt for the original MIT notice.
// -----------------------------------------------------------------------------

#pragma once

//#include "sprites.h"
#include <vector>
#include "cstdint"

#include <wx/rawbmp.h>

using namespace std;

// forward refs
class AnimPNM;


class SpellGraphicItem
{
public:
	int x_size = 0;
	int y_size = 0;
	int x_ofs = 0;
	int y_ofs = 0;
	char name[13]{};
	vector<uint8_t> pixels;
	uint8_t (*pal)[3] = nullptr;

	uint8_t *GetPixels(int y = 0, int x = 0);
	int Render(uint8_t *buf,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,int in_black=false,int* y_buffer=NULL);
	wxBitmap* Render(int x_size=-1,int y_size=-1,bool transparent=false,bool invert=false);
	wxBitmap* Render(bool transparent,bool invert=false);
	wxCursor* RenderCUR(bool is_grayscale=true);
	int RenderMask(uint8_t* buf,uint8_t* buf_end);
};

class SpellProjectile
{
public:
	char name[13];
	SpellGraphicItem* glyphs[16];
	SpellProjectile(SpellGraphicItem &glyph);
	int Insert(SpellGraphicItem &glyph);
	int Check();
	SpellGraphicItem* GetGlyph(double angle);
};

// generic graphic resource
class SpellGraphics
{
private:
	vector<SpellGraphicItem> items;
	vector<AnimPNM*> pnms;
	vector<SpellProjectile> projectiles;
public:
	SpellGraphics();
	~SpellGraphics();
	int AddRaw(uint8_t *data, int dlen, int x_size, int y_size, const char *name,uint8_t pal[][3],int with_ext=0,int fix_black=false);
	int AddICO(uint8_t* data,int dlen,const char* name,uint8_t pal[][3]);
	int AddCUR(uint8_t* data,int dlen,const char* name,uint8_t pal[][3]);
	int AddLED(int color,const char* name,uint8_t pal[][3]);
	int Count();
	SpellGraphicItem *GetResource(int index);
	SpellGraphicItem *GetResource(const char *name);
	wxCursor* RenderCUR(const char* name);

	// PNM animations	
	int AddPNM(uint8_t* data,int dlen,const char* name);
	AnimPNM *GetPNM(const char *name);

	// direct links to common items
	SpellGraphicItem *wm_hud = nullptr;
	SpellGraphicItem *wm_hud_enemy = nullptr;
	SpellGraphicItem *wm_hud_sides = nullptr;
	SpellGraphicItem* wm_hud_overlay = nullptr;
	SpellGraphicItem* wm_form[3]{};
	SpellGraphicItem* red_led_off = nullptr;
	SpellGraphicItem* red_led_on = nullptr;
	SpellGraphicItem* yellow_led_on = nullptr;
	SpellGraphicItem* wm_exp_mark = nullptr;
	SpellGraphicItem* wm_freeze = nullptr;
	SpellGraphicItem* wm_paralyze = nullptr;
	SpellGraphicItem* wm_btn_idle = nullptr;
	SpellGraphicItem* wm_btn_hover = nullptr;
	SpellGraphicItem* wm_btn_press = nullptr;
	SpellGraphicItem* wm_glyph_air = nullptr;
	SpellGraphicItem* wm_glyph_center_unit = nullptr;
	SpellGraphicItem* wm_glyph_down = nullptr;
	SpellGraphicItem* wm_glyph_up = nullptr;
	SpellGraphicItem* wm_glyph_radar_down = nullptr;
	SpellGraphicItem* wm_glyph_radar_up = nullptr;
	SpellGraphicItem* wm_glyph_end_turn = nullptr;
	SpellGraphicItem* wm_glyph_goto_unit = nullptr;
	SpellGraphicItem* wm_glyph_ground = nullptr;
	SpellGraphicItem* wm_glyph_map = nullptr;
	SpellGraphicItem* wm_glyph_heal = nullptr;
	SpellGraphicItem* wm_glyph_unit_info = nullptr;
	SpellGraphicItem* wm_glyph_next = nullptr;
	SpellGraphicItem* wm_glyph_options = nullptr;
	SpellGraphicItem* wm_glyph_next_unused = nullptr;
	SpellGraphicItem* wm_glyph_retreat = nullptr;
	SpellGraphicItem* wm_glyph_end_placement = nullptr;
	SpellGraphicItem* wm_glyph_info = nullptr;
	SpellGraphicItem* wm_glyph_place_unit = nullptr;

	SpellGraphicItem* wm_sel_tab = nullptr;
	SpellGraphicItem* wm_sel_attack = nullptr;
	SpellGraphicItem* wm_sel_move = nullptr;
	SpellGraphicItem* wm_sel_upper = nullptr;
	SpellGraphicItem* wm_sel_lower = nullptr;
	SpellGraphicItem* wm_sel_select = nullptr;

	SpellGraphicItem* wm_frame_horz = nullptr;
	SpellGraphicItem* wm_frame_vert = nullptr;
	SpellGraphicItem* wm_frame_corner = nullptr;

	SpellGraphicItem* wm_map_opt_frame = nullptr;
	SpellGraphicItem* wm_map_opt_btn_disabled = nullptr;
	SpellGraphicItem* wm_map_opt_btn_idle = nullptr;
	SpellGraphicItem* wm_map_opt_btn_hover = nullptr;
	SpellGraphicItem* wm_map_opt_btn_down = nullptr;	

	SpellGraphicItem* wm_map_units_list = nullptr;

	wxCursor* cur_pointer = nullptr;
	wxCursor* cur_wait = nullptr;
	wxCursor* cur_move = nullptr;
	wxCursor* cur_select = nullptr;
	wxCursor* cur_question = nullptr;
	wxCursor* cur_info = nullptr;
	wxCursor* cur_attack = nullptr;
	wxCursor* cur_attack_down = nullptr;
	wxCursor* cur_attack_up = nullptr;
	wxCursor* cur_attack_up_down = nullptr;

	AnimPNM* pnm_sipka = nullptr;

	// projectile lists
	int SortProjectiles();
	SpellProjectile *GetProjectile(char *name);
};
