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

void MainFrame::StartTacticalGame()
{
    if (!spell_map || !spell_map->IsLoaded()) return;
    const auto mission = std::filesystem::path(spell_map->map_path).filename().string();
    spellcross_diag::Log(spellcross_diag::Level::Info, "TACTICAL",
        "Mission start map=%s units=%llu", mission.c_str(),
        static_cast<unsigned long long>(spell_map->units.size()));
    spell_map->SetGameMode(1);
    UpdateTacticalMusic(true);
    if (spell_map->saves) spell_map->saves->Clear(spell_map->GetTacticalSaveLimit());
    if (spell_map->events) spell_map->events->ResetEvents();

    // Pending strategic companies are not on the map. During deployment
    // enemies/AI and mission-start scripts are paused, and no initial
    // tactical save is produced before the roster has been placed.
    m_deployment_active = m_deployment_requested && !m_deployment_units.empty();
    m_deployment_camera_pending = m_deployment_active;
    spell_map->SetDeploymentMode(m_deployment_active);
    if (!m_deployment_active)
    {
        if (spell_map->saves) spell_map->saves->SaveInitial();
        spell_map->MissionStartEvent();
    }
    if (spell_map->unit_view)
    {
        spell_map->unit_view->ClearEvents();
        spell_map->unit_view->ClearUnitsView(SpellMap::ViewRange::ClearMode::RESET);
        spell_map->unit_view->AddUnitsView();
    }
    if (m_deployment_active)
    {
        m_deployment_blink_ticks = 0;
        spell_map->deployment_blink_visible = true;
        SelectDeploymentUnit(0);
        if (spellcross_autodeploy::Enabled() && !AutoDeployUnits())
        {
            // Malformed START data must not soft-lock this battle.
            wxMessageBox("Automatic deployment cannot place every company "
                         "on a legal START square. Use manual deployment "
                         "for this battle.", "Autodeploy",
                         wxOK | wxICON_WARNING, this);
        }
    }
    if (canvas) canvas->Refresh();
}

// The original Spellcross allowed placement only on START crosses. Neither
// enemy nor mission/event units may be moved during this phase.
bool MainFrame::IsDeploymentSquare(const MapXY& tile) const
{
    if (!spell_map || !tile.IsSelected()) return false;
    for (const MapXY& start : spell_map->start)
        if (start.x == tile.x && start.y == tile.y)
            return true;
    return false;
}

void MainFrame::ResetDeploymentUI()
{
    if (spell_map)
        spell_map->SetDeploymentMode(false);

    // Until clicked onto a START square the queued MapUnit belongs to
    // MainFrame, not SpellMap. Delete only those remaining in the queue.
    for (size_t i = 0; i < m_deployment_units.size(); ++i)
        if (i >= m_deployment_placed.size() || !m_deployment_placed[i])
            delete m_deployment_units[i];

    m_deployment_units.clear();
    m_deployment_placed.clear();
    m_deployment_requested = false;
    m_deployment_active = false;
    m_deployment_camera_pending = false;
    m_autoDeploymentCameraPending = false;
    m_autoDeploymentFocusTiles.clear();
    m_deployment_selection = 0;
    m_deployment_blink_ticks = 0;
}

void MainFrame::SelectDeploymentUnit(size_t index)
{
    if (!m_deployment_active || !spell_map || index >= m_deployment_units.size())
        return;
    MapUnit* selected = m_deployment_units[index];
    if (!selected)
        return;

    m_deployment_selection = static_cast<int>(index);
    if (m_deployment_placed[index])
    {
        // Already on battlefield: show this company and allow repositioning.
        spell_map->deployment_preview_unit = nullptr;
        spell_map->SelectUnit(selected);
    }
    else
    {
        // Native left HUD shows the unplaced company's type/stats, without
        // exposing it as an active battlefield entity.
        spell_map->SelectUnit(nullptr);
        spell_map->deployment_preview_unit = selected;
    }
    spell_map->InvalidateHUDbuttons();
    if (canvas) canvas->Refresh();
}

// No extra widgets: the original unit HUD and START crosses provide all
// interaction during the frozen pre-battle placement phase.

void MainFrame::PlaceDeploymentUnit(MapXY tile, bool swap)
{
    if (!m_deployment_active || !spell_map || !tile.IsSelected())
        return;
    if (tile.x < 0 || tile.y < 0 || tile.x >= spell_map->x_size ||
        tile.y >= spell_map->y_size || !IsDeploymentSquare(tile))
        return;
    if (m_deployment_selection < 0 ||
        m_deployment_selection >= static_cast<int>(m_deployment_units.size()))
        return;
    const size_t selectedIndex = static_cast<size_t>(m_deployment_selection);
    MapUnit* selected = m_deployment_units[selectedIndex];
    if (!selected || !selected->unit)
        return;

    const auto goodTerrain = [this](const MapUnit* unit, MapXY pos) {
        if (unit->unit->isAir()) return true;
        const uint8_t flags = spell_map->tiles[
            static_cast<size_t>(spell_map->ConvXY(pos))].flags;
        return (flags == 0 || flags == 0x60 || flags == 0x90) &&
            (flags != 0x90 || unit->unit->isWalk()) &&
            (flags != 0x60 || unit->unit->isHover());
    };

    // Clicking a company already present selects it. Shift-click swaps two
    // deployed companies on legal START squares.
    for (size_t i = 0; i < m_deployment_units.size(); ++i)
    {
        if (!m_deployment_placed[i]) continue;
        MapUnit* other = m_deployment_units[i];
        if (!other || other->coor.x != tile.x || other->coor.y != tile.y)
            continue;

        // The game's valid air/ground stacking must also work during initial
        // placement. Clicking a ground company does not stop the pending air
        // company from being placed on the same legal START square (or vice versa).
        if (!m_deployment_placed[selectedIndex] && other->unit &&
            other->unit->isAir() != selected->unit->isAir())
            continue;

        if (swap && m_deployment_placed[selectedIndex] && other != selected &&
            other->unit && other->unit->isAir() == selected->unit->isAir() &&
            goodTerrain(other, selected->coor) && goodTerrain(selected, tile))
        {
            const MapXY previous = selected->coor;
            selected->coor = other->coor;
            other->coor = previous;
            spell_map->SortUnits();
            spell_map->RecalculateTacticalFormations();
            spell_map->InvalidateUnitsView();
            SelectDeploymentUnit(selectedIndex);
        }
        else
        {
            SelectDeploymentUnit(i);
        }
        return;
    }

    // Never let a queued company overlap an enemy/scenario unit of the
    // same ground/air category. The original map placement routine searches
    // elsewhere automatically; that would violate the selected START tile.
    for (MapUnit* existing : spell_map->units)
        if (existing && existing != selected && existing->unit &&
            existing->coor.x == tile.x && existing->coor.y == tile.y &&
            existing->unit->isAir() == selected->unit->isAir())
            return;
    if (!goodTerrain(selected, tile))
        return;

    if (!m_deployment_placed[selectedIndex])
    {
        // Transfer ownership of this company to SpellMap only NOW.
        selected->coor = tile;
        selected->ActivateUnit();
        selected->ResetAP();
        selected->was_moved = true;
        spell_map->AddUnit(selected);
        spell_map->AssignUnitID(selected);
        m_deployment_placed[selectedIndex] = true;
    }
    else
    {
        selected->coor = tile;
    }

    spell_map->SortUnits();
    spell_map->RecalculateTacticalFormations();
    spell_map->InvalidateUnitsView();

    // A newly deployed company reports in, just as in the DOS game.
    // The final company is selected below (SelectUnit already plays its
    // report), so play directly only when another company is still queued.
    for (size_t i = 0; i < m_deployment_placed.size(); ++i)
        if (!m_deployment_placed[i])
        {
            if (selected->unit->sound_report)
                selected->PlayReport();
            SelectDeploymentUnit(i);
            return;
        }
    SelectDeploymentUnit(selectedIndex); // last unit reports via SelectUnit
}

bool MainFrame::AutoDeployUnits()
{
    if (!m_deployment_active || !spell_map ||
        m_deployment_units.empty() || spell_map->start.empty())
        return false;

    m_autoDeploymentCameraPending = false;
    m_autoDeploymentFocusTiles.clear();

    // Deduplicate authored START coordinates; leave enemy/scenario units alone.
    std::vector<MapXY> squares;
    for (const MapXY& pos : spell_map->start)
    {
        if (pos.x < 0 || pos.y < 0 ||
            pos.x >= spell_map->x_size || pos.y >= spell_map->y_size)
            continue;
        if (std::none_of(squares.begin(), squares.end(),
            [&](const MapXY& prev) { return prev.x == pos.x && prev.y == pos.y; }))
            squares.push_back(pos);
    }

    std::vector<spellcross_autodeploy::UnitSlots> candidates;
    candidates.reserve(m_deployment_units.size());
    for (const MapUnit* unit : m_deployment_units)
    {
        if (!unit || !unit->unit)
            return false;
        spellcross_autodeploy::UnitSlots available;
        available.is_air = unit->unit->isAir();
        for (size_t i = 0; i < squares.size(); ++i)
        {
            const MapXY pos = squares[i];
            const uint8_t flags = spell_map->tiles[
                static_cast<size_t>(spell_map->ConvXY(pos.x, pos.y))].flags;
            // Mirror the existing manual PlaceDeploymentUnit terrain rules.
            if (!available.is_air &&
                !((flags == 0 || flags == 0x60 || flags == 0x90) &&
                  (flags != 0x90 || unit->unit->isWalk()) &&
                  (flags != 0x60 || unit->unit->isHover())))
                continue;
            bool blocked = false;
            for (const MapUnit* fixed : spell_map->units)
            {
                if (fixed && fixed->unit &&
                    fixed->coor.x == pos.x && fixed->coor.y == pos.y &&
                    static_cast<bool>(fixed->unit->isAir()) == available.is_air)
                {
                    blocked = true;
                    break;
                }
            }
            if (!blocked)
                available.allowed.push_back(i);
        }
        candidates.push_back(std::move(available));
    }

    std::vector<int> assigned;
    if (!spellcross_autodeploy::Assign(candidates, squares.size(), assigned))
        return false; // plan all positions before touching game state

    std::vector<MapXY> placedPositions;
    placedPositions.reserve(assigned.size());

    // Reuse the original player-placement code for ownership, IDs, AP,
    // stacking, formation updates, fog of war and HUD refresh.
    for (size_t i = 0; i < assigned.size(); ++i)
    {
        SelectDeploymentUnit(i);
        PlaceDeploymentUnit(squares[static_cast<size_t>(assigned[i])]);
        if (i >= m_deployment_placed.size() || !m_deployment_placed[i])
            return false;
        placedPositions.push_back(m_deployment_units[i]->coor);
    }
    FinishDeployment(); // triggers MissionStart and the first tactical save
    if (!m_deployment_active)
    {
        // FinishDeployment clears its unit roster, so retain the actual placed
        // company coordinates for the initial tactical camera.
        m_autoDeploymentFocusTiles = std::move(placedPositions);
        m_autoDeploymentCameraPending = true;
        return true;
    }
    return false;
}

void MainFrame::FinishDeployment()
{
    if (!m_deployment_active || !spell_map) return;
    for (size_t i = 0; i < m_deployment_units.size(); ++i)
    {
        if (i >= m_deployment_placed.size() || !m_deployment_placed[i] ||
            !m_deployment_units[i] || !IsDeploymentSquare(m_deployment_units[i]->coor))
        {
            wxMessageBox("Place every assigned company on a marked START "
                         "square before confirming the formation.",
                         "Deployment incomplete", wxOK | wxICON_INFORMATION, this);
            return;
        }
    }

    m_deployment_active = false;
    m_deployment_camera_pending = false;
    m_deployment_requested = false;
    m_deployment_blink_ticks = 0;
    spell_map->SetDeploymentMode(false); // clears preview pointer
    m_deployment_units.clear();
    m_deployment_placed.clear();

    // Issue #171: SetGameMode(1) ran before any queued Alliance companies
    // were on the map, so its enemy XP normalization had no friendly roster
    // to average. Run the original difficulty rule now that deployment is
    // complete, BEFORE SaveInitial captures the starting battlefield state.
    spell_map->FinalizeEnemyDifficultyAfterDeployment();

    // The first real battlefield state is captured only after every unit
    // has been placed; mission AI/events can start from this point onward.
    if (spell_map->saves) spell_map->saves->SaveInitial();
    spell_map->MissionStartEvent();
    if (spell_map->unit_view)
    {
        spell_map->unit_view->ClearUnitsView(SpellMap::ViewRange::ClearMode::RESET);
        spell_map->unit_view->AddUnitsView();
    }
    spell_map->InvalidateUnitsView();
    if (canvas) { canvas->SetFocus(); canvas->Refresh(); }
}





void MainFrame::CenterDeploymentOnStartSquares()
{
    const bool manual = m_deployment_camera_pending && m_deployment_active;
    const bool automatic = m_autoDeploymentCameraPending && !m_deployment_active;
    if ((!manual && !automatic) ||
        !spell_map || !spell_map->IsLoaded() || !canvas)
        return;
    const wxSize view = TacticalMapSize(canvas->GetClientSize());
    if (view.x <= 0 || view.y <= 0)
        return;

    // Camera geometry from the visible viewport, not from the old map.
    spell_map->scroller.SetSurface(view.x, view.y);
    if (spell_map->RenderPrepare(&spell_map->scroller) != 0)
        return;

    struct StartPoint { int x, y; };
    // Manual placement uses authored START crosses; automatic placement
    // focuses only on companies actually deployed by this operation.
    const std::vector<MapXY>& focusTiles =
        automatic ? m_autoDeploymentFocusTiles : spell_map->start;
    std::vector<StartPoint> starts;
    starts.reserve(focusTiles.size());
    for (MapXY tile : focusTiles)
    {
        if (tile.x < 0 || tile.y < 0 ||
            tile.x >= spell_map->x_size || tile.y >= spell_map->y_size)
            continue;
        const auto [x, y] = spell_map->GetSurfPos(tile);
        starts.push_back({x + 40, y});
    }
    if (starts.empty())
        return;

    // Find a screen-sized group containing the most deployment crosses.
    // DEF order is not spatial: the first START tile can be a distant outlier.
    const int halfW = std::max(80, view.x / 2 - 55);
    const int halfH = std::max(70, view.y / 2 - 105);
    size_t best = 0;
    int bestCount = -1;
    long long bestSpread = std::numeric_limits<long long>::max();
    for (size_t i = 0; i < starts.size(); ++i)
    {
        int count = 0;
        long long spread = 0;
        for (const auto& p : starts)
        {
            const int dx = std::abs(p.x - starts[i].x);
            const int dy = std::abs(p.y - starts[i].y);
            if (dx <= halfW && dy <= halfH)
            {
                ++count;
                spread += static_cast<long long>(dx) + dy;
            }
        }
        if (count > bestCount || (count == bestCount && spread < bestSpread))
        {
            bestCount = count;
            bestSpread = spread;
            best = i;
        }
    }

    // Direct world coordinates avoid stale surf_x_origin in ScrollToTile.
    spell_map->scroller.SetPos(starts[best].x - view.x / 2,
        starts[best].y - view.y / 2);
    if (spell_map->RenderPrepare(&spell_map->scroller) != 0)
        return;
    // Clear only after a successful scroll; a not-yet-sized canvas retries
    // on its first paint, rather than losing the pending camera request.
    m_deployment_camera_pending = false;
    m_autoDeploymentCameraPending = false;
    m_autoDeploymentFocusTiles.clear();
    canvas->Refresh();
}

