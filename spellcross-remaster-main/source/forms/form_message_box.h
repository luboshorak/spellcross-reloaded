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
#include <string>

class FormMsgBox
{
public:

    enum class SpellMsgOptions { NONE,YESNO };
    enum class SpellMsgResult { CLOSE,NO,YES };

    FormMsgBox(wxPanel* parent,wxWindowID win_id,SpellData* spell_data,SpellMap* spell_map,SpellTextRec* text,SpellMsgOptions options=SpellMsgOptions::NONE,std::function<void(bool)> selection_cb=NULL);
    ~FormMsgBox();
    void ResultCallback();

private:
    SpellData* m_spelldata;    
    SpellMap* m_spell_map;
    std::function<void(bool)> m_sel_cb;
    SpellMsgOptions m_options;

    SpellTextChunks m_chunks;
    
    SpellSound* m_sound;

    wxWindow* form;
    wxPanel *m_buttons[2];
    vector<string> m_labels;
    vector<int> m_hovers;
    vector<SpellMsgResult> m_results;
    SpellMsgResult m_result;

    wxPoint m_click_pos;
    int m_in_move;

    void OnClose(wxCloseEvent& ev);
    void OnPaintTab(wxPaintEvent& event);
    void OnKeyPress(wxKeyEvent& event);
    void OnLeaveWin(wxMouseEvent& event);
    void OnWinClick(wxMouseEvent& event);
    
    void OnPaintButton(wxPaintEvent& event);
    void OnButtonMouseHover(wxMouseEvent& event);
    void OnButtonClick(wxMouseEvent& event);
    void OnWinMouseMove(wxMouseEvent& event);
    

    static constexpr int ID_BTN = 1000;

    static constexpr int BTN_X_GAP = 30;
    static constexpr int BTN_Y_GAP = 10;
    static constexpr int BTN_Y = 30;
    static constexpr int BTN_X = 60;


};

