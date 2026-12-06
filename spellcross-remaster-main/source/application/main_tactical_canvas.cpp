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
// Top level functions, wxWidgets GUI.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

// 
// For compilers that support precompilation, includes "wx/wx.h".
//#define wxMSVC_VERSION_ABI_COMPAT
#include <wx/wxprec.h>
//#include <wx/msw/wx.rc>
#ifndef WX_PRECOMP
#include <wx/wx.h>
#endif

#include <wx/dcgraph.h>
#include <wx/dcbuffer.h>
#include <wx/rawbmp.h>
#include <wx/timer.h>
#include <wx/filedlg.h>
#include <wx/dirdlg.h>
#include <wx/choicdlg.h>
#include <wx/progdlg.h>
#include <wx/richmsgdlg.h>
#ifdef _WIN32
#include <windows.h>
#include <wininet.h>
#pragma comment(lib, "wininet.lib")
#endif
#include "../iso9660_import.h"
#include "../game_menu_bar.h"
#include "../menu_video_names.h"
#include "../game_controls.h"
#include "../game_autodeploy.h"
#include "../game_audio_settings.h"
#include "../tactical_movement_presentation.h"
#include "../game_dialogs.h"
#include "../mission_debrief_layout.h"
#include <wx/slider.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>
#include <wx/event.h>

#include <filesystem>
#include <algorithm>
#include <codecvt>
#include <tuple>
#include <string>
#include <chrono>
#include <cmath>
#include <cctype>
#include <future>
#include <thread>
#include <memory>
#include <map>

#include "../resource.h"
#include "../app_identity.h"
#include "../release_update.h"
#include "../main.h"
#include "../application/main_startup_internal.h"
#include "../tactical_replay.h"
#include "../tactical_range_input.h"
#include "../tactical_cursor_rules.h"
#include "../tactical_quick_unit_category.h"
#include "../campaign_company_identity.h"
#include "../unit_health_display.h"
#include "../other.h"
#include "../simpleini.h"
#include "../spellcross.h"
#include "../spell_ui_locale.h"
#include "../display_settings.h"
#include "../render_perf.h"
#include "../map.h"
#include "../runtime_diagnostics.h"
#include "../strategic_generated_spawn_rules.h"
#include "../strategic_battle_recovery_rules.h"
#include "../portable_level_def_path.h"

#include "../level.h"
#include <wx/filedlg.h>
#include <wx/msgdlg.h>
#include <wx/busyinfo.h>
#include "../forms/form_level.h"
#include "../forms/tactical_unit_info.h"

#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>
#include <fstream>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <initializer_list>
#include <limits>

// on main panel resizing
void MainFrame::OnResize(wxSizeEvent& event)
{
    if (spell_map && canvas)
    {
        const auto size = TacticalMapSize(canvas->GetClientSize());
        spell_map->scroller.SetSurface(size.x, size.y);
    }
    Refresh();
}

// render canvas repaint event
void MainFrame::OnThreadCanvas(wxThreadEvent& event)
{
    canvas->Refresh();
}
int MainFrame::TacticalZoomPercent() const
{
    return spell_map && spell_map->isGameMode() ? m_tacticalZoom.Percent() : 100;
}

wxPoint MainFrame::TacticalMousePoint(const wxPoint& point) const
{
    const int percent = TacticalZoomPercent();
    return wxPoint(spellcross_tactical::MapPixel(spellcross_display::ToLogical(point.x), percent),
        spellcross_tactical::MapPixel(spellcross_display::ToLogical(point.y), percent));
}

wxSize MainFrame::TacticalMapSize(const wxSize& size) const
{
    const int percent = TacticalZoomPercent();
    return wxSize(spellcross_tactical::MapExtent(spellcross_display::LogicalExtent(size.x), percent),
        spellcross_tactical::MapExtent(spellcross_display::LogicalExtent(size.y), percent));
}

void MainFrame::OnPaintCanvas(wxPaintEvent& event)
{
    m_tacticalInfoHealRect = wxRect();
    m_tacticalInfoHealUnitId = -1;
    m_tacticalInfoScrollRect = wxRect();
    m_tacticalInfoScrollMax = 0;
    wxPaintDC pdc(canvas);
    const wxSize size = canvas->GetClientSize();
    // Native fullscreen restoration can briefly leave a zero-sized canvas.
    // Validate the paint event without allocating or rendering that surface.
    if (size.x <= 0 || size.y <= 0 || !spell_map)
        return;
    if (!m_buffer.IsOk() || m_buffer.GetSize() != size)
        m_buffer = wxBitmap(size, 24);
    if (!m_buffer.IsOk())
        return;
    
    // If wxWidgets had not assigned the canvas size during Show(), perform
    // the one-time deployment camera placement on its first actual paint.
    if ((m_deployment_camera_pending || m_autoDeploymentCameraPending) &&
        spell_map && spell_map->IsLoaded())
        CenterDeploymentOnStartSquares();

    // render map    
    if(!spell_map->IsLoaded())
        canvas->ClearBackground();
    else
    {
        auto& perf=spellcross_perf::Current();
        const bool profiling=perf.enabled && spell_map->isGameMode();
        const auto start=profiling?spellcross_perf::Clock::now():spellcross_perf::Stamp{};
        if(profiling) perf.pendingMap=perf.pendingRGB=0;
        const int renderResult=spell_map->Render(m_buffer, nullptr, nullptr,
            bind(&MainFrame::CreateHUDbuttons, this), TacticalZoomPercent(),
            spellcross_display::Current().scale_percent);
        if(profiling && renderResult==0) perf.Record(start,spellcross_perf::Clock::now());
        if (renderResult == 0)
            pdc.DrawBitmap(m_buffer,wxPoint(0,0));
        else
        {
            // A resized, newly allocated bitmap has no valid frame yet.
            pdc.SetBackground(*wxBLACK_BRUSH);
            pdc.Clear();
        }
		if (m_boxSelecting)
		{
			const wxRect rect = CurrentBoxSelectionRect();
			pdc.SetPen(wxPen(wxColour(227, 233, 24), FromDIP(1), wxPENSTYLE_SHORT_DASH));
			pdc.SetBrush(*wxTRANSPARENT_BRUSH);
			pdc.DrawRectangle(rect);
		}
        if (m_tacticalInfoVisible && !m_mission_result_visible &&
            !m_mission_end_flow && !inSubForm() && spell_map->isGameMode())
            DrawTacticalInfoPanel(pdc);
        if (renderResult == 0 && m_quickUnitPanelVisible)
        {
#if wxUSE_GRAPHICS_CONTEXT
            // The graphics DC blends alpha against the already-painted map.
            // Keep its lifetime local so the following native overlays are
            // rendered on the normal paint DC after graphics are flushed.
            wxGCDC overlay(pdc);
            if (overlay.IsOk())
                DrawQuickUnitPanel(overlay);
            else
                DrawQuickUnitPanel(pdc);
#else
            DrawQuickUnitPanel(pdc);
#endif
        }
        if (m_mission_result_visible)
            DrawMissionResultOverlay(pdc);
        else if(profiling && !inSubForm())
            spellcross_perf::Draw(pdc,canvas);
    }
       

    event.Skip();
}


void MainFrame::CreateHUDbuttons()
{
    // mark all buttons as unused
    for(auto & pan : hud_buttons)
    {
        pan->SetClientData(0);
    }

    // create new ones
    int button_id = ID_HUD_BASE;
    for(auto & btn : *spell_map->GetHUDbuttons())
    {        
        if(!btn->IsValid())
            continue;

        // Match the nearest-neighbour framebuffer transform exactly.
        const wxPoint screenPos(spellcross_display::ToDevice(btn->x_pos),
                                spellcross_display::ToDevice(btn->y_pos));
        const wxSize screenSize(
            spellcross_display::ToDevice(btn->x_pos + btn->x_size) - screenPos.x,
            spellcross_display::ToDevice(btn->y_pos + btn->y_size) - screenPos.y);

        // try to find existing button
        int skip = false;
        for(auto& pan : hud_buttons)
        {
            if(pan->GetPosition() == screenPos)
            {
                btn->wx_id = button_id++;
                pan->SetId(btn->wx_id);
                pan->SetClientData((void*)1);
                if (pan->GetSize() != screenSize)
                    pan->SetSize(screenSize);
                pan->Refresh();
                skip = true;
                break;
            }
        }
        if(skip)
            continue;
        
        btn->wx_id = button_id++;
        wxPanel *wx_btn = new wxPanel(canvas, btn->wx_id, screenPos, screenSize);
        wx_btn->SetClientData((void*)1);
        wx_btn->SetWindowStyle(wxTRANSPARENT_WINDOW);       
        wx_btn->SetBackgroundStyle(wxBG_STYLE_PAINT);
        wx_btn->SetDoubleBuffered(true);        
        wx_btn->Bind(wxEVT_PAINT,&MainFrame::OnPaintHUDbutton,this);
        wx_btn->Bind(wxEVT_LEAVE_WINDOW,&MainFrame::OnHUDbuttonsLeave,this);
        wx_btn->Bind(wxEVT_ENTER_WINDOW,&MainFrame::OnHUDbuttonsMouseEnter,this);
        wx_btn->Bind(wxEVT_LEFT_DOWN,&MainFrame::OnHUDbuttonsClick,this);
        wx_btn->Bind(wxEVT_LEFT_UP,&MainFrame::OnHUDbuttonsClick,this);
        hud_buttons.push_back(wx_btn);
    }

    // loose old unused buttons   
    for(int pid = hud_buttons.size()-1; pid >= 0; pid--)
    {
        if(!hud_buttons[pid]->GetClientData())
        {
            hud_buttons[pid]->Destroy();
            hud_buttons.erase(hud_buttons.begin() + pid);
        }
    }
}
void MainFrame::OnPaintHUDbutton(wxPaintEvent& event)
{
    wxPanel* pan = static_cast<wxPanel*>(event.GetEventObject());
    auto* btn = spell_map ? spell_map->GetHUDbutton(pan->GetId()) : nullptr;
    if (btn)
    {
        wxPaintDC dc(pan);
        const wxBitmap* source = btn->bmp_idle;
        if (btn->is_press && !btn->is_disabled)
            source = btn->bmp_press;
        else if (btn->is_hover && !btn->is_disabled)
            source = btn->bmp_hover;
        if (source && source->IsOk())
        {
            wxBitmap image = *source;
            if (image.GetSize() != pan->GetClientSize())
                image = wxBitmap(image.ConvertToImage().Scale(
                    pan->GetClientSize().x, pan->GetClientSize().y,
                    spellcross_display::ResizeQuality()));
            dc.DrawBitmap(spellcross_display::AdjustBitmap(image), 0, 0, false);
        }
    }
    event.Skip();
}
void MainFrame::OnHUDbuttonsMouseEnter(wxMouseEvent& event)
{
    wxPanel* pan = (wxPanel*)event.GetEventObject();
    auto* btn = spell_map->GetHUDbutton(pan->GetId());
    if(btn)
    {
        btn->is_hover = true;
        pan->Refresh();
        // click event callback?
        if(btn->is_hover && btn->cb_hover)
            btn->cb_hover();
        if(!btn->is_disabled)
        {
            // play hover sound when optional SAMPLES.FS is available
            if (spell_data && spell_data->sounds && spell_data->sounds->aux_samples.btn_hover)
            {
                auto *hover_sound = new SpellSound(*spell_data->sounds->aux_samples.btn_hover);
                hover_sound->Play(true);
            }

            /*std::thread snd(&SpellSound::PlayAsync,hover_sound);
            snd.detach();*/

            //std::async(std::launch::async,&SpellSound::PlayAsync,hover_sound);
            
            /*chrono::steady_clock::time_point ref_time = std::chrono::high_resolution_clock::now();            
            hover_sound->Play(true);
            auto now_time = std::chrono::high_resolution_clock::now();
            auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now_time - ref_time).count();
            StatusStringCallback(string_format("%d",duration));*/
            
        }
    }

    // Keep WAIT visible even when the pointer stays on End Turn.
    if (canvas && spell_map && spell_map->IsLoaded())
        UpdateTacticalMapCursor(canvas->ScreenToClient(wxGetMousePosition()), wxGetKeyState(WXK_SHIFT));
}
void MainFrame::OnHUDbuttonsLeave(wxMouseEvent& event)
{
    wxPanel* pan = (wxPanel*)event.GetEventObject();
    auto* btn = spell_map->GetHUDbutton(pan->GetId());
    if(btn)
    {
        btn->is_hover = false;
        pan->Refresh();
    }
}
void MainFrame::OnHUDbuttonsClick(wxMouseEvent& event)
{
    // Only the two unit-cycle glyphs and the original flashing UKONCEN
    // button work before battle. Never let regular HUD actions spend AP,
    // execute special actions or end the player's turn during deployment.
    if (m_deployment_active)
    {
        if (event.GetEventType() != wxEVT_LEFT_UP || !spell_map)
            return;
        auto* panel = static_cast<wxPanel*>(event.GetEventObject());
        auto* action = spell_map->GetHUDbutton(panel->GetId());
        if (!action || action->is_disabled)
            return;
        if (action->action_id == SpellMap::HUD_ACTION_DEPLOY_FINISH)
        {
            FinishDeployment();
        }
        else if (action->action_id == SpellMap::HUD_ACTION_DEPLOY_NEXT_UNIT)
        {
            // Cycle the original strategic roster, including units that have
            // not yet been placed onto the battlefield.
            if (!m_deployment_units.empty())
                SelectDeploymentUnit((static_cast<size_t>(m_deployment_selection) + 1)
                                     % m_deployment_units.size());
        }
        return;
    }
    wxPanel* pan = (wxPanel*)event.GetEventObject();
    auto* btn = spell_map->GetHUDbutton(pan->GetId());
    if(btn && !btn->is_disabled)
    {
        btn->is_press = (event.GetEventType() == wxEVT_LEFT_DOWN);        
        pan->Refresh();
        // play click sound        
        if(!btn->is_press && !btn->is_disabled)
        {
            if (spell_data && spell_data->sounds && spell_data->sounds->aux_samples.btn_end_turn)
            {
                auto* click_sound = new SpellSound(*spell_data->sounds->aux_samples.btn_end_turn);
                click_sound->Play(true);
            }
        }
        // click event callback?
        if(!btn->is_press && btn->cb_press)
        {
            btn->cb_press();
            if (m_tacticalInfoVisible && canvas) canvas->Refresh(false);
        }
        if(btn->is_press)
            return;
        if (btn->action_id == SpellMap::HUD_ACTION_INFO && spell_map->isGameMode())
        {
            m_inspectUnit = !m_inspectUnit;
            wxCursor* cursor = m_inspectUnit ? spell_data->gres.cur_info : spell_data->gres.cur_pointer;
            SetCursor(cursor && cursor->IsOk() ? *cursor : *wxSTANDARD_CURSOR);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_MINIMAP)
        {
            // show minimap
            wxCommandEvent cmd(wxEVT_MENU);
            OnViewMiniMap(cmd);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_UNITS && !form_units_list)
        {
            // show units list            
            form_units_list = new FormMapUnits(canvas,ID_MAP_UNITS_WIN, spell_data, spell_map);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_MAP_OPTIONS && !form_map_options)
        {
            // show map options
            form_map_options = new FormMapOptions(canvas,ID_MAP_OPT_WIN,spell_map);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_RETREAT)
        {
            OnTacticalRetreat();
        }
    }
}

