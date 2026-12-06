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
// Copyright (c) 2021-2025 Stanislav Maslan (MIT).
// https://github.com/smaslan/spellcross-map-edit
// See docs/legal/LICENSES/MIT-Maslan.txt for the original MIT notice.
// -----------------------------------------------------------------------------

#pragma once

#include "spellcross.h"
#include "map.h"
#include <wx/frame.h>
#include <wx/window.h>
#include <wx/panel.h>
#include <wx/bitmap.h>
#include <string>

class TMiniMap {
public:
    wxBitmap* bmp;
    TScroll *scroll;
    SpellMap *map;
    int source_x_ofs;
    int source_y_ofs;
    int source_x;
    int source_y;
};

class FormMiniMap
{
public:

    FormMiniMap(wxPanel* parent,wxWindowID win_id,SpellData* spell_data,TMiniMap &minimap);
    ~FormMiniMap();
    wxWindow* form;

private:
    SpellData* m_spelldata;
    wxBitmap* m_frame;
    TMiniMap m_minimap;

        
    
    wxPoint m_click_pos;
    int m_in_move;

    void OnClose(wxCloseEvent& ev);
    void OnPaintTab(wxPaintEvent& event);    
    void OnKeyPress(wxKeyEvent& event);
    void OnLeaveWin(wxMouseEvent& event);
    void OnWinClick(wxMouseEvent& event);    
    void OnWinMouseMove(wxMouseEvent& event);    

    // maximum size of minimap panel
    static constexpr int MAX_MINIMAP_X = 1000;
    static constexpr int MAX_MINIMAP_Y = 400;
};

