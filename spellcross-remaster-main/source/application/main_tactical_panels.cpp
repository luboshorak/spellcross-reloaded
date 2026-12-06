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

void MainFrame::ToggleTacticalInfoPanel()
{
    if (spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
        !inSubForm() && !m_mission_end_flow && !m_mission_result_visible)
    {
        m_tacticalInfoVisible = !m_tacticalInfoVisible;
        m_tacticalInfoScrollOffset = 0;
    }
    // The custom menu owns the model; the frame has no native menu bar.
    if (auto* menu = spellcross_menu::Model(this))
        menu->Check(ID_TacticalInfoPanel, m_tacticalInfoVisible);
    if (canvas) canvas->Refresh(false);
}

// Draw on the existing canvas, not a child window. No focus, mouse capture,
// new game state, or gameplay commands are introduced by this overlay.
bool MainFrame::CanHealTacticalInfoUnit(MapUnit* u)
{
    return spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
        !inSubForm() && !m_deployment_active && !m_mission_end_flow &&
        !m_mission_result_visible && !m_inspectUnit && !spell_map->IsGroupMode() &&
        !spell_map->IsActiveGroupMoving() &&
        std::string(spell_map->GetTacticalInputBlockReason()) == "none" &&
        u && u == spell_map->GetSelectedUnit() && u->unit && u->unit->bonuses &&
        !u->is_enemy && !u->isDead() && !u->hide && u->isActive() &&
        !u->panic_turns && !u->paralyze_turns && !u->freeze_turns &&
        !u->isMoving() && !u->isAttacker() &&
        u->GetMaxAP() > 0 && u->HasMaxAP() && u->HasWounded();
}

// Keep the panel above the native left HUD. Its size follows UI DPI, never
// tactical map zoom. In tiny windows it simply disappears rather than covering
// the original controls.
bool MainFrame::QuickUnitPanelAvailable()
{
    return canvas && spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
        !inSubForm() && !m_deployment_active && !m_mission_end_flow &&
        !m_mission_result_visible && !m_tutorial_stage;
}

wxRect MainFrame::QuickUnitPanelRect()
{
    if (!m_quickUnitPanelVisible || !QuickUnitPanelAvailable())
        return wxRect();
    const int x = FromDIP(5), gap = FromDIP(3);
    const int w = 6 * FromDIP(46), h = 2 * FromDIP(37);
    const wxSize size = canvas->GetClientSize();
    if (size.x < w * 2 || size.y < h * 4)
        return wxRect();
    int hudTop = size.y;
    for (int px = spellcross_display::ToLogical(x);
         px <= spellcross_display::ToLogical(x + w - 1); ++px)
    {
        const int top = spellcross_display::ToDevice(spell_map->GetHUDtop(px));
        if (top > 0) hudTop = (std::min)(hudTop, top);
    }
    if (hudTop - h - gap < size.y / 3)
        return wxRect();
    return wxRect(x, hudTop - h - gap, w, h);
}

// Keep the established ten tiles in place. Scout and Heal share the
// sixth column; Heal is a command, not another selection category.
static constexpr int QuickHealTile = spellcross_tactical::QuickSelectionCount;
static wxRect QuickSelectionCell(const wxRect& panel, int index)
{
    const int cw = panel.width / 6, ch = panel.height / 2;
    if (index == spellcross_tactical::QuickScout || index == QuickHealTile)
        return wxRect(panel.x + 5*cw, panel.y + (index == QuickHealTile ? ch : 0), cw, ch);
    return wxRect(panel.x + (index % 5)*cw, panel.y + (index / 5)*ch, cw, ch);
}

// A pair of directional buttons appears only for capabilities in the group.
std::vector<MainFrame::QuickActionTile> MainFrame::QuickActionTiles()
{
    std::vector<QuickActionTile> result;
    const wxRect panel = QuickUnitPanelRect();
    if (panel.IsEmpty() || !spell_map->IsGroupMode()) return result;
    const int height = FromDIP(27), gap = FromDIP(2), width = panel.width / 2;
    int y = panel.y - gap - height;
    for (int i = 0; i < 8; i += 2)
    {
        auto [r1,t1] = spell_map->GetQuickGroupActionCounts(static_cast<SpellMap::QuickGroupAction>(i));
        auto [r2,t2] = spell_map->GetQuickGroupActionCounts(static_cast<SpellMap::QuickGroupAction>(i+1));
        if (!t1 && !t2) continue;
        if (y < canvas->GetClientSize().y / 5) break;
        result.push_back({wxRect(panel.x,y,width,height), i,r1,t1});
        result.push_back({wxRect(panel.x+width,y,width,height), i+1,r2,t2});
        y -= height;
    }
    return result;
}

bool MainFrame::QuickUnitOverlayContains(const wxPoint& point)
{
    if (QuickUnitPanelRect().Contains(point)) return true;
    for (const auto& action : QuickActionTiles())
        if (action.rect.Contains(point)) return true;
    return false;
}

void MainFrame::RunQuickAction(int action)
{
    if (action < 0 || action >= 8 || !QuickUnitPanelAvailable() || m_inspectUnit)
        return;
    spell_map->RunQuickGroupAction(static_cast<SpellMap::QuickGroupAction>(action));
    if (canvas) canvas->Refresh(false);
}

void MainFrame::HealQuickSelection()
{
    if (!QuickUnitPanelAvailable() || m_inspectUnit)
        return;
    spell_map->HealQuickSelectedUnits();
    if (canvas) canvas->Refresh(false);
}

void MainFrame::ToggleQuickUnitPanel()
{
    if (QuickUnitPanelAvailable())
        m_quickUnitPanelVisible = !m_quickUnitPanelVisible;
    if (auto* menu = spellcross_menu::Model(this))
        menu->Check(ID_QuickUnitPanel, m_quickUnitPanelVisible);
    if (canvas) canvas->Refresh(false);
}

// Use a single tactical classification for drawing/counting and selection.
// Strategic re-arm categories fall back to broad target armor classes; that
// fallback is inappropriate here (e.g. Roland and Destructor are not guns).
int MainFrame::QuickUnitCategory(MapUnit* u)
{
    if (!u || !u->unit) return spellcross_tactical::QuickOther;
    const auto* rec = u->unit;
    return spellcross_tactical::QuickCategory(rec->type_id,
        u->unit->isAir() != 0, u->unit->isActionToggleRadar() != 0);
}

// Small, original line pictograms drawn in device space. They do not depend
// on a representative unit's sprite or on which company was selected first.
static void DrawQuickUnitGlyph(wxDC& dc, int category, int x, int y, int size,
    const wxColour& colour)
{
    const auto p = [&](int px, int py) {
        return wxPoint(x + px * size / 24, y + py * size / 24);
    };
    const auto line = [&](int x1, int y1, int x2, int y2) {
        dc.DrawLine(p(x1,y1), p(x2,y2));
    };
    const auto rect = [&](int x1, int y1, int x2, int y2, bool solid = false) {
        const auto a = p(x1,y1), b = p(x2,y2);
        dc.SetBrush(solid ? wxBrush(colour) : *wxTRANSPARENT_BRUSH);
        dc.DrawRoundedRectangle(a.x, a.y, (std::max)(1,b.x-a.x),
            (std::max)(1,b.y-a.y), (std::max)(1,size/11));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
    };
    const auto circle = [&](int cx, int cy, int r, bool solid = false) {
        dc.SetBrush(solid ? wxBrush(colour) : *wxTRANSPARENT_BRUSH);
        dc.DrawCircle(p(cx,cy), (std::max)(1,r*size/24));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
    };
    const auto poly = [&](std::initializer_list<wxPoint> vertices, bool solid = false) {
        std::vector<wxPoint> points;
        for (auto v : vertices) points.push_back(p(v.x,v.y));
        dc.SetBrush(solid ? wxBrush(colour) : *wxTRANSPARENT_BRUSH);
        dc.DrawPolygon(static_cast<int>(points.size()), points.data());
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
    };
    dc.SetPen(wxPen(colour, (std::max)(1,size/13)));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    switch (category)
    {
    case 0: // helmeted infantry silhouettes
        circle(8,5,3,true); circle(17,7,2,true);
        poly({{4,10},{12,10},{14,15},{10,15},{10,22},{6,22},{6,15},{2,15}},true);
        poly({{15,11},{19,11},{22,16},{19,16},{19,21},{16,21},{16,16},{14,16}},true);
        line(1,8,14,8); break;
    case 1: // wheeled armored transporter
        poly({{2,9},{15,9},{21,13},{21,17},{2,17}});
        rect(6,5,13,9,true); line(13,6,20,6);
        circle(5,19,2,true); circle(12,19,2,true); circle(19,19,2,true); break;
    case 2: // tracked tank, low turret and long barrel
        rect(2,15,22,21); poly({{3,15},{6,12},{19,12},{22,15}},true);
        rect(7,7,16,12,true); line(15,9,23,9);
        circle(6,18,1,true); circle(12,18,1,true); circle(18,18,1,true); break;
    case 3: // self-propelled artillery, high-angle barrel
        rect(2,15,18,21); rect(6,11,13,15,true);
        poly({{9,11},{18,2},{21,5},{12,14}},true);
        line(17,2,21,6); line(5,18,15,18); break;
    case 4: // twin missile / anti-air launcher
        rect(2,17,21,22); line(9,17,12,12);
        poly({{4,12},{13,2},{16,2},{16,5},{7,15}},true);
        poly({{11,13},{20,3},{23,3},{23,6},{14,16}},true); break;
    case 5: // dish and radiated signal
        poly({{3,5},{4,11},{9,15},{15,15},{3,5}});
        line(9,15,9,20); line(4,21,15,21);
        line(8,10,16,3); circle(16,3,1,true);
        line(18,5,21,5); line(21,5,21,8); line(16,1,22,1); break;
    case 6: // swept-wing aircraft, top view
        poly({{12,1},{14,8},{22,15},{22,18},{14,14},{14,19},
            {18,22},{12,21},{6,22},{10,19},{10,14},{2,18},{2,15},{10,8}},true); break;
    case 7: // miscellaneous support
        poly({{12,2},{22,8},{22,17},{12,23},{2,17},{2,8}});
        line(12,2,12,23); line(2,8,22,17); line(22,8,2,17); break;
    case 8: // all, four distinct tiles
        rect(2,2,10,10,true); rect(14,2,22,10);
        rect(2,14,10,22); rect(14,14,22,22,true); break;
    case 9: // type, matched stacked cards
        rect(3,3,15,15); rect(9,9,22,22);
        line(12,13,19,13); line(12,17,19,17); break;
    case spellcross_tactical::QuickScout: // binoculars
        rect(4,4,9,10,true); rect(15,4,20,10,true);
        poly({{4,9},{9,9},{11,17},{11,20},{1,20},{1,17}},true);
        poly({{15,9},{20,9},{23,17},{23,20},{13,20},{13,17}},true);
        line(10,12,14,12); line(10,14,14,14);
        circle(6,19,5); circle(18,19,5); break;
    case QuickHealTile: // medical cross on a field repair/aid kit
        rect(2,6,22,22); rect(8,2,16,6);
        poly({{10,9},{14,9},{14,13},{18,13},{18,17},{14,17},
            {14,21},{10,21},{10,17},{6,17},{6,13},{10,13}},true);
        break;
    }
}

void MainFrame::DrawQuickUnitPanel(wxDC& dc)
{
    const wxRect panel = QuickUnitPanelRect();
    if (panel.IsEmpty() || !spell_data || !spell_data->units) return;
    const wxString labels[] = {
        spellcross_ui_locale::Tr("quick_units.infantry", "Inf."),
        spellcross_ui_locale::Tr("quick_units.apc", "APC"),
        spellcross_ui_locale::Tr("quick_units.tanks", "Tanks"),
        spellcross_ui_locale::Tr("quick_units.artillery", "Arty"),
        spellcross_ui_locale::Tr("quick_units.aa", "AA"),
        spellcross_ui_locale::Tr("quick_units.radar", "Radar"),
        spellcross_ui_locale::Tr("quick_units.air", "Air"),
        spellcross_ui_locale::Tr("quick_units.other", "Other"),
        spellcross_ui_locale::Tr("quick_units.all", "All"),
        spellcross_ui_locale::Tr("quick_units.same", "Type"),
        spellcross_ui_locale::Tr("quick_units.scout", "Scout"),
        spellcross_ui_locale::Tr("quick_units.heal", "Heal")
    };
    static_assert(sizeof(labels) / sizeof(labels[0]) ==
        spellcross_tactical::QuickSelectionCount + 1, "Quick panel label count");
    int counts[spellcross_tactical::QuickSelectionCount + 1] = {};
    int marked[spellcross_tactical::QuickSelectionCount + 1] = {};
    MapUnit* current = spell_map->GetSelectedUnit();
    const int same = spell_map->CanQuickSelectUnit(current) ? current->unit->type_id : -1;
    for (auto* u : spell_map->units)
    {
        if (!spell_map->CanQuickSelectUnit(u)) continue;
        const auto category = static_cast<spellcross_tactical::QuickUnitClass>(QuickUnitCategory(u));
        const bool active = spell_map->IsUnitInActiveGroup(u);
        for (int i = 0; i < spellcross_tactical::QuickSelectionCount; ++i)
        {
            if (!spellcross_tactical::QuickSelectionMatches(i, category, u->unit->type_id, same))
                continue;
            ++counts[i];
            if (active) ++marked[i];
        }
    }

    const wxFont font = GetToolBar() && GetToolBar()->GetFont().IsOk() ?
        GetToolBar()->GetFont() : spellcross_menu::MenuFont();
    dc.SetFont(font);
    dc.SetBackgroundMode(wxTRANSPARENT);
    const bool ready = !m_inspectUnit && spell_map->CanQuickSelectGroup();
    counts[QuickHealTile] = ready ? spell_map->CountQuickHealUnits() : 0;
    const wxPoint mouse = canvas->ScreenToClient(wxGetMousePosition());
    for (int i = 0; i <= QuickHealTile; ++i)
    {
        const wxRect cell = QuickSelectionCell(panel, i);
        const bool enabled = counts[i] > 0 && ready;
        const bool selected = i != QuickHealTile && counts[i] > 0 && marked[i] == counts[i];
        const bool hovered = enabled && cell.Contains(mouse);
        const wxColour background = selected ? wxColour(42, 64, 30, 218) :
            (hovered ? wxColour(39, 52, 30, 218) : wxColour(19, 27, 16, 174));
        const int inset = FromDIP(1);
        const wxRect tile(cell.x + inset, cell.y + inset,
            cell.width - 2*inset, cell.height - 2*inset);
        dc.SetPen(wxPen(selected ? wxColour(145, 180, 95, 235) :
            wxColour(105, 117, 86, hovered ? 215 : 155)));
        dc.SetBrush(wxBrush(background));
        dc.DrawRoundedRectangle(tile, FromDIP(5));

        const wxColour text = enabled ? wxColour(213, 223, 194) : wxColour(123, 136, 112);
        dc.SetTextForeground(text);
        const int labelY = tile.GetBottom() - dc.GetCharHeight() - FromDIP(1);
        wxString label = labels[i];
        while (!label.empty() && dc.GetTextExtent(label).x > tile.width - FromDIP(4))
            label.RemoveLast();
        dc.DrawText(label, tile.x + (tile.width - dc.GetTextExtent(label).x) / 2, labelY);
        const wxString number = wxString::Format("%d", counts[i]);
        dc.SetTextForeground(enabled ? wxColour(230, 207, 123) : text);
        dc.DrawText(number, tile.GetRight() - dc.GetTextExtent(number).x - FromDIP(3),
            tile.y + FromDIP(2));

        const int iconSize = (std::max)(1, (std::min)(FromDIP(19),
            (std::min)(labelY - tile.y - FromDIP(2),
                tile.width - dc.GetTextExtent(number).x - FromDIP(7))));
        const wxColour glyphColour = i == QuickHealTile && enabled
            ? wxColour(157, 213, 144) : text;
        DrawQuickUnitGlyph(dc, i, tile.x + FromDIP(4), tile.y + FromDIP(2),
            iconSize, glyphColour);
    }

    const auto actions = QuickActionTiles();
    const wxString actionLabels[] = {
        spellcross_ui_locale::Tr("quick_units.action.deploy", "Deploy"),
        spellcross_ui_locale::Tr("quick_units.action.undeploy", "Undeploy"),
        spellcross_ui_locale::Tr("quick_units.action.takeoff", "Take off"),
        spellcross_ui_locale::Tr("quick_units.action.land", "Land"),
        spellcross_ui_locale::Tr("quick_units.action.radar_on", "Radar on"),
        spellcross_ui_locale::Tr("quick_units.action.radar_off", "Radar off"),
        spellcross_ui_locale::Tr("quick_units.action.turret_up", "Turret up"),
        spellcross_ui_locale::Tr("quick_units.action.turret_down", "Turret down")
    };
    int overlayTop = panel.y;
    for (const auto& action : actions)
    {
        overlayTop = (std::min)(overlayTop, action.rect.y);
        const wxRect tile(action.rect.x + FromDIP(1), action.rect.y + FromDIP(1),
            action.rect.width - FromDIP(2), action.rect.height - FromDIP(2));
        const bool enabled = action.ready > 0 && !m_inspectUnit;
        const bool hover = enabled && tile.Contains(mouse);
        const wxColour fg = enabled ? wxColour(228, 223, 170) : wxColour(116, 128, 101);
        dc.SetPen(wxPen(hover ? wxColour(201, 188, 107, 235) : wxColour(120, 132, 87, 190)));
        dc.SetBrush(wxBrush(hover ? wxColour(50, 59, 29, 232) : wxColour(26, 34, 20, 210)));
        dc.DrawRoundedRectangle(tile, FromDIP(5));
        const int glyph = action.action < 2 ? 2 : action.action < 4 ? 6 : action.action < 6 ? 5 : 2;
        DrawQuickUnitGlyph(dc, glyph, tile.x + FromDIP(3), tile.y + FromDIP(4), FromDIP(17), fg);
        wxString label = actionLabels[action.action];
        const wxString count = wxString::Format("%d", action.ready);
        const int left = tile.x + FromDIP(22), right = tile.GetRight() - FromDIP(3);
        const int countWidth = dc.GetTextExtent(count).x;
        while (!label.empty() && dc.GetTextExtent(label).x > right - left - countWidth - FromDIP(3))
            label.RemoveLast();
        const int ty = tile.y + (tile.height - dc.GetCharHeight()) / 2;
        dc.SetTextForeground(fg);
        dc.DrawText(label, left, ty);
        dc.DrawText(count, right - countWidth, ty);
    }

    // Explain the reference without making the permanent panel any larger.
    const wxRect typeCell = QuickSelectionCell(panel, 9);
    if (typeCell.Contains(mouse))
    {
        wxString tip = same >= 0
            ? spellcross_ui_locale::Tr("quick_units.same_hint", "Same type:") + " " +
                wxString(char2wstringCP895(current->unit->name))
            : spellcross_ui_locale::Tr("quick_units.same_no_reference", "Select a unit on the map first");
        const int pad = FromDIP(5);
        const int maxWidth = (std::max)(1, canvas->GetClientSize().x - panel.x - 2*pad);
        while (!tip.empty() && dc.GetTextExtent(tip).x > maxWidth - 2*pad)
            tip.RemoveLast();
        const wxSize extent = dc.GetTextExtent(tip);
        const int w = extent.x + 2*pad, h = extent.y + 2*pad;
        const int x = (std::max)(panel.x, typeCell.GetRight() - w);
        const int y = overlayTop - h - FromDIP(3);
        if (y >= 0)
        {
            dc.SetPen(wxPen(wxColour(105, 117, 86, 220)));
            dc.SetBrush(wxBrush(wxColour(19, 27, 16, 230)));
            dc.DrawRoundedRectangle(x, y, w, h, FromDIP(4));
            dc.SetTextForeground(wxColour(213, 223, 194));
            dc.DrawText(tip, x + pad, y + pad);
        }
    }
}

bool MainFrame::HandleQuickUnitPanelClick(wxMouseEvent& event)
{
    const wxRect panel = QuickUnitPanelRect();
    for (const auto& action : QuickActionTiles())
    {
        if (!action.rect.Contains(event.GetPosition())) continue;
        if (event.LeftDown() && action.ready > 0)
            RunQuickAction(action.action);
        return true;
    }
    if (!panel.Contains(event.GetPosition()) || panel.IsEmpty()) return false;
    // Every click, including a disabled or empty category, is consumed.
    if (!event.LeftDown())
        return true;
    if (QuickSelectionCell(panel, QuickHealTile).Contains(event.GetPosition()))
    {
        HealQuickSelection();
        return true;
    }
    for (int i = 0; i < spellcross_tactical::QuickSelectionCount; ++i)
        if (QuickSelectionCell(panel, i).Contains(event.GetPosition()))
        {
            SelectQuickUnits(i, event.ShiftDown());
            break;
        }
    return true;
}

// The menu and canvas share this command, so the category, reference and
// tactical input guards cannot diverge.
void MainFrame::SelectQuickUnits(int cell, bool append)
{
    if (cell < 0 || cell >= spellcross_tactical::QuickSelectionCount || !QuickUnitPanelAvailable() ||
        m_inspectUnit || !spell_map->CanQuickSelectGroup())
        return;
    MapUnit* current = spell_map->GetSelectedUnit();
    const int same = spell_map->CanQuickSelectUnit(current) ? current->unit->type_id : -1;
    if (cell == 9 && same < 0)
        return;

    std::vector<int> ids;
    for (auto* u : spell_map->units)
    {
        if (!spell_map->CanQuickSelectUnit(u)) continue;
        if (spellcross_tactical::QuickSelectionMatches(cell,
                static_cast<spellcross_tactical::QuickUnitClass>(QuickUnitCategory(u)),
                u->unit->type_id, same))
            ids.push_back(u->id);
    }
    spell_map->SelectQuickUnitGroup(ids, append);
    if (canvas) canvas->Refresh(false);
}

void MainFrame::DrawTacticalInfoPanel(wxDC& dc)
{
    const wxSize size = canvas->GetClientSize();
    const auto tr = [](const char* key, const char* fallback) {
        return spellcross_ui_locale::Tr(key, fallback);
    };
    const int pad = FromDIP(9), gap = FromDIP(3);
    const int width = (std::min)(FromDIP(285), size.x / 2);
    const int inner = width - 2 * pad;
    if (width < FromDIP(240)) return;
    const int x = size.x - width - pad, y = pad;
    // Use the actual upper edge of the original HUD below the report.
    int hudTop = size.y;
    for (int px = spellcross_display::ToLogical(x);
         px <= spellcross_display::ToLogical(x + width - 1); ++px)
    {
        const int top = spellcross_display::ToDevice(spell_map->GetHUDtop(px));
        if (top > 0) hudTop = (std::min)(hudTop, top);
    }
    const int availableH = hudTop - y - pad;
    const wxFont font = GetToolBar() && GetToolBar()->GetFont().IsOk() ?
        GetToolBar()->GetFont() : spellcross_menu::MenuFont();
    dc.SetFont(font);
    dc.SetBackgroundMode(wxTRANSPARENT);
    const wxColour green(94, 238, 43), light(227, 243, 205);
    const wxColour label(174, 205, 145), amber(255, 211, 76);
    const wxColour hostile(255, 122, 78), blue(100, 205, 244);
    const wxColour shell(22, 29, 17), inset(8, 16, 7);
    const wxColour bevel(111, 116, 83), shadow(45, 50, 31);

    auto* preview = spell_data ? spell_data->gres.wm_map_units_list : nullptr;
    const bool hasPreview = preview && preview->x_size > 0 && preview->y_size > 0;
    const int pw = hasPreview ? preview->x_size : 144;
    const int ph = hasPreview ? preview->y_size : 77;
    // Never reduce the menu font or the card to squeeze more information
    // into a short window. Scroll the content instead, keeping the title fixed.
    const int drawW = inner - 2 * FromDIP(2);
    if (drawW <= 0) return;
    const int drawH = (std::max)(1, static_cast<int>(
        std::lround(static_cast<double>(drawW) * ph / pw)));
    const int line = dc.GetCharHeight() + FromDIP(1);
    const int headH = line + gap;
    const int metricH = line * 2 + gap;
    const int contentHeight = 2 * pad + 3 * headH + 2 * metricH +
        18 * line + 9 * gap + FromDIP(7) + drawH;
    const int height = (std::min)(contentHeight, availableH);
    if (height < 2 * pad + headH + gap + 3 * line) return;
    m_tacticalInfoScrollRect = wxRect(x, y, width, height);
    m_tacticalInfoScrollMax = (std::max)(0, contentHeight - height);
    m_tacticalInfoScrollOffset = std::clamp(m_tacticalInfoScrollOffset, 0, m_tacticalInfoScrollMax);
    const int contentTop = y + pad + headH + gap;
    const int contentBottom = y + height - pad;
    const wxRect contentClip(x + pad, contentTop, inner, contentBottom - contentTop);

    auto fill = [&](int xx, int yy, int w, int h, const wxColour& colour) {
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(colour));
        dc.DrawRectangle(xx, yy, w, h);
    };
    auto stroke = [&](int xx, int yy, int w, int h, const wxColour& colour) {
        dc.SetPen(wxPen(colour));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(xx, yy, w, h);
    };
    auto text = [&](wxString value, int xx, int yy, int maxW, const wxColour& colour) {
        if (maxW <= 0) return;
        if (dc.GetTextExtent(value).x > maxW)
        {
            while (!value.empty() && dc.GetTextExtent(value + "...").x > maxW)
                value.RemoveLast();
            value += "...";
        }
        dc.SetTextForeground(colour);
        dc.DrawText(value, xx, yy);
    };
    auto right = [&](const wxString& value, int yy, const wxColour& colour) {
        text(value, x + width - pad - dc.GetTextExtent(value).x, yy, inner, colour);
    };
    auto pair = [&](const wxString& name, const wxString& value, int yy,
                    const wxColour& colour) {
        text(name, x + pad, yy, inner - dc.GetTextExtent(value).x - gap, label);
        right(value, yy, colour);
    };
    auto section = [&](const wxString& name, int yy, const wxColour& colour) {
        fill(x + pad, yy, inner, headH, wxColour(15, 39, 9));
        // Subtle instrument grid, echoing the original unit card's green raster.
        dc.SetPen(wxPen(wxColour(29, 54, 16)));
        for (int xx = x + pad + FromDIP(12); xx < x + pad + inner; xx += FromDIP(12))
            dc.DrawLine(xx, yy, xx, yy + headH);
        stroke(x + pad, yy, inner, headH, wxColour(69, 99, 43));
        text(name, x + pad + gap, yy + gap / 2, inner - 2 * gap, colour);
    };

    fill(x, y, width, height, shell);
    stroke(x, y, width, height, bevel);
    stroke(x + 2, y + 2, width - 4, height - 4, shadow);
    stroke(x + 4, y + 4, width - 8, height - 8, wxColour(76, 87, 53));
    // Recessed metal-style corners, all part of the single fixed canvas panel.
    fill(x + 2, y + 2, FromDIP(7), FromDIP(2), bevel);
    fill(x + width - FromDIP(9), y + 2, FromDIP(7), FromDIP(2), bevel);
    fill(x + 2, y + height - FromDIP(4), FromDIP(7), FromDIP(2), bevel);
    fill(x + width - FromDIP(9), y + height - FromDIP(4), FromDIP(7), FromDIP(2), bevel);
    int yy = y + pad;
    section(tr("tactical_info.title", "TACTICAL REPORT"), yy, green);
    text("[I]", x + width - pad - FromDIP(6) - dc.GetTextExtent("[I]").x,
        yy + gap / 2, inner - FromDIP(6), light);
    yy += headH + gap;
    dc.SetClippingRegion(contentClip);
    yy -= m_tacticalInfoScrollOffset;
    const auto missionPath = std::filesystem::path(spell_map->GetTopPath());
    const wxString mission(missionPath.stem().wstring());
    wxString level = "--";
    if (m_strategicLevel && !m_strategicLevel->m_level.source_path.empty())
        level = wxString::FromUTF8(std::filesystem::path(
            m_strategicLevel->m_level.source_path).stem().string().c_str());
    pair(tr("tactical_info.level", "Level"), level, yy, light);
    yy += line;
    pair(tr("tactical_info.mission", "Mission"), mission.empty() ? wxString("--") : mission, yy, light);
    yy += line;
    int objectives = 0, objectivesDone = 0;
    SpellMapEventRec* nextObjective = nullptr;
    if (spell_map->events)
        for (auto* e : spell_map->events->GetEvents())
        {
            if (!e || !e->is_objective) continue;
            ++objectives;
            if (e->isDone()) ++objectivesDone;
            else if (!nextObjective) nextObjective = e;
        }
    pair(tr("tactical_info.objectives", "Objectives"),
        wxString::Format("%d / %d", objectivesDone, objectives), yy, green);
    yy += line;
    wxString objective = tr("tactical_info.no_objectives", "No listed objectives");
    if (nextObjective)
    {
        objective = wxString(nextObjective->label);
        objective.Replace("\n", " ");
        objective.Replace("\r", " ");
        if (objective.empty() || objective == "x" || objective == "-")
        {
            switch (nextObjective->evt_type)
            {
            case SpellMapEventRec::EVT_DESTROY_ALL: objective = tr("tactical_info.obj_destroy_all", "Destroy all enemies"); break;
            case SpellMapEventRec::EVT_DESTROY_UNIT: objective = tr("tactical_info.obj_destroy_unit", "Destroy target unit"); break;
            case SpellMapEventRec::EVT_DESTROY_OBJ: objective = tr("tactical_info.obj_destroy_object", "Destroy target object"); break;
            case SpellMapEventRec::EVT_TRANSPORT_UNIT: objective = tr("tactical_info.obj_transport", "Transport target unit"); break;
            case SpellMapEventRec::EVT_SAVE_UNIT: objective = tr("tactical_info.obj_save", "Rescue target unit"); break;
            case SpellMapEventRec::EVT_SEE_PLACE: objective = tr("tactical_info.obj_reach", "Discover target location"); break;
            default: objective = tr("tactical_info.obj_pending", "Objective pending"); break;
            }
        }
    }
    else if (objectives > 0)
        objective = tr("tactical_info.objectives_done", "All objectives complete");
    text(objective, x + pad, yy, inner, nextObjective ? amber : label);
    yy += line;
    const bool enemyPhase = spell_map->IsEnemyTurnRunning();
    const wxString phase = m_deployment_active ? tr("tactical_info.deployment", "Deployment") :
        enemyPhase ? tr("tactical_info.enemy_phase", "Other Side turn") :
        tr("tactical_info.own_phase", "Alliance turn");
    fill(x + pad, yy + line / 4, FromDIP(6), FromDIP(6), enemyPhase ? hostile : green);
    text(phase, x + pad + FromDIP(12), yy, inner - FromDIP(12), enemyPhase ? hostile : green);
    yy += line + gap;

    const int round = spell_map->GetTacticalRound();
    const int shownRound = round < 0 ? -round : round;
    const int completed = (std::max)(0, shownRound - 1) + (enemyPhase ? 1 : 0);
    const auto losses = spell_map->GetMissionLossStats();
    const int cellW = (inner - gap) / 2;
    auto metric = [&](int xx, int top, const wxString& name, int value, const wxColour& colour) {
        fill(xx, top, cellW, metricH, inset);
        stroke(xx, top, cellW, metricH, shadow);
        text(name, xx + gap, top + gap / 2, cellW - 2 * gap, label);
        wxFont number = font;
        number.SetWeight(wxFONTWEIGHT_BOLD);
        dc.SetFont(number);
        text(wxString::Format("%d", value), xx + gap, top + line,
            cellW - 2 * gap, colour);
        dc.SetFont(font);
    };
    metric(x + pad, yy, round < 0 ? tr("tactical_info.relative_round", "Round since load") :
        tr("tactical_info.round", "Round"), shownRound, amber);
    metric(x + pad + cellW + gap, yy, round < 0 ? tr("tactical_info.relative_turns", "Turns since load") :
        tr("tactical_info.completed_turns", "Completed turns"), completed, light);
    yy += metricH + gap;
    metric(x + pad, yy, tr("tactical_info.kills_short", "Enemy losses"),
        losses.enemy_light + losses.enemy_heavy + losses.enemy_air, green);
    metric(x + pad + cellW + gap, yy, tr("tactical_info.losses_short", "Own losses"),
        losses.alliance_light + losses.alliance_heavy + losses.alliance_air, hostile);
    yy += metricH + gap;

    auto ownValid = [](MapUnit* u) {
        return u && u->unit && !u->is_enemy && !u->isDead() &&
            u->isActive() && !u->hide && u->coor.IsSelected();
    };
    const bool groupMode = spell_map->IsGroupMode();
    int own = 0, ready = 0, fireReady = 0;
    int groupCount = 0, groupReady = 0, groupFire = 0, groupLight = 0, groupHeavy = 0, groupAir = 0;
    MapUnit* fallback = nullptr;
    MapUnit* groupFallback = nullptr;
    for (auto* u : spell_map->units)
    {
        if (!ownValid(u)) continue;
        if (!fallback) fallback = u;
        ++own;
        const bool member = groupMode && spell_map->IsUnitInActiveGroup(u);
        if (member)
        {
            ++groupCount;
            if (!groupFallback) groupFallback = u;
            if (u->unit->isAir()) ++groupAir;
            else if (u->unit->isArmored()) ++groupHeavy;
            else ++groupLight;
        }
        if (u->GetAP() > 0 && !u->panic_turns && !u->paralyze_turns && !u->freeze_turns)
        {
            ++ready;
            if (member) ++groupReady;
            if (u->unit->bonuses && u->GetFireCount() > 0)
            {
                ++fireReady;
                if (member) ++groupFire;
            }
        }
    }
    if (groupMode)
    {
        const wxString groupName = spell_map->IsBoxGroupMode() ?
            tr("tactical_info.group_selection", "Selected group") :
            tr("tactical_info.group", "Group") + wxString::Format(" %d", spell_map->GetActiveGroup());
        pair(groupName, wxString::Format("%d", groupCount), yy, amber);
        yy += line;
        pair(tr("tactical_info.group_types", "Light / heavy / air"),
            wxString::Format("%d / %d / %d", groupLight, groupHeavy, groupAir), yy, light);
        yy += line;
        pair(tr("tactical_info.group_ready", "Ready / can fire"),
            wxString::Format("%d / %d", groupReady, groupFire), yy, green);
        yy += line;
        own = groupCount;
        ready = groupReady;
        fireReady = groupFire;
    }
    else
    {
    pair(tr("tactical_info.friendly", "Active companies"), wxString::Format("%d", own), yy, light);
    yy += line;
    pair(tr("tactical_info.ready", "Companies with AP"),
        wxString::Format("%d / %d", ready, own), yy, green);
    yy += line;
    pair(tr("tactical_info.fire_ready", "Can fire"),
        wxString::Format("%d / %d", fireReady, own), yy, blue);
    yy += line;
    }
    fill(x + pad, yy, inner, FromDIP(7), inset);
    if (own > 0 && ready > 0)
        fill(x + pad, yy, inner * ready / own, FromDIP(7), green);
    if (own > 0 && fireReady > 0)
        fill(x + pad, yy + FromDIP(4), inner * fireReady / own, FromDIP(3), blue);
    yy += FromDIP(7) + gap;

    // Hover includes retained enemy contacts on explored terrain. The unit
    // contact flag still rejects undiscovered enemies on that terrain.
    // Never cache MapUnit pointers across paints or save/map loads.
    const wxPoint pointer = canvas->ScreenToClient(wxGetMousePosition());
    const bool overMap = !m_deployment_active && !m_boxSelecting &&
        !wxRect(x, y, width, height).Contains(pointer) &&
        canvas->GetClientRect().Contains(pointer) &&
        spellcross_display::ToLogical(pointer.y) <
            spell_map->GetHUDtop(spellcross_display::ToLogical(pointer.x));
    MapXY tile;
    int tileIndex = -1;
    bool visible = false;
    if (overMap)
    {
        tile = spell_map->GetSelection();
        tileIndex = spell_map->ConvXY(tile);
        if (tileIndex >= 0 && spell_map->unit_view)
        {
            auto* view = spell_map->unit_view;
            view->ResultLock(true);
            visible = static_cast<size_t>(tileIndex) < view->view.size() &&
                view->view[tileIndex] >= 1;
            view->ResultLock(false);
        }
    }
    MapUnit* hovered = visible ? spell_map->GetCursorUnit() : nullptr;
    if (hovered && (!hovered->unit || hovered->hide || hovered->isDead() ||
        (hovered->is_enemy && hovered->is_visible != 2)))
        hovered = nullptr;
    MapUnit* selected = spell_map->GetSelectedUnit();
    if (!ownValid(selected) || (groupMode && !spell_map->IsUnitInActiveGroup(selected)))
        selected = groupMode ? groupFallback : fallback;
    MapUnit* u = hovered ? hovered : selected;
    const wxColour side = u && u->is_enemy ? hostile : green;
    section(hovered && hovered != selected ?
        (hovered->is_enemy ? tr("tactical_info.contact_enemy", "ENEMY CONTACT") :
         tr("tactical_info.contact_ally", "ALLIED CONTACT")) :
        tr("tactical_info.selected", "SELECTED COMPANY"), yy, side);
    yy += headH + gap;
    const int cardX = x + (width - drawW) / 2;
    fill(cardX, yy, drawW, drawH, inset);
    stroke(cardX, yy, drawW, drawH, bevel);
    if (u && hasPreview && spell_data->font && u->unit->icon_glyph &&
        u->unit->bonuses && u->unit->cnt > 0 && u->GetMaxAP() > 0)
    {
        std::vector<uint8_t> indexed(static_cast<size_t>(pw) * ph, 0);
        u->RenderPreview(indexed.data(), indexed.data() + indexed.size(), pw, false);
        wxImage image(pw, ph, false);
        if (image.IsOk())
        {
            unsigned char* rgb = image.GetData();
            for (size_t i = 0; i < indexed.size(); ++i)
            {
                const auto& c = spell_map->pal[indexed[i]];
                rgb[i * 3] = c[0]; rgb[i * 3 + 1] = c[1]; rgb[i * 3 + 2] = c[2];
            }
            dc.DrawBitmap(wxBitmap(image.Scale(drawW, drawH, wxIMAGE_QUALITY_NEAREST)),
                cardX, yy, false);

            // The original artwork is scaled, but every glyph is drawn at
            // the exact menu font size, regardless of card or viewport size.
            const auto sx = [&](int v) { return cardX + static_cast<int>(
                std::lround(static_cast<double>(v) * drawW / pw)); };
            const auto sy = [&](int v) { return yy + static_cast<int>(
                std::lround(static_cast<double>(v) * drawH / ph)); };
            auto cardText = [&](wxString value, int left, int top, int right,
                                int bottom, const wxColour& colour, bool centered) {
                const int xx = sx(left), ty = sy(top);
                const int w = sx(right) - xx, h = sy(bottom) - ty;
                if (w <= 0 || h <= 0) return;
                dc.SetFont(font);
                // Only a long company name may be abbreviated; never
                // truncate numeric values or shrink their glyphs.
                if (centered && dc.GetTextExtent(value).x > w)
                {
                    while (!value.empty() && dc.GetTextExtent(value + "...").x > w)
                        value.RemoveLast();
                    value += "...";
                }
                const wxSize extent = dc.GetTextExtent(value);
                const int tx = centered ? xx + (w - extent.x) / 2 : xx;
                const int textY = ty + (h - extent.y) / 2;
                dc.SetTextForeground(wxColour(0, 0, 0));
                dc.DrawText(value, tx + 1, textY + 1);
                dc.SetTextForeground(colour);
                dc.DrawText(value, tx, textY);
            };
            const wxString name(char2wstringCP895(
                u->name.empty() ? u->unit->name : u->name.c_str()));
            cardText(name, 4, 3, pw - 4, 19, u->is_enemy ? hostile : green, true);
            cardText(wxString::Format("%02.0f", u->morale), 6, 49, 28, 65, amber, false);
            cardText(wxString::Format("%02d", u->GetAP()), 30, 49, 52, 65, blue, false);
            cardText(wxString::Format("%02d", u->wounded), 60, 22, 82, 36, amber, false);
            cardText(wxString::Format("%02d", u->man), 60, 36, 82, 50,
                u->is_enemy ? hostile : green, false);
            cardText(wxString::Format("%02d", u->unit->cnt), 60, 50, 82, 65, light, false);
        }
    }
    else
        text(u ? wxString(char2wstringCP895(u->name.empty() ? u->unit->name : u->name.c_str())) :
            tr("tactical_info.no_company", "No company selected"),
            cardX + gap, yy + gap, drawW - 2 * gap, label);
    yy += drawH + gap;

    if (u)
    {
        const wxString type = u->unit->isAir() ? tr("tactical_info.air", "Air") :
            u->unit->isArmored() ? tr("tactical_info.heavy", "Heavy") :
            tr("tactical_info.light", "Light");
        pair(type + " / " + tr("tactical_info.unit_level", "Rank"),
            wxString::Format("%d", u->experience_level), yy, light);
        const auto hp = spellcross_health::GetBars(u->unit->cnt, u->man, u->wounded,
            u->damage_remainder, 100);
        wxString health = wxString::Format("%d%%", hp.active);
        if (!u->unit->isSingleMan())
            health += wxString::Format(" (%d/%d)", u->man, u->unit->cnt);
        pair(tr("tactical_info.health", "Health"), health, yy + line, hp.active < 50 ? hostile : green);
        pair(tr("tactical_info.morale", "Morale") + " / " + tr("tactical_info.dig", "Dig-in"),
            wxString::Format("%d%% / %d", static_cast<int>(u->morale), u->dig_level), yy + 2 * line, light);
        const bool validStats = u->unit->bonuses != nullptr;
        const int stepAP = u->GetWalkAP();
        const int maxSteps = validStats && stepAP > 0 ? (std::max)(0, u->GetMaxAP()) / stepAP : 0;
        const int nowSteps = stepAP > 0 && !u->panic_turns && !u->paralyze_turns && !u->freeze_turns ?
            (std::max)(0, u->GetAP()) / stepAP : 0;
        pair(tr("tactical_info.move_steps", "Move (base steps)"),
            wxString::Format("%d / %d", nowSteps, maxSteps), yy + 3 * line, blue);
        pair(tr("tactical_info.attack_types", "Attack L / H / A"),
            validStats ? wxString::Format("%d / %d / %d",
                u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                u->GetAttack(MapUnit::TARGET_TYPE::AIR)) : wxString("--"), yy + 4 * line, amber);
        pair(tr("tactical_info.range", "Weapon range"),
            wxString::Format("%d", u->GetFireRange()), yy + 5 * line, light);
        wxString status;
        auto append = [&](const wxString& v) { if (!status.empty()) status += " / "; status += v; };
        if (u->is_commander) append(tr("tactical_info.commander", "Commander"));
        if (!u->is_enemy && (u->spec_type == MapUnitType::VoluntUnit ||
            u->spec_type == MapUnitType::MissionUnit))
            append(tr("tactical_info.temporary", "Temporary"));
        if (u->panic_turns) append(tr("tactical_info.panic", "Panic"));
        if (u->paralyze_turns) append(tr("tactical_info.paralyzed", "Paralyzed"));
        if (u->freeze_turns) append(tr("tactical_info.frozen", "Frozen"));
        if (u->HasWounded()) append(tr("tactical_info.wounded", "Wounded"));
        text(status.empty() ? tr("tactical_info.normal", "No special status") : status,
            x + pad, yy + 6 * line, inner, status.empty() ? label : amber);
        // The panel never heals a hovered enemy or a fallback company.
        if (!u->is_enemy && u->HasWounded())
        {
            const bool canHeal = CanHealTacticalInfoUnit(u);
            const int buttonY = yy + 7 * line;
            m_tacticalInfoHealRect = wxRect(x + pad, buttonY, inner, line);
            m_tacticalInfoHealRect.Intersect(contentClip);
            m_tacticalInfoHealUnitId = canHeal && !m_tacticalInfoHealRect.IsEmpty() ? u->id : -1;
            fill(x + pad, buttonY, inner, line, canHeal ? wxColour(25, 61, 12) : inset);
            stroke(x + pad, buttonY, inner, line, canHeal ? green : shadow);
            const wxString caption = canHeal ? tr("tactical_info.heal", "Heal / repair (all AP)") :
                tr("tactical_info.heal_unavailable", "Heal: select unit with full AP");
            text(caption, x + pad + gap, buttonY, inner - 2 * gap, canHeal ? green : label);
        }
    }
    else
        text(tr("tactical_info.hint", "Point at a visible company"),
            x + pad, yy, inner, label);
    yy += 8 * line + gap;

    section(tr("tactical_info.terrain", "TERRAIN"), yy, green);
    yy += headH + gap;
    if (visible && tileIndex >= 0 && static_cast<size_t>(tileIndex) < spell_map->tiles.size())
    {
        const auto& ground = spell_map->tiles[tileIndex];
        const int flags = ground.L1 ? ground.L1->GetFlags() : 0;
        const wxString terrain = ground.flags == 0x90 ? tr("tactical_info.forest", "Forest") :
            ground.flags == 0x70 ? tr("tactical_info.bridge", "Bridge") :
            ground.flags != 0 ? tr("tactical_info.obstacle", "Obstacle") :
            (flags & Sprite::IS_DIRT_ROAD) ? tr("tactical_info.dirt_road", "Dirt road") :
            (flags & Sprite::IS_ROAD) ? tr("tactical_info.road", "Road") :
            tr("tactical_info.open_ground", "Open ground");
        text(terrain, x + pad, yy, inner, light);
        right(wxString::Format("%d / %d", tile.x, tile.y), yy, label);
        pair(tr("tactical_info.elevation", "Elevation"),
            wxString::Format("%d", ground.elev), yy + line, light);
    }
    else
        text(tr("tactical_info.no_terrain", "No visible terrain"),
            x + pad, yy, inner, label);
    dc.DestroyClippingRegion();
    if (m_tacticalInfoScrollMax > 0)
    {
        const int trackW = FromDIP(3);
        const int trackX = x + width - FromDIP(6);
        const int trackH = contentClip.height;
        const int thumbH = (std::min)(trackH, (std::max)(FromDIP(18),
            trackH * trackH / (trackH + m_tacticalInfoScrollMax)));
        const int thumbY = contentTop + (trackH - thumbH) *
            m_tacticalInfoScrollOffset / m_tacticalInfoScrollMax;
        fill(trackX, contentTop, trackW, trackH, inset);
        fill(trackX, thumbY, trackW, thumbH, green);
    }
}

