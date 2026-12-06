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

void MainFrame::UpdateTacticalEdgePan(std::chrono::steady_clock::time_point now)
{
    double seconds = 0.0;
    if (m_lastEdgePanTick != std::chrono::steady_clock::time_point{})
        seconds = std::chrono::duration<double>(now - m_lastEdgePanTick).count();
    m_lastEdgePanTick = now;

    // All camera controls share the same modal/focus restrictions. Do not pan
    // underneath menus, dialogs, inspection, results or another application.
    if (!canvas || !spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode() ||
        !IsShownOnScreen() || !IsActive() || IsIconized() || m_nativeMenuOpen ||
        inSubForm() || m_mission_end_flow || m_mission_result_visible ||
        m_boxSelectPending || (m_rightPressActive && !m_rightRangeActive) ||
        m_inspectUnit)
    {
        m_edgePan.Reset();
        return;
    }

    // Prefer keyboard panning whenever an arrow is held; never mix the
    // keyboard vector with an edge hot zone under the stationary mouse.
    // wxGetKeyState is not tied to which child window currently has focus.
    const bool left = wxGetKeyState(WXK_LEFT);
    const bool right = wxGetKeyState(WXK_RIGHT);
    const bool up = wxGetKeyState(WXK_UP);
    const bool down = wxGetKeyState(WXK_DOWN);
    const bool keyboardActive = left || right || up || down;
    spellcross_tactical::EdgePanDirection direction{};

    if (keyboardActive)
        direction = spellcross_tactical::KeyboardPanDirection(left, right, up, down);
    else
    {
        if (QuickUnitOverlayContains(canvas->ScreenToClient(wxGetMousePosition())))
        {
            m_edgePan.Reset();
            return;
        }
        const wxMouseState buttons = wxGetMouseState();
        if (buttons.LeftIsDown() || (buttons.RightIsDown() && !m_rightRangeActive))
        {
            m_edgePan.Reset();
            return;
        }
        // Both cursor and frame geometry must use native screen pixels on
        // Windows. Keep the existing edge-pan hot zones/menu/HUD behaviour.
        int mouseX = 0, mouseY = 0, frameLeft = 0, frameTop = 0;
        int frameWidth = 0, frameHeight = 0;
#ifdef _WIN32
        POINT mouse{};
        RECT frame{};
        if (!::GetCursorPos(&mouse) ||
            !::GetWindowRect(static_cast<HWND>(GetHandle()), &frame))
        {
            m_edgePan.Reset();
            return;
        }
        mouseX = mouse.x;
        mouseY = mouse.y;
        frameLeft = frame.left;
        frameTop = frame.top;
        frameWidth = frame.right - frame.left;
        frameHeight = frame.bottom - frame.top;
#else
        const wxPoint mouse = wxGetMousePosition();
        const wxRect frame = GetScreenRect();
        mouseX = mouse.x;
        mouseY = mouse.y;
        frameLeft = frame.GetLeft();
        frameTop = frame.GetTop();
        frameWidth = frame.GetWidth();
        frameHeight = frame.GetHeight();
#endif
        if (frameWidth <= 0 || frameHeight <= 0)
        {
            m_edgePan.Reset();
            return;
        }
        direction = spellcross_tactical::EdgePanAtScreen(
            mouseX, mouseY, frameLeft, frameTop, frameWidth,
            frameHeight, FromDIP(40));
    }

    const int displayScale = spellcross_display::Current().scale_percent;
    // Preserve perceived speed at every zoom/DPI, for mouse and keyboard.
    const double mapPixelsPerScreenPixel = 10000.0 /
        (static_cast<double>(displayScale) * TacticalZoomPercent());
    const auto [stepX, stepY] = m_edgePan.Advance(
        direction, seconds, mapPixelsPerScreenPixel);
    if (stepX == 0 && stepY == 0)
        return;

    const auto before = spell_map->scroller.GetScroll();
    spell_map->scroller.PanBy(stepX, stepY);
    const auto [mapWidth, mapHeight] = spell_map->GetMapSurfaceSize();
    const auto [viewWidth, viewHeight] = spell_map->scroller.GetSurface();
    spell_map->scroller.CheckScroll(0, 0,
        (std::max)(0, mapWidth - viewWidth),
        (std::max)(0, mapHeight - viewHeight));
    if (spell_map->scroller.GetScroll() != before)
        canvas->Refresh(false);
}

void MainFrame::ReleaseTacticalCursorClip()
{
#ifdef _WIN32
    if (!m_tacticalCursorClipped)
        return;
    if (m_savedCursorClipValid)
    {
        const RECT previous = {
            m_savedCursorClip.GetLeft(), m_savedCursorClip.GetTop(),
            m_savedCursorClip.GetRight() + 1, m_savedCursorClip.GetBottom() + 1 };
        ::ClipCursor(&previous);
    }
    else
        ::ClipCursor(nullptr);
    m_tacticalCursorClipped = false;
    m_savedCursorClipValid = false;
    m_currentCursorClip = wxRect();
#endif
}

void MainFrame::UpdateTacticalCursorClip()
{
#ifdef _WIN32
    const bool active = m_confineTacticalCursor && !m_applicationExitInProgress &&
        canvas && canvas->IsShownOnScreen() && IsShownOnScreen() && IsActive() &&
        !IsIconized() && !m_nativeMenuOpen && spell_map && spell_map->IsLoaded() &&
        spell_map->isGameMode() && !m_mission_end_flow && !m_mission_result_visible &&
        !inSubForm();
    if (!active)
    {
        ReleaseTacticalCursorClip();
        return;
    }

    // Native Win32 screen coordinates, so multi-monitor DPI conversion does
    // not interfere with ClipCursor. Include the title/menu area; a canvas-
    // only clip would make the restored top menu impossible to reach.
    RECT windowRect{};
    if (!::GetWindowRect(static_cast<HWND>(GetHandle()), &windowRect) ||
        windowRect.right <= windowRect.left || windowRect.bottom <= windowRect.top)
    {
        ReleaseTacticalCursorClip();
        return;
    }
    const wxRect targetClip(windowRect.left, windowRect.top,
        windowRect.right - windowRect.left,
        windowRect.bottom - windowRect.top);
    // ClipCursor is system-wide and may synthesize cursor events. Do not
    // reapply an identical rectangle on every 10 ms gameplay tick.
    if (m_tacticalCursorClipped && targetClip == m_currentCursorClip)
        return;
    if (!m_tacticalCursorClipped)
    {
        RECT previous{};
        m_savedCursorClipValid = ::GetClipCursor(&previous) != 0;
        if (m_savedCursorClipValid)
            m_savedCursorClip = wxRect(previous.left, previous.top,
                previous.right - previous.left, previous.bottom - previous.top);
    }
    if (::ClipCursor(&windowRect))
    {
        m_tacticalCursorClipped = true;
        m_currentCursorClip = targetClip;
    }
#endif
}

// map animation periodic refresh tick
void MainFrame::ResetTransientTacticalPointerState(const char* reason)
{
    const bool box = m_boxSelectPending;
    const bool right = m_rightPressActive;
    if (!box && !right)
        return;
    const bool capture = canvas && canvas->HasCapture();
    spellcross_diag::Log(spellcross_diag::Level::Warning, "INPUT",
        "Recovered stale pointer state reason=%s box_pending=%d right_pressed=%d"
        " right_dragged=%d captured=%d fullscreen=%d",
        reason ? reason : "unknown", static_cast<int>(box), static_cast<int>(right),
        static_cast<int>(m_rightDragged), static_cast<int>(capture),
        static_cast<int>(IsFullScreen()));

    // Clear state before ReleaseMouse: native callbacks may re-enter.
    m_boxSelectPending = false;
    m_boxSelecting = false;
    m_rightPressActive = false;
    m_rightRangeActive = false;
    m_rightDragged = false;
    m_orphanedPointerTicks = 0;
    if (right)
        SyncTemporaryRangeViewMode();
    if (box && capture)
        canvas->ReleaseMouse();
    if (spell_map && spell_map->IsLoaded())
        spell_map->scroller.Idle();
    if (canvas)
        canvas->Refresh();
}

void MainFrame::ResetTemporaryRangeKeys()
{
    if (!m_rangeMoveKeyDown && !m_rangeAttackKeyDown) return;
    m_rangeMoveKeyDown = false;
    m_rangeAttackKeyDown = false;
    SyncTemporaryRangeViewMode();
    if (canvas) canvas->Refresh(false);
}

void MainFrame::SyncTemporaryRangeViewMode()
{
    if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode())
        return;

    using spellcross_tactical::TemporaryRangeMode;
    const auto mode = spellcross_tactical::RequestedRangeMode(
        m_rightRangeActive, m_rangeMoveKeyDown, m_rangeAttackKeyDown,
        spell_map->IsGroupMode() || m_deployment_active ||
        m_mission_end_flow || m_mission_result_visible);
    switch (mode)
    {
        case TemporaryRangeMode::Move:
            spell_map->BeginTemporaryUnitRangeViewMode(SpellMap::UNIT_RANGE_MOVE);
            break;
        case TemporaryRangeMode::Attack:
            spell_map->BeginTemporaryUnitRangeViewMode(SpellMap::UNIT_RANGE_ATTACK);
            break;
        default:
            spell_map->EndTemporaryUnitRangeViewMode();
            break;
    }
}

void MainFrame::OnCanvasRMouse(wxMouseEvent& event)
{
    if (QuickUnitOverlayContains(event.GetPosition()))
    {
        if (m_rightPressActive || m_boxSelectPending)
            ResetTransientTacticalPointerState("quick-unit-panel-right-click");
        if (canvas) canvas->Refresh(false);
        return;
    }
    if (m_boxSelectPending)
    {
        ResetBoxSelectionGesture();
        if (canvas) canvas->Refresh();
    }
    if (m_tutorial_stage == 1 && m_tutorial_command == 4 && event.RightUp())
        m_tutorial_pressed_rmb = true;
    if (!spell_map || !spell_map->IsLoaded() || inUnitOptions()) return;

    const auto point = TacticalMousePoint(event.GetPosition());
    if (event.RightDown())
    {
        if (m_rightPressActive)
            ResetTransientTacticalPointerState("new-right-down-before-right-up");
        m_rightPressActive = true;
        m_rightDragged = false;
        m_rightPressStart = event.GetPosition();
        if (spell_map->isGameMode())
        {
            // Retail: hold RMB to show movement reach, never drag the camera.
            // Keep Shift+RMB to inspect a unit without changing the overlay.
            spell_map->scroller.Idle();
            m_rightRangeActive = !event.ShiftDown() && !m_deployment_active &&
                !inSubForm() && !spell_map->IsGroupMode() && !m_inspectUnit &&
                !m_mission_end_flow && !m_mission_result_visible;
            SyncTemporaryRangeViewMode();
        }
        else
            spell_map->scroller.SetRef(point.x, point.y); // editor behavior
    }
    else if (event.RightUp())
    {
        const bool openInfo = event.ShiftDown() && !m_rightDragged &&
            !m_deployment_active && !inSubForm();
        if (openInfo)
            spell_map->scroller.Move(point.x, point.y);
        MapUnit* inspected = openInfo ? spell_map->GetCursorUnit() : nullptr;
        spell_map->scroller.Idle();
        m_rightPressActive = false;
        m_rightRangeActive = false;
        m_rightDragged = false;
        SyncTemporaryRangeViewMode();
        if (inspected && inspected->unit && !inspected->hide &&
            (!inspected->is_enemy || inspected->is_visible == 2))
        {
            OpenTacticalUnitInfo(inspected);
            return;
        }
    }
    if (canvas) canvas->Refresh();
}


// select all tiles// select all tiles

// deselect all tiles

// select or deselect tiles


// copy map selection to copy buffer

// clear map copy buffer

// try place copy buffer to map


// try place copy buffer to map


// invalidate map region (retexturing)


// delete object or stuff




// canvas left click
void MainFrame::OnCanvasLMouseDown(wxMouseEvent& event)
{
    if (m_mission_end_flow)
    {
        if (m_mission_result_visible && event.LeftDown())
        {
            if (m_mission_result_stage == MissionResultStage::Debrief &&
                spell_data && spell_data->font && canvas)
            {
                const auto layout = spellcross_mission_debrief::Compute(
                    spell_data->font->GetHeight() + 1,
                    static_cast<int>(m_mission_debrief_lines.size()));
                const wxSize cs = canvas->GetClientSize();
                const double scale = (std::min)(
                    cs.x / 640.0, cs.y / 480.0);
                if (layout.max_scroll_line > 0 && scale > 0.0)
                {
                    const int ox = (cs.x - static_cast<int>(
                        std::lround(640.0 * scale))) / 2;
                    const int oy = (cs.y - static_cast<int>(
                        std::lround(480.0 * scale))) / 2;
                    const int px = static_cast<int>((event.GetX() - ox) / scale);
                    const int py = static_cast<int>((event.GetY() - oy) / scale);
                    const int barX = layout.panel_x +
                        spellcross_mission_debrief::ScrollbarX;
                    const int barY = layout.panel_y +
                        spellcross_mission_debrief::ScrollbarY;
                    if (px >= barX - 5 && px < barX + 15 &&
                        py >= barY && py <= barY + layout.ScrollbarHeight())
                    {
                        m_mission_debrief_scroll_line =
                            spellcross_mission_debrief::ScrollFromTrack(
                                py - barY, layout);
                        m_mission_debrief_dragging = true;
                        canvas->Refresh(false);
                        return; // track click scrolls, never skips the page
                    }
                }
            }
            DismissMissionResultOverlay(); // original click-to-continue
        }
        return;
    }
	if (!event.LeftDown())
		return;
    if (m_boxSelectPending ||
        (m_rightPressActive && !event.RightIsDown()))
        ResetTransientTacticalPointerState("new-left-down-with-stale-gesture");
    if (HandleQuickUnitPanelClick(event))
        return;
    if (m_tacticalInfoVisible && !m_tacticalInfoHealRect.IsEmpty() &&
        m_tacticalInfoHealRect.Contains(event.GetPosition()) &&
        !inSubForm() && !m_deployment_active && !m_mission_result_visible)
    {
        auto* selected = spell_map ? spell_map->GetSelectedUnit() : nullptr;
        if (selected && selected->id == m_tacticalInfoHealUnitId && CanHealTacticalInfoUnit(selected))
            spell_map->OnHUDhealUnit();
        if (canvas) canvas->Refresh(false);
        return; // A disabled or stale heal button must not issue a map command.
    }
	const bool can_box_select = spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
		spell_map->IsBoxSelectionEnabled() &&
		!inSubForm() && !m_deployment_active && !m_inspectUnit &&
		!spell_map->IsEnemyTurnRunning() && !spell_map->IsActiveGroupMoving() &&
		spellcross_display::ToLogical(event.GetY()) <
			spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX()));
	if (can_box_select)
	{
		m_boxSelectPending = true;
		m_boxSelecting = false;
		m_boxSelectStart = event.GetPosition();
		m_boxSelectCurrent = m_boxSelectStart;
		if (canvas && !canvas->HasCapture())
			canvas->CaptureMouse();
		return;
	}

	HandleCanvasLeftClick(event);
}

void MainFrame::OnCanvasLMouseUp(wxMouseEvent& event)
{
    if (m_mission_debrief_dragging)
    {
        m_mission_debrief_dragging = false;
        return;
    }
	if (!m_boxSelectPending)
		return;

	m_boxSelectCurrent = event.GetPosition();
	if (!m_boxSelecting)
	{
		const int threshold = FromDIP(6);
		m_boxSelecting = spellcross_tactical::IsSelectionDrag(
			m_boxSelectStart.x, m_boxSelectStart.y,
			m_boxSelectCurrent.x, m_boxSelectCurrent.y, threshold);
	}
	const bool was_selecting = m_boxSelecting;
	const wxPoint click_pos = m_boxSelectStart;
	const wxPoint release_pos = m_boxSelectCurrent;
	ResetBoxSelectionGesture();

	if (was_selecting)
	{
		const wxPoint logical_start = TacticalMousePoint(click_pos);
		const wxPoint logical_end = TacticalMousePoint(release_pos);
		spell_map->SelectUnitsInScreenRect(spellcross_tactical::NormalizeSelectionRect(
			logical_start.x, logical_start.y, logical_end.x, logical_end.y));
		if (canvas) canvas->Refresh();
		return;
	}

	wxMouseEvent click(event);
	click.SetPosition(click_pos);
	HandleCanvasLeftClick(click);
}

void MainFrame::CloseTacticalUnitInfo()
{
    if (m_unitInfoDialog)
        m_unitInfoDialog->Dismiss();
}

void MainFrame::OpenTacticalUnitInfo(MapUnit* unit)
{
    if (!spell_map || !spell_data || !canvas || !unit || !unit->unit ||
        unit->hide || (unit->is_enemy && unit->is_visible != 2) ||
        m_unitInfoDialogOpen)
        return;

    m_inspectUnit = false;
    SetCursor(*spell_data->gres.cur_pointer);
    // A child panel overlays only the game canvas. Unlike wxDialog::ShowModal,
    // it never disables the frame's custom wxToolBar menu.
    m_unitInfoDialogOpen = true;
    m_unitInfoDialog = new TacticalUnitInfoDialog(canvas, spell_map, spell_data, unit,
        [this](MapUnit* inspected) -> bool
        {
            if (!inspected || !inspected->unit) return false;
            if (!inspected->is_enemy) return true;
            return m_strategicLevel &&
                m_strategicLevel->IsTacticalEnemyDescriptionAvailable(
                    inspected->unit->type_id);
        },
        [this](MapUnit* inspected) -> std::vector<std::string>
        {
            if (!inspected || inspected->is_enemy || !m_strategicLevel)
                return {};
            return m_strategicLevel->GetHostedCommanderLabels(inspected->strategic_uid);
        },
        [this](MapUnit* chosen)
        {
            // Dismiss clears the pointer before destroying the panel.
            m_unitInfoDialog = nullptr;
            m_unitInfoDialogOpen = false;
            if (chosen && spell_map && !chosen->is_enemy)
                spell_map->SelectUnit(chosen, true);
            if (canvas)
            {
                canvas->SetFocus();
                canvas->Refresh();
            }
        });
    m_unitInfoDialog->Show();
    m_unitInfoDialog->Raise();
    m_unitInfoDialog->SetFocus();
}

// Original tactical Info button and Shift+RMB lead to this same dossier.
void MainFrame::HandleCanvasLeftClick(wxMouseEvent& event)
{
    if (!spell_map || !spell_map->IsLoaded() || inUnitOptions()) return;
    if (spellcross_display::ToLogical(event.GetY()) >=
        spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX()))) return;
    const auto point = TacticalMousePoint(event.GetPosition());
    spell_map->scroller.Move(point.x, point.y);
    if (m_deployment_active)
    {
        PlaceDeploymentUnit(spell_map->GetSelection(nullptr), event.ShiftDown());
        return;
    }
    if (form_minimap && form_minimap->form)
        wxQueueEvent(form_minimap->form, new wxCloseEvent(wxEVT_CLOSE_WINDOW, ID_MINIMAP_WIN));
    if (m_inspectUnit)
    {
        MapUnit* unit = spell_map->GetCursorUnit();
        if (unit && unit->unit && !unit->hide &&
            (!unit->is_enemy || unit->is_visible == 2))
            OpenTacticalUnitInfo(unit);
        return;
    }
    select_pos = spell_map->GetSelection(nullptr);
    if (m_tutorial_stage == 1 && m_tutorial_command == 7 &&
        select_pos.IsSelected() && spell_map->ConvXY(select_pos) == 868)
        m_tutorial_clicked_square = true;
    if (spell_map->IsGroupMode())
    {
        if (!spell_map->IsActiveGroupMoving())
        {
            MapUnit* unit = spell_map->GetGroupCursorUnit(event.ShiftDown());
            if (unit) spell_map->SelectUnit(unit);
            else if (!event.ShiftDown()) spell_map->MoveUnit(select_pos, event.AltDown());
        }
    }
    else
    {
        int options = spell_map->GetUnitOptions();
        // The original I_TAB chooser is for ambiguous clicks only. A single
        // possible action executes immediately: constructing a two-button
        // chooser with one action used to close an uninitialised window.
        // A single ground/air target uses the native generic ATTACK glyph
        // when paired with MOVE or SELECT; two target layers remain distinct.
        if (!!(options & SpellMap::UNIT_OPT_LOWER) != !!(options & SpellMap::UNIT_OPT_UPPER))
            options = (options & ~(SpellMap::UNIT_OPT_LOWER | SpellMap::UNIT_OPT_UPPER)) | SpellMap::UNIT_OPT_ATTACK;
        const unsigned int bits = static_cast<unsigned int>(options);
        unsigned int action_count = 0;
        for (unsigned int remaining = bits; remaining; remaining &= remaining - 1)
            ++action_count;
        // When a player clicks but MOVE/ATTACK/SELECT options unexpectedly
        // disappear, leave a *bounded* breadcrumb to distinguish stale ranges,
        // depleted AP, active group mode and enemy-phase input locks.
        // Only the first and every 10th consecutive rejected click are logged.
        static unsigned int no_action_clicks = 0;
        if (action_count == 0 && select_pos.IsSelected() && spell_map->isGameMode())
        {
            ++no_action_clicks;
            if (no_action_clicks == 1 || no_action_clicks % 10 == 0)
            {
                MapUnit* selected = spell_map->GetSelectedUnit();
                spellcross_diag::Log(spellcross_diag::Level::Warning, "CONTROL",
                    "No individual action at=(%d,%d) selected=%d ap=%d shots=%d"
                    " move_state=%d attack_state=%d group=%d box=%d group_moving=%d enemy_turn=%d"
                    " input_lock=%s consecutive_clicks=%u",
                    select_pos.x, select_pos.y,
                    selected ? selected->id : -1,
                    selected ? selected->action_points : -1,
                    selected ? selected->GetFireCount() : -1,
                    selected ? static_cast<int>(selected->move_state) : -1,
                    selected ? static_cast<int>(selected->attack_state) : -1,
                    spell_map->GetActiveGroup(), static_cast<int>(spell_map->IsBoxGroupMode()),
                    static_cast<int>(spell_map->IsActiveGroupMoving()),
                    static_cast<int>(spell_map->IsEnemyTurnRunning()),
                    spell_map->GetTacticalInputBlockReason(), no_action_clicks);
            }
        }
        else if (action_count != 0)
            no_action_clicks = 0;
        // A stale or unfinished asynchronous MOVE preview must not
        // permanently lock the player out. If no cursor action is offered,
        // try one authoritative synchronous path calculation on the CLICK,
        // never on every mouse-motion event. MoveUnit itself checks AP,
        // tactical input locks, occupancy and valid terrain before moving.
        if (action_count == 0 && select_pos.IsSelected() &&
            spell_map->isGameMode() &&
            std::string(spell_map->GetTacticalInputBlockReason()) == "none")
        {
            MapUnit* current = spell_map->GetSelectedUnit();
            if (current && !current->is_enemy && current->unit &&
                select_pos != current->coor &&
                spell_map->MoveUnit(select_pos, event.AltDown()) == 0)
            {
                no_action_clicks = 0;
                if (canvas) canvas->Refresh();
                return;
            }
        }
        if (action_count == 1)
        {
            OnUnitClick_cb(options);
        }
        else if (action_count > 1)
        {
            wxPoint pos = event.GetPosition();
            pos.x -= 15;
            pos.y -= 15;
            form_unit_opts = new FormUnitOpts(canvas, ID_UNIT_MODE_WIN, pos,
                spell_data, options, bind(&MainFrame::OnUnitClick_cb, this, placeholders::_1));
        }
    }
    if (canvas) canvas->Refresh();
}

void MainFrame::ResetBoxSelectionGesture()
{
	m_boxSelectPending = false;
	m_boxSelecting = false;
	if (canvas && canvas->HasCapture())
		canvas->ReleaseMouse();
}

wxRect MainFrame::CurrentBoxSelectionRect() const
{
	const auto rect = spellcross_tactical::NormalizeSelectionRect(
		m_boxSelectStart.x, m_boxSelectStart.y, m_boxSelectCurrent.x, m_boxSelectCurrent.y);
	return wxRect(rect.left, rect.top,
		(std::max)(1, rect.right - rect.left),
		(std::max)(1, rect.bottom - rect.top));
}

// on canvas mouse enter
void MainFrame::OnCanvasMouseEnter(wxMouseEvent& event)
{
    if(inSubForm())
        return;

    canvas->SetFocus();
    if (spell_map && spell_map->IsLoaded() && spell_map->isGameMode())
    {
        const auto point = TacticalMousePoint(event.GetPosition());
        spell_map->scroller.Move(point.x, point.y);
        UpdateTacticalMapCursor(event.GetPosition(), event.ShiftDown());
    }
}

void MainFrame::OnCanvasMouseCaptureLost(wxMouseCaptureLostEvent&)
{
    m_mission_debrief_dragging = false;
    ResetTransientTacticalPointerState("native-mouse-capture-lost");
    if (spell_map && spell_map->IsLoaded())
        spell_map->scroller.Idle();
    if (canvas)
        canvas->Refresh();
}
// on canvas mouse leave
void MainFrame::OnCanvasMouseLeave(wxMouseEvent& event)
{
    SetCursor(*wxSTANDARD_CURSOR);
    m_edgePan.Reset();

    if(!spell_map || !spell_map->IsLoaded())
        return;
    if(inUnitOptions())
        return;

    if (!m_rightRangeActive && !m_rangeMoveKeyDown && !m_rangeAttackKeyDown)
        spell_map->SetUnitRangeViewMode(SpellMap::UNIT_RANGE_NONE);
    spell_map->scroller.Idle();
    if (m_tacticalInfoVisible && canvas) canvas->Refresh(false);
}
bool MainFrame::IsTacticalCursorWaiting()
{
    if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode() || m_deployment_active)
        return false;
    const bool global_block =
        std::strcmp(spell_map->GetTacticalInputBlockReason(), "none") != 0 ||
        spell_map->IsActiveGroupMoving() || spell_map->IsQuickGroupActionRunning();
    // Attack() refuses a new shot while the selected shooter is still in
    // DIR/SHOT/FLIGHT/HIT/cleanup. Do not infer this from remaining AP, which
    // may already have been deducted before impact. Selection of another
    // idle unit must not inherit the previous shooter's wait cursor.
    const auto* selected = spell_map->GetSelectedUnit();
    return spellcross_tactical::TacticalCursorWaiting(global_block,
        selected && selected->attack_state != MapUnit::ATTACK_STATE::IDLE,
        selected && selected->action_state == MapUnit::ACTION_STATE::KAMIKAZE);
}

// Resolve the cursor from the same authoritative options used by click handling.
void MainFrame::UpdateTacticalMapCursor(const wxPoint& position, bool shift_down)
{
    if (!spell_data || !spell_map || !spell_map->IsLoaded() || !canvas)
        return;
    auto& gres = spell_data->gres;
    auto show = [this](wxCursor* cursor)
    {
        SetCursor(cursor && cursor->IsOk() ? *cursor : *wxSTANDARD_CURSOR);
    };
    if (inUnitOptions() || m_unitInfoDialogOpen || m_mission_result_visible ||
        m_mission_end_flow || m_nativeMenuOpen)
        return;
    if (IsTacticalCursorWaiting())
    {
        if (gres.cur_wait && gres.cur_wait->IsOk()) show(gres.cur_wait);
        else SetCursor(wxCursor(wxCURSOR_WAIT));
        return;
    }
    if (QuickUnitOverlayContains(position) ||
        spellcross_display::ToLogical(position.y) >=
            spell_map->GetHUDtop(spellcross_display::ToLogical(position.x)) ||
        m_boxSelecting || (m_rightPressActive && m_rightDragged))
    {
        show(gres.cur_pointer);
        return;
    }
    const auto at = spell_map->GetSelection(nullptr);
    if (m_deployment_active)
    {
        show(IsDeploymentSquare(at) ? gres.cur_move : gres.cur_pointer);
        return;
    }
    if (m_inspectUnit)
    {
        show(gres.cur_info);
        return;
    }

    int options = 0;
    if (spell_map->IsGroupMode())
        options = spell_map->GetGroupCursorUnit(shift_down)
            ? SpellMap::UNIT_OPT_SELECT : (at.IsSelected() && !shift_down ? SpellMap::UNIT_OPT_MOVE : 0);
    else
        options = spell_map->GetUnitOptions();

    const bool ground = (options & SpellMap::UNIT_OPT_LOWER) != 0;
    const bool air = (options & SpellMap::UNIT_OPT_UPPER) != 0;
    bool stacked = false;
    if (ground != air && at.IsSelected())
    {
        // Layer arrows distinguish a target when both layers visibly occupy
        // a square. Do not disclose a hidden enemy through a different cursor.
        bool visible_ground = false, visible_air = false;
        for (auto* u : spell_map->units)
        {
            if (!u || !u->unit || u->hide || u->isDead() || u->coor != at ||
                (u->is_enemy && u->is_visible != 2))
                continue;
            if (u->unit->isAir()) visible_air = true;
            else visible_ground = true;
        }
        stacked = visible_ground && visible_air;
    }
    using namespace spellcross_tactical;
    const CursorChoices choices{
        (options & SpellMap::UNIT_OPT_MOVE) != 0,
        (options & SpellMap::UNIT_OPT_SELECT) != 0,
        ground, air,
        (options & SpellMap::UNIT_OPT_ATTACK) != 0,
        (options & (SpellMap::UNIT_OPT_SELECT_LOWER | SpellMap::UNIT_OPT_SELECT_UPPER)) != 0,
        stacked
    };
    switch (ChooseTacticalCursor(choices))
    {
        case TacticalCursor::Move: show(gres.cur_move); break;
        case TacticalCursor::Select: show(gres.cur_select); break;
        case TacticalCursor::Attack: show(gres.cur_attack); break;
        case TacticalCursor::AttackGround: show(gres.cur_attack_down); break;
        case TacticalCursor::AttackAir: show(gres.cur_attack_up); break;
        case TacticalCursor::ChooseAttack: show(gres.cur_attack_up_down); break;
        case TacticalCursor::ChooseAction: show(gres.cur_question); break;
        default: show(gres.cur_pointer); break;
    }
}

// A turn, reaction, camera pan, keyboard selection or animation can change
// the available action without a mouse-motion event. Limit stationary hit
// tests to 10 Hz instead of repeatedly waiting on the range worker at 100 Hz.
void MainFrame::RefreshStationaryTacticalCursor(std::chrono::steady_clock::time_point now)
{
    if (!canvas || !spell_map || !spell_map->isGameMode() || !IsShownOnScreen() ||
        !IsActive() || IsIconized() || inSubForm() || m_nativeMenuOpen ||
        m_mission_end_flow || m_mission_result_visible ||
        m_boxSelectPending || m_rightPressActive || now < m_nextTacticalCursorRefresh)
        return;
    m_nextTacticalCursorRefresh = now + std::chrono::milliseconds(100);
    const wxPoint screen = wxGetMousePosition();
    if (!canvas->GetScreenRect().Contains(screen))
        return;
    const wxPoint position = canvas->ScreenToClient(screen);
    if (!QuickUnitOverlayContains(position) &&
        spellcross_display::ToLogical(position.y) <
            spell_map->GetHUDtop(spellcross_display::ToLogical(position.x)))
    {
        // PanBy already invalidates hit-testing; do not generate fake mouse
        // motion (or mark an unchanged pointer as moved) on every timer tick.
        const auto point = TacticalMousePoint(position);
        if (spell_map->scroller.GetCursor() != std::make_tuple(point.x, point.y))
            spell_map->scroller.Move(point.x, point.y);
    }
    UpdateTacticalMapCursor(position, wxGetKeyState(WXK_SHIFT));
}

// on canvas mouse move
void MainFrame::OnCanvasMouseMove(wxMouseEvent& event)
{
    if (m_mission_result_visible)
    {
        // The debrief is modal. Dragging its scrollbar cannot move/select
        // tactical units underneath the panel.
        if (m_mission_debrief_dragging && event.LeftIsDown() &&
            m_mission_result_stage == MissionResultStage::Debrief &&
            spell_data && spell_data->font && canvas)
        {
            const auto layout = spellcross_mission_debrief::Compute(
                spell_data->font->GetHeight() + 1,
                static_cast<int>(m_mission_debrief_lines.size()));
            const wxSize cs = canvas->GetClientSize();
            const double scale = (std::min)(cs.x / 640.0, cs.y / 480.0);
            if (scale > 0.0 && layout.max_scroll_line > 0)
            {
                const int oy = (cs.y - static_cast<int>(
                    std::lround(480.0 * scale))) / 2;
                const int y = static_cast<int>((event.GetY() - oy) / scale);
                const int trackY = layout.panel_y +
                    spellcross_mission_debrief::ScrollbarY;
                m_mission_debrief_scroll_line =
                    spellcross_mission_debrief::ScrollFromTrack(
                        y - trackY, layout);
                canvas->Refresh(false);
            }
        }
        else if (!event.LeftIsDown())
            m_mission_debrief_dragging = false;
        return;
    }
    if (!spell_map || !spell_map->IsLoaded() || inUnitOptions()) return;
    // Let the matching wxEVT_*_UP finish before the watchdog treats
    // a released right button as an orphaned camera drag.
    if (m_rightPressActive && !m_rightRangeActive && event.RightIsDown() && !m_rightDragged)
    {
        m_rightDragged = spellcross_tactical::IsSelectionDrag(
            m_rightPressStart.x, m_rightPressStart.y,
            event.GetX(), event.GetY(), FromDIP(6));
    }
	if (m_boxSelectPending && event.LeftIsDown())
	{
		m_boxSelectCurrent = event.GetPosition();
		if (!m_boxSelecting)
		{
			const int threshold = FromDIP(6);
			m_boxSelecting = spellcross_tactical::IsSelectionDrag(
				m_boxSelectStart.x, m_boxSelectStart.y,
				m_boxSelectCurrent.x, m_boxSelectCurrent.y, threshold);
		}
		if (m_boxSelecting)
		{
			SetCursor(*spell_data->gres.cur_pointer);
			if (canvas) canvas->Refresh();
			return;
		}
	}
    static bool last_in_hud = false;
    if ((!m_boxSelectPending && !m_rightPressActive &&
            QuickUnitOverlayContains(event.GetPosition())) ||
        spellcross_display::ToLogical(event.GetY()) >=
        spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX())))
    {
        if (!m_rightRangeActive && !m_rangeMoveKeyDown && !m_rangeAttackKeyDown)
            spell_map->SetUnitRangeViewMode(SpellMap::UNIT_RANGE_NONE);
        if (!last_in_hud) spell_map->InvalidateHUDbuttons();
        spell_map->scroller.Idle();
        last_in_hud = true;
        spell_map->ClearSelections();
        UpdateTacticalMapCursor(event.GetPosition(), event.ShiftDown());
    }
    else
    {
        const auto point = TacticalMousePoint(event.GetPosition());
        spell_map->scroller.Move(point.x, point.y);
        last_in_hud = false;
        UpdateTacticalMapCursor(event.GetPosition(), event.ShiftDown());
    }
    if (GetStatusBar() && GetStatusBar()->IsShown()) GetStatusBar()->Hide();
    if (canvas) canvas->Refresh();
}
// on canvas wheel
void MainFrame::OnCanvasMouseWheel(wxMouseEvent& event)
{
    if (m_mission_result_visible)
    {
        // The result is painted in the tactical canvas, not a wx dialog.
        // Intercept the wheel before the tactical zoom/HUD guard (#178).
        if (m_mission_result_stage == MissionResultStage::Debrief &&
            spell_data && spell_data->font &&
            event.GetWheelAxis() == wxMOUSE_WHEEL_VERTICAL &&
            event.GetWheelDelta() > 0)
        {
            const auto layout = spellcross_mission_debrief::Compute(
                spell_data->font->GetHeight() + 1,
                static_cast<int>(m_mission_debrief_lines.size()));
            const int notches = (std::max)(1,
                std::abs(event.GetWheelRotation()) / event.GetWheelDelta());
            const int direction = event.GetWheelRotation() > 0 ? -1 : 1;
            m_mission_debrief_scroll_line =
                spellcross_mission_debrief::ClampScroll(
                    m_mission_debrief_scroll_line + direction * 3 * notches,
                    layout);
            if (canvas) canvas->Refresh(false);
        }
        return; // never zoom the battlefield under a result overlay
    }
    if (!spell_map || !spell_map->IsLoaded() || !event.GetWheelDelta())
        return;
    if (QuickUnitOverlayContains(event.GetPosition()))
        return;
    if (!spell_map->isGameMode())
    {
        spell_map->scroller.ResizeSelection(event.GetWheelRotation() / event.GetWheelDelta());
        canvas->Refresh();
        return;
    }
    if (inUnitOptions() || m_mission_end_flow ||
        event.GetWheelAxis() != wxMOUSE_WHEEL_VERTICAL ||
        spellcross_display::ToLogical(event.GetY()) >=
        spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX())))
    {
        event.Skip();
        return;
    }

    if (m_tacticalInfoVisible && m_tacticalInfoScrollMax > 0 &&
        !inSubForm() && m_tacticalInfoScrollRect.Contains(event.GetPosition()))
    {
        const int notches = (std::max)(1,
            std::abs(event.GetWheelRotation()) / event.GetWheelDelta());
        const int direction = event.GetWheelRotation() > 0 ? -1 : 1;
        m_tacticalInfoScrollOffset = std::clamp(
            m_tacticalInfoScrollOffset + direction * notches * FromDIP(48),
            0, m_tacticalInfoScrollMax);
        // Do not allow the old hitbox to issue a heal before the repaint.
        m_tacticalInfoHealRect = wxRect();
        m_tacticalInfoHealUnitId = -1;
        if (canvas) canvas->Refresh(false);
        return;
    }

    const int previous = m_tacticalZoom.Percent();
    if (!m_tacticalZoom.Wheel(event.GetWheelRotation(), event.GetWheelDelta()))
        return;
    const int current = m_tacticalZoom.Percent();
    const auto [x, y] = spell_map->scroller.GetScroll();
    const auto size = TacticalMapSize(canvas->GetClientSize());
    spell_map->scroller.SetSurface(size.x, size.y);
    spell_map->scroller.SetPos(
        spellcross_tactical::AnchoredScroll(x, spellcross_display::ToLogical(event.GetX()), previous, current),
        spellcross_tactical::AnchoredScroll(y, spellcross_display::ToLogical(event.GetY()), previous, current));
    spell_map->RenderPrepare();
    const auto point = TacticalMousePoint(event.GetPosition());
    spell_map->scroller.Move(point.x, point.y);
    // Zoom must not reactivate camera dragging during a held RMB preview.
    spell_map->InvalidateHUDbuttons();
    canvas->Refresh();
}
// on canvas key down
void MainFrame::OnCanvasKeyDown(wxKeyEvent& event)
{
    if (m_mission_result_visible)
    {
        // Keep the original mission-result modal state. Navigation keys read
        // the full narrative; Enter advances only as the original click did.
        const int resultKey = event.GetKeyCode();
        if (m_mission_result_stage == MissionResultStage::Debrief &&
            spell_data && spell_data->font)
        {
            const auto layout = spellcross_mission_debrief::Compute(
                spell_data->font->GetHeight() + 1,
                static_cast<int>(m_mission_debrief_lines.size()));
            int next = m_mission_debrief_scroll_line;
            switch (resultKey)
            {
            case WXK_UP:       --next; break;
            case WXK_DOWN:     ++next; break;
            case WXK_PAGEUP:   next -= spellcross_mission_debrief::PageStep(layout); break;
            case WXK_PAGEDOWN: next += spellcross_mission_debrief::PageStep(layout); break;
            case WXK_HOME:     next = 0; break;
            case WXK_END:      next = layout.max_scroll_line; break;
            default: break;
            }
            next = spellcross_mission_debrief::ClampScroll(next, layout);
            if (next != m_mission_debrief_scroll_line)
            {
                m_mission_debrief_scroll_line = next;
                if (canvas) canvas->Refresh(false);
                return;
            }
        }
        if (resultKey == WXK_RETURN || resultKey == WXK_NUMPAD_ENTER)
            DismissMissionResultOverlay();
        return; // Escape / gameplay shortcuts must not activate behind overlay
    }
    if(!spell_map)
    {
        event.Skip();
        return;
    }

    int key = event.GetKeyCode();
    if (key == WXK_ESCAPE && m_inspectUnit)
    {
        m_inspectUnit = false;
        SetCursor(*spell_data->gres.cur_pointer);
        return;
    }

    if (m_tutorial_stage == 1 && m_tutorial_command == 4 &&
        (key == 'M' || key == 'm'))
        m_tutorial_pressed_m = true;

    if (m_deployment_active)
    {
        if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER)
            FinishDeployment();
        else if (key == WXK_ESCAPE)
        {
            wxCommandEvent evt;
            OnOpenMainMenu(evt);
        }
        else
            event.Skip();
        return;
    }

    // ESC opens the main menu only when no tactical overlay is active.
    // In EN group mode it belongs to group control instead.
    if(key == WXK_ESCAPE)
    {
        if (form_unit_opts || form_message || form_video_box ||
            form_map_options || form_minimap || form_units_list)
        {
            event.Skip();
            return;
        }

        if (spell_map->isGameMode() && spell_map->IsGroupMode())
        {
            spell_map->SetActiveGroup(0);
            if(canvas) canvas->Refresh();
            return;
        }

        wxCommandEvent evt;
        OnOpenMainMenu(evt);
        return;
    }

    // EN group-mode shortcuts. Process these before ordinary M/A range keys,
    // otherwise ALT+A would be swallowed by temporary attack-range display.
    if(spell_map->isGameMode())
    {
        int group_slot = 0;
        const int raw = (int)event.GetRawKeyCode();
        if(key >= '1' && key <= '8')
            group_slot = key - '0';
        else if(key >= WXK_NUMPAD1 && key <= WXK_NUMPAD8)
            group_slot = key - WXK_NUMPAD0;
        else if(raw >= 0x31 && raw <= 0x38)
            group_slot = raw - 0x30;

        if(group_slot != 0)
        {
            spell_map->SetActiveGroup(group_slot);
            if(canvas) { canvas->SetFocus(); canvas->Refresh(); }
            return;
        }

        if(spell_map->IsGroupMode() && event.AltDown() && (key == 'A' || key == 'a'))
        {
            spell_map->AddAllUnitsToActiveGroup();
            if(canvas) canvas->Refresh();
            return;
        }
    }

    // Original tactical range hotkeys.
    // SPACE cycles persistent modes: Normal -> Move -> Attack -> Normal.
    // M/A temporarily override the current mode only while the key is held.
    // Group mode owns its own controls and intentionally suppresses these.
    if(spell_map->isGameMode() && !spell_map->IsGroupMode())
    {
        if(key == WXK_SPACE && !event.ControlDown() &&
            !event.AltDown() && !event.ShiftDown() && CanCycleTacticalRangeView())
        {
            // Fallback for ports which deliver KEY_DOWN without CHAR_HOOK.
            if (!event.IsAutoRepeat())
                CycleTacticalRangeView();
            return;
        }

        if(key == 'M' || key == 'm')
        {
            if(!m_rangeMoveKeyDown)
            {
                m_rangeMoveKeyDown = true;
                SyncTemporaryRangeViewMode();
            }
            if(canvas) canvas->Refresh();
            return;
        }

        if(key == 'A' || key == 'a')
        {
            if(!m_rangeAttackKeyDown)
            {
                m_rangeAttackKeyDown = true;
                SyncTemporaryRangeViewMode();
            }
            if(canvas) canvas->Refresh();
            return;
        }
    }

    // keep existing controls working
    event.Skip();
}

void MainFrame::OnCanvasKeyUp(wxKeyEvent& event)
{
    if(!spell_map || !spell_map->isGameMode())
    {
        event.Skip();
        return;
    }

    int key = event.GetKeyCode();
    bool handled = false;

    if(key == 'M' || key == 'm')
    {
        m_rangeMoveKeyDown = false;
        handled = true;
    }
    else if(key == 'A' || key == 'a')
    {
        m_rangeAttackKeyDown = false;
        handled = true;
    }

    if(!handled)
    {
        event.Skip();
        return;
    }

    // Restore the still-held input or the saved SPACE selection.
    SyncTemporaryRangeViewMode();

    if(canvas) canvas->Refresh();
}

