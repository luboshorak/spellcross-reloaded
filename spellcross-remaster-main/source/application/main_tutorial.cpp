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
#include "../application/main_mission_internal.h"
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

using spellcross_main_detail::FindSpellDataFile;

bool MainFrame::StartTutorialStage(int stage)
{
    if (!spell_data || stage < 1 || stage > 4)
        return false;
    const wxString mission = wxString::Format("TUT%02d.DEF", stage);
    const auto path = FindSpellDataFile(std::filesystem::path(spell_data->spell_data_root),
                                       mission.ToStdString());
    if (path.empty())
    {
        wxMessageBox("Original tutorial resources are missing: " + mission,
                     "Tutorial", wxOK | wxICON_WARNING, this);
        return false;
    }
    if (m_strategicLevel)
    {
        auto* previous = m_strategicLevel;
        m_strategicLevel = nullptr;
        previous->Hide();
        previous->Destroy();
    }
    m_mission_end_flow = false;
    m_mission_result_pending_show = false;
    m_mission_result_visible = false;
    m_mission_result_stage = MissionResultStage::None;
    m_mission_end_req = SpellMap::MissionEndRequest();
    m_mission_earned_units.clear();
    m_tutorial_command = (stage == 1 ? 1 : 0);
    m_tutorial_command_shown = 0;
    m_tutorial_pressed_m = false;
    m_tutorial_pressed_rmb = false;
    m_tutorial_clicked_square = false;

    if (!LoadMapFromDefPath(path.wstring(), {}))
        return false;
    m_tutorial_stage = stage;
    StartTacticalGame();
    ShowTacticalWindow();
    if (stage == 1)
        UpdateTutorialGuide();
    return true;
}

// Interpret the retail TUT01.TUT training progression. The original script
// specifies EventText, WaitForInput(M/RMB), CenterOnSquare, LClickOnSquare,
// UnitToSquare, WaitObjDest, SeeSquare and TutorialEnd. These source-derived
// gates are intentionally separate from ordinary campaign missions.
void MainFrame::UpdateTutorialGuide()
{
    if (m_tutorial_stage != 1 || !spell_map || !spell_map->IsLoaded() ||
        m_tutorial_command < 1 || m_tutorial_command > 15 ||
        m_mission_end_flow || m_deployment_active || CheckMessageState())
        return;

    const int step = m_tutorial_command;
    if (m_tutorial_command_shown != step)
    {
        m_tutorial_command_shown = step;
        if (step == 4)
        {
            m_tutorial_pressed_m = false;
            m_tutorial_pressed_rmb = false;
        }
        if (step == 7)
            m_tutorial_clicked_square = false;

        // Only some TutCommand blocks contain EventText. Use the genuine
        // original text records from TEXTS.FS instead of translated surrogates.
        const bool hasText = (step >= 1 && step <= 4) ||
            step == 6 || step == 7 || step == 8 || step == 9 ||
            step == 10 || step == 11 || step == 12 || step == 13 || step == 14;
        if (hasText && spell_data && spell_data->texts)
        {
            const std::string key = wxString::Format("TUT01_%02d", step).ToStdString();
            if (SpellTextRec* msg = spell_data->texts->GetText(key.c_str()))
            {
                ShowMessage(msg, false, nullptr);
                return;
            }
        }
    }

    // Original TUT01.TUT blocks 1-3/6/8/10/14 only display a message.
    switch (step)
    {
        case 1: case 2: case 3: case 6: case 8: case 10: case 14:
            ++m_tutorial_command;
            break;
        case 4: // WaitForInput(M), WaitForInput(RMB)
            if (m_tutorial_pressed_m && m_tutorial_pressed_rmb)
                ++m_tutorial_command;
            break;
        case 5: // CenterOnSquare(581)
        {
            if (spell_map->x_size > 0)
            {
                MapXY dest(581 % spell_map->x_size, 581 / spell_map->x_size);
                spell_map->ScrollToTile(dest);
            }
            ++m_tutorial_command;
            if (canvas) canvas->Refresh();
            break;
        }
        case 7: // LClickOnSquare(868)
            if (m_tutorial_clicked_square)
                ++m_tutorial_command;
            break;
        case 9: // UnitToSquare(48,1115)
        case 13: // UnitToSquare(49,1386)
        {
            const int id = step == 9 ? 48 : 49;
            const int target = step == 9 ? 1115 : 1386;
            MapUnit* unit = spell_map->GetUnit(id);
            if (unit && spell_map->ConvXY(unit->coor) == target)
                ++m_tutorial_command;
            break;
        }
        case 11: // WaitObjDest(1372)
        {
            const int index = 1372;
            if (spell_map->x_size > 0 && index < spell_map->x_size * spell_map->y_size)
            {
                MapXY square(index % spell_map->x_size, index / spell_map->x_size);
                const MapSprite* tile = spell_map->GetTile(&square);
                if (!tile || !tile->L2)
                    ++m_tutorial_command;
            }
            break;
        }
        case 12: // SeeSquare(518)
            if (spell_map->x_size > 0 &&
                spell_map->TileIsVisible(518 % spell_map->x_size,
                                         518 / spell_map->x_size))
                ++m_tutorial_command;
            break;
        case 15: // TutorialEnd() explicitly completes the training lesson.
            m_tutorial_command = 16;
            if (spell_map->events)
            {
                for (auto* objective : spell_map->events->GetEvents())
                    if (objective && objective->is_objective)
                        objective->is_done = true;
                spell_map->CheckAndTriggerMissionEnd();
            }
            break;
        default: break;
    }
}

