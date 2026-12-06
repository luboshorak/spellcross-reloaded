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

#include "wx/dcbuffer.h"

class SpellBtnHUD
{
public:
	wxBitmap* bmp_idle;
	wxBitmap* bmp_press;
	wxBitmap* bmp_hover;
	int x_pos;
	int y_pos;
	int x_size;
	int y_size;
	int wx_id;	
	int is_hover;
	int is_press;
	int is_disabled;
	int action_id;
	std::function<void(void)> cb_press;
	std::function<void(void)> cb_hover;

	~SpellBtnHUD();
	SpellBtnHUD(int x_pos, int y_pos, int x_size, int y_size, 
		const uint8_t *pal, uint8_t *pic_idle,uint8_t* pic_hover,uint8_t *pic_press,
		int action_id=0, std::function<void(void)> cb_press=NULL,std::function<void(void)> cb_hover=NULL);
	int Make(int x_pos,int y_pos,int x_size,int y_size,
		const uint8_t* pal,uint8_t* pic_idle,uint8_t* pic_hover,uint8_t* pic_press,
		int action_id=0,std::function<void(void)> cb_press=NULL,std::function<void(void)> cb_hover=NULL);
	int PositionMatch(int x_pos,int y_pos,int x_size,int y_size);
	void Invalidate();
	int IsValid();
};
