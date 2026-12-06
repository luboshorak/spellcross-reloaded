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
#include "spell_video.h"
#include <wx/frame.h>
#include <wx/window.h>
#include <wx/panel.h>
#include <wx/bitmap.h>
#include <wx/timer.h>
#include <string>
#include <memory>


class FormVideoBox
{
public:

    FormVideoBox(wxPanel* parent,wxWindowID win_id,SpellData* spell_data,std::string name,int zoom=2);
    ~FormVideoBox();

private:
    SpellData* m_spelldata;
    SpellSound* m_sound;
    std::unique_ptr<SoundChannels::BackgroundMute> m_background_mute;
    std::unique_ptr<SpellMIDI::BackgroundMute> m_music_mute;
    // The legacy video image is advanced on the GUI thread; the audio thread
    // never captures FormVideoBox or dispatches wxWidgets events.
    wxTimer m_video_timer;
    wxBitmap* m_frame;
    SpellVideo *m_video;
    int m_frame_id;
    int m_zoom;
    
    wxWindow* form;
    
    wxPoint m_click_pos;
    int m_in_move;

    void StopPlayback();

    void OnClose(wxCloseEvent& ev);
    void OnPaintTab(wxPaintEvent& event);    
    void OnKeyPress(wxKeyEvent& event);
    void OnLeaveWin(wxMouseEvent& event);
    void OnWinClick(wxMouseEvent& event);    
    void OnWinMouseMove(wxMouseEvent& event);    

    void OnVideoTimer(wxTimerEvent& event);

    bool m_closing = false;       // aby se Close() nevolalo opakovan
    bool m_done_sent = false;     // aby se parentovi neposlal done event vckrt

};

