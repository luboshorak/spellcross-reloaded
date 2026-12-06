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

#include <wx/frame.h>
#include <wx/window.h>
#include <wx/panel.h>
#include <wx/scrolbar.h>
#include <wx/event.h>

#include "map.h"
#include "forms/form_midi.h"
#include <string>

class FormMapOptionsBtn
{
public:    
    wxPanel *panel;
    int action_id;
    int is_hover;
    int is_down;
    std::string text;

    FormMapOptionsBtn()
    {
        is_hover = false;
        is_down = false;
        text = "";
    }
};

class FormMapOptions
{
public:

    FormMapOptions(wxPanel* parent,wxWindowID win_id,SpellMap* spell_map);
    ~FormMapOptions();
    void ResultCallback();

private:
    SpellData* m_spelldata;    
    SpellMap* m_spell_map;

    vector<uint8_t> m_buffer;
    vector<uint8_t> m_mask;

    wxPanel* form;
    vector<FormMapOptionsBtn> m_buttons;
    vector<string> m_labels;

    wxPoint m_click_pos;
    int m_in_move = false;
    int m_was_moved = false;
    bool m_movement_pressed = false;
    bool m_movement_enemy = false;
    int m_movement_mode = 2;

    FormMIDI *form_midi;

    wxScrollBar* scroll_gamma;
    wxScrollBar* scroll_music;
    wxScrollBar* scroll_sound;

    void OnClose(wxCloseEvent& ev);
    void OnPaintTab(wxPaintEvent& event);
    void OnKeyPress(wxKeyEvent& event);
    void OnLeaveWin(wxMouseEvent& event);
    void OnWinClick(wxMouseEvent& event);
    
    void OnPaintButton(wxPaintEvent& event);
    void OnButtonMouseHover(wxMouseEvent& event);
    void OnButtonClick(wxMouseEvent& event);
    void OnWinMouseMove(wxMouseEvent& event);  

    void OnScroll(wxScrollEvent& event);

    enum
    {
        wxID_SCROLL_GAMMA = 1000,
        wxID_SCROLL_MUSIC,
        wxID_SCROLL_SOUND,
        wxID_BTN_SAVE,
        wxID_BTN_LOAD,
        wxID_BTN_MIDI,
        wxID_WINDOW_MIDI
    };

};

