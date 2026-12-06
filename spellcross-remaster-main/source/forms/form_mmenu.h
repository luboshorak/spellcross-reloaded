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

#pragma once

#include <wx/panel.h>
#include <wx/bitmap.h>
#include <wx/event.h>
#include <wx/gdicmn.h>

#include <array>
#include <cstdint>

#include <functional>
#include <vector>

#include "spellcross.h"
#include "map.h"
#include "../extended_ui_background.h"

enum class FormMainMenuAction
{
    NewGame,
    Continue,
    LoadGame,
    Tutorial,
    TutorialBasic,
    TutorialFirstContact,
    TutorialMission1,
    TutorialMission2,
    Credits,
    Intro,
    Exit,
    OpenEditor
};

class FormMainMenu
{
public:
    FormMainMenu(wxPanel* parent,
        wxWindowID win_id,
        SpellMap* spell_map,
        SpellData* spell_data,
        std::function<void(FormMainMenuAction)> action_cb);
    ~FormMainMenu();
    wxFrame* GetWindow() const { return form; }

private:
    struct MenuItem
    {
        wxString label;
        FormMainMenuAction action;
        wxRect rect;
    };

    SpellMap* m_spell_map;
    SpellData* m_spelldata;
    wxFrame* form;
    wxWindow* m_event_parent = nullptr;
    wxRect m_draw_rect;
    wxBitmap m_background;
    spellcross_extended_ui::Renderer m_extended_background;
    wxSize m_bg_size;

    wxBitmap m_panel;
    wxPoint m_panel_pos;
    // Native MAINM_0.LZ..MAINM_6.LZ (255x62) from COMMON.FS.
    std::array<wxBitmap, 7> m_native_hover;
    std::array<wxBitmap, 7> m_scaled_hover;
    // Original T01..T04 hover sprites, 200x31 pixels each (COMMON.FS).
    std::array<wxBitmap, 4> m_native_tutorial_hover;
    std::array<wxBitmap, 4> m_scaled_tutorial_hover;
    // Full, already scaled background + panel. Rebuilt only on resize or tutorial toggle.
    wxBitmap m_menu_cache;
    wxBitmap m_display_menu_cache;
    std::uint64_t m_display_menu_cache_revision = 0;
    bool m_menu_cache_tutorial = false;
    bool m_menu_cache_smoothed = false;
    wxBitmap m_tutorial_panel;
    wxPoint m_tutorial_panel_pos;
    bool m_tutorial_visible = false;
    wxSize m_panel_size;
    std::array<unsigned char, 256 * 3> m_pal256;
    bool m_pal256_ok;
    std::vector<MenuItem> m_items;
    int m_hover_index;
    std::function<void(FormMainMenuAction)> m_action_cb;

    bool LoadBackground();
    bool LoadPanel();
    void LoadNativeHover();
    bool LoadTutorialPanel();
    void LoadTutorialHover();
    void PlayNativeMenuSound();
    void BuildMenuItems();
    void BuildTutorialItems();
    void LayoutMenuItems(const wxSize& clientSize);
    void TriggerAction(int index);

    void OnClose(wxCloseEvent& ev);
    void OnPaint(wxPaintEvent& event);
    void OnSize(wxSizeEvent& event);
    void OnMouseMove(wxMouseEvent& event);
    void OnMouseLeave(wxMouseEvent& event);
    void OnMouseClick(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnConsoleCommand();
    void OnOptionsAudio(wxCommandEvent& ev);
    void OnOptionsScreen(wxCommandEvent& ev);
    void OnOpenEditor(wxCommandEvent& ev);

    static constexpr int ID_MMENU_OPTIONS_AUDIO  = 9901;
    static constexpr int ID_MMENU_OPTIONS_SCREEN = 9902;
    static constexpr int ID_MMENU_OPEN_EDITOR = 9903;
    static constexpr int ID_MMENU_OPTIONS_AUTODEPLOY = 9904;
    static constexpr int ID_MMENU_OPTIONS_REACTION_ORIGINAL = 9905;
    static constexpr int ID_MMENU_OPTIONS_REACTION_ENHANCED = 9906;
};
