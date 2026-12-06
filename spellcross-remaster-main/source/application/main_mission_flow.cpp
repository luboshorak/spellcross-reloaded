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

#include "main_mission_internal.h"

using spellcross_main_detail::FindSpellDataFile;
using spellcross_main_detail::FindLevelDefContainingMission;
using spellcross_main_detail::StrategicContextMatchesLoadedMission;

namespace
{
    static wxBitmap MakeSpellTextBitmap(SpellFont* font, const wxString& text,
        const wxColour& fg, int boxWidth, bool centered)
    {
        if (!font || text.empty() || boxWidth <= 0)
            return wxBitmap();
        const int h = std::max(1, font->GetHeight()) + 4;
        std::vector<uint8_t> mask(static_cast<size_t>(boxWidth) * static_cast<size_t>(h), 0);
        std::string encoded = wstring2stringCP895(text.ToStdWstring());
        const int tw = font->GetTextWidth(encoded);
        const int x = centered ? std::max(0, (boxWidth - tw) / 2) : 0;
        font->Render(mask.data(), mask.data() + mask.size(), boxWidth, x, 1,
            text.ToStdWstring(), 2, 1, SpellFont::RIGHT_DOWN, SpellFont::LEFT);

        wxImage img(boxWidth, h, true);
        img.InitAlpha();
        unsigned char* rgb = img.GetData();
        unsigned char* alpha = img.GetAlpha();
        if (!rgb || !alpha)
            return wxBitmap();
        for (size_t i = 0; i < mask.size(); ++i)
        {
            if (mask[i] == 0)
            {
                alpha[i] = 0;
                continue;
            }
            alpha[i] = 255;
            if (mask[i] == 1)
            {
                rgb[i * 3 + 0] = 0; rgb[i * 3 + 1] = 0; rgb[i * 3 + 2] = 0;
            }
            else
            {
                rgb[i * 3 + 0] = fg.Red();
                rgb[i * 3 + 1] = fg.Green();
                rgb[i * 3 + 2] = fg.Blue();
            }
        }
        return wxBitmap(img);
    }

    static wxBitmap ScaleNearest(const wxBitmap& bmp, double scale)
    {
        if (!bmp.IsOk() || scale <= 0.0 || std::abs(scale - 1.0) < 0.001)
            return bmp;
        wxImage img = bmp.ConvertToImage();
        return wxBitmap(img.Scale(std::max(1, (int)std::lround(img.GetWidth() * scale)),
            std::max(1, (int)std::lround(img.GetHeight() * scale)), wxIMAGE_QUALITY_NEAREST));
    }

}

namespace spellcross_main_detail
{
// Tactical DEF names may carry an A/B/C mission-stage suffix while the loaded
// battlefield itself is Mxx_yy.DTA.  Reduce both forms to the same mission
// family before deciding whether a hidden strategic frame belongs to the
// battle that is currently running.
std::string MissionFamilyToken(const std::string& raw)
{
    namespace fs = std::filesystem;
    std::string token = fs::path(raw).stem().string();
    for (char& c : token)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    // A DOS-generated R0502.MIS defence/recapture uses the original
    // M05_02.DTA terrain. Consider them the same battle when restoring the
    // strategic context from a tactical save or completing the mission.
    if (token.size() == 5 && token[0] == 'R' &&
        std::all_of(token.begin() + 1, token.end(),
            [](unsigned char c) { return std::isdigit(c) != 0; }))
        token = "M" + token.substr(1, 2) + "_" + token.substr(3, 2);

    // Original campaign mission families are MNN_NN with an optional stage
    // letter (M05_06A/M05_06B).  The DTA is simply M05_06.
    if (token.size() == 7 && token[0] == 'M' &&
        std::isdigit(static_cast<unsigned char>(token[1])) &&
        std::isdigit(static_cast<unsigned char>(token[2])) &&
        token[3] == '_' &&
        std::isdigit(static_cast<unsigned char>(token[4])) &&
        std::isdigit(static_cast<unsigned char>(token[5])) &&
        std::isalpha(static_cast<unsigned char>(token[6])))
    {
        token.pop_back();
    }
    return token;
}

bool StrategicContextMatchesLoadedMission(const StrategicLevelFrame* strategic,
    SpellMap* map)
{
    if (!strategic || !map || !map->IsLoaded() || !strategic->m_pendingMission.valid)
        return false;

    const std::string pending = MissionFamilyToken(strategic->m_pendingMission.mission_token);
    const std::string loaded = MissionFamilyToken(
        std::filesystem::path(map->map_path).stem().string());
    return !pending.empty() && !loaded.empty() && pending == loaded;
}

}

static bool g_cutscene_handled = false;

static bool IsIntroEscapeMission(const SpellMap* map)
{
    if (!map) return false;
    std::wstring stem = std::filesystem::path(map->map_path).stem().wstring();
    for (auto& ch : stem) ch = (wchar_t)towupper(ch);
    return stem == L"M01_01" || stem == L"M01_01A" || stem == L"LEVEL_01" ||
        stem == L"LEVEL1_1" || stem == L"LEVEL_01_01";
}


void MainFrame::ShowMissionResultOverlay()
{
    m_mission_result_pending_show = false;
    m_mission_result_stats = spell_map ? spell_map->GetMissionLossStats() : SpellMap::MissionLossStats{};
    m_mission_result_visible = true;
    if (spell_data && spell_data->gres.cur_pointer && spell_data->gres.cur_pointer->IsOk())
        SetCursor(*spell_data->gres.cur_pointer);
    else
        SetCursor(*wxSTANDARD_CURSOR);
    m_mission_result_stage = MissionResultStage::Debrief;
    m_mission_debrief_scroll_line = 0;
    m_mission_debrief_dragging = false;
    m_mission_debrief_lines.clear();
    if (m_mission_end_req.text && spell_data && spell_data->font)
    {
        const auto chunks = m_mission_end_req.text->WordWrap(
            spell_data->font, spellcross_mission_debrief::TextWidth);
        for (const auto& line : chunks)
            m_mission_debrief_lines.emplace_back(line.text);
    }
    if (m_mission_debrief_lines.empty())
        m_mission_debrief_lines.push_back(m_mission_end_req.success
            ? spellcross_ui_locale::Tr("result.debrief_success", "Mission accomplished.")
            : spellcross_ui_locale::Tr("result.debrief_failed", "Mission failed."));
    // Two timer ticks are enough to get past the input event that triggered the
    // final objective/death.  This makes the result page a real modal step
    // instead of allowing a click-through straight into Strategic Level.
    m_mission_result_input_guard = 2;

    // Mission-end presentation is deliberately drawn directly into the tactical
    // canvas.  Do not use FormMsgBox here: creating a child window from the same
    // mouse event that completes a mission can immediately close that child and
    // advance the flow before it is ever painted (the bug seen in v20-v22).
    if (canvas)
    {
        canvas->SetFocus();
        canvas->Refresh();
        canvas->Update();
    }
}

void MainFrame::DismissMissionResultOverlay()
{
    if (!m_mission_result_visible || m_mission_result_input_guard > 0)
        return;

    if (m_mission_result_stage == MissionResultStage::Debrief)
    {
        // The campaign-opening Escape mission goes from the debrief directly to
        // Alexander's video, matching the DOS flow.  Normal campaign missions
        // show the losses table as a second page.
        if (IsIntroEscapeMission(spell_map) && !m_strategicLevel)
        {
            m_mission_result_visible = false;
            m_mission_result_stage = MissionResultStage::None;
            if (canvas) canvas->Refresh();
            StartMissionEndFlow();
            return;
        }

        m_mission_result_stage = MissionResultStage::Statistics;
        m_mission_debrief_dragging = false;
        m_mission_result_input_guard = 2;
        if (canvas)
        {
            canvas->Refresh();
            canvas->Update();
        }
        return;
    }

    m_mission_result_visible = false;
    m_mission_result_stage = MissionResultStage::None;
    if (canvas) canvas->Refresh();
    StartMissionEndFlow();
}

void MainFrame::DrawMissionResultOverlay(wxDC& dc)
{
    if (!m_mission_result_visible || !spell_data || !spell_data->font || !canvas)
        return;

    SpellGraphicItem* titleItem = spell_data->gres.GetResource(
        m_mission_end_req.success ? "M_ACCOMP" : "M_FAILED");

    const wxSize cs = canvas->GetClientSize();
    const double scale = std::min(cs.GetWidth() / 640.0, cs.GetHeight() / 480.0);
    if (scale <= 0.0) return;
    const int ox = (cs.GetWidth() - (int)std::lround(640.0 * scale)) / 2;
    const int oy = (cs.GetHeight() - (int)std::lround(480.0 * scale)) / 2;
    auto X = [&](int v) { return ox + (int)std::lround(v * scale); };
    auto Y = [&](int v) { return oy + (int)std::lround(v * scale); };

    const wxColour text(218, 222, 211);

    // The original FS filename is M_ACCOMP.LZ/M_FAILED.LZ, but AddRaw stores
    // these as extensionless resources.  Draw the original asset whenever it
    // is available.  If an installation is genuinely missing it, keep the
    // result page visible with a text heading instead of creating an invisible
    // modal screen.
    bool titleDrawn = false;
    if (titleItem)
    {
        std::unique_ptr<wxBitmap> titleNative(titleItem->Render(true));
        if (titleNative && titleNative->IsOk())
        {
            wxBitmap title = ScaleNearest(*titleNative, scale);
            dc.DrawBitmap(title, X(150), Y(10), true);
            titleDrawn = true;
        }
    }

    auto drawText = [&](const wxString& str, int x, int y, int w, bool centered)
    {
        wxBitmap b = MakeSpellTextBitmap(spell_data->font, str, text, w, centered);
        if (!b.IsOk()) return;
        b = ScaleNearest(b, scale);
        dc.DrawBitmap(b, X(x), Y(y), true);
    };

    if (!titleDrawn)
    {
        wxLogWarning("Mission result title resource is missing; using text fallback.");
        drawText(m_mission_end_req.success ? spellcross_ui_locale::Tr("result.accomplished", "MISSION ACCOMPLISHED") : spellcross_ui_locale::Tr("result.failed", "MISSION FAILED"),
            150, 35, 340, true);
    }

    if (m_mission_result_stage == MissionResultStage::Debrief)
    {
        // Render the debrief in the same original battlefield message-frame
        // graphics used by Spellcross (RAM2ROH/RAM2HORZ/RAM2VERT).  Keeping it
        // inside the canvas makes this page deterministic after save/load and
        // prevents the old child-window click-through race.
        // Stay inside the 640x480 tactical viewport. The old panelH was
        // 32 + ALL wrapped lines * lineH, making the level-09 narration
        // overlap the HUD and continue beyond the visible screen (#178).
        const int lineH = (std::max)(1, spell_data->font->GetHeight()) + 1;
        const auto layout = spellcross_mission_debrief::Compute(
            lineH, static_cast<int>(m_mission_debrief_lines.size()));
        const int panelW = layout.panel_width;
        const int panelH = layout.panel_height;
        const int panelX = layout.panel_x;
        const int panelY = layout.panel_y;
        const int innerW = layout.text_width;
        const int firstLine = spellcross_mission_debrief::ClampScroll(
            m_mission_debrief_scroll_line, layout);

        // Recreate the original message-box background from the already
        // rendered battlefield and run it through the same dark palette filter
        // as FormMsgBox.  This keeps the terrain visible underneath instead of
        // replacing it with an opaque green rectangle.
        const int bgX = X(panelX);
        const int bgY = Y(panelY);
        const int bgW = std::max(1, (int)std::lround(panelW * scale));
        const int bgH = std::max(1, (int)std::lround(panelH * scale));
        if (spell_map && spell_map->terrain && bgW > 0 && bgH > 0)
        {
            std::vector<uint8_t> bg(static_cast<size_t>(bgW) * static_cast<size_t>(bgH));
            spell_map->GetRender(bg.data(), bgW, bgH, bgX, bgY);
            for (uint8_t& px : bg)
                px = spell_map->terrain->filter.darkpal[px];

            uint8_t* pal = reinterpret_cast<uint8_t*>(spell_map->terrain->pal);
            wxBitmap darkBg(bgW, bgH, 24);
            wxNativePixelData pdata(darkBg);
            wxNativePixelData::Iterator it(pdata);
            size_t src = 0;
            for (int y = 0; y < bgH; ++y)
            {
                uint8_t* scan = it.m_ptr;
                for (int x = 0; x < bgW; ++x, ++src)
                {
                    const uint8_t idx = bg[src];
                    *scan++ = pal[idx * 3 + 2];
                    *scan++ = pal[idx * 3 + 1];
                    *scan++ = pal[idx * 3 + 0];
                }
                it.OffsetY(pdata, 1);
            }
            dc.DrawBitmap(darkBg, bgX, bgY, false);
        }

        // Compose only the metallic frame and text at native 640x480 size,
        // then scale that finished overlay as one bitmap.  A colour key keeps
        // the centre transparent so the darkened battlefield remains visible.
        const wxColour maskColour(255, 0, 255);
        wxBitmap panel(panelW, panelH, 24);
        wxMemoryDC mem;
        mem.SelectObject(panel);
        mem.SetBackground(wxBrush(maskColour));
        mem.Clear();

        auto drawNativePanel = [&](SpellGraphicItem* item, int x, int y)
        {
            if (!item) return;
            std::unique_ptr<wxBitmap> native(item->Render(true));
            if (!native || !native->IsOk()) return;
            mem.DrawBitmap(*native, x, y, true);
        };

        auto* corn = spell_data->gres.wm_frame_corner;
        auto* horz = spell_data->gres.wm_frame_horz;
        auto* vert = spell_data->gres.wm_frame_vert;
        if (corn && horz && vert)
        {
            const int cw = std::max(1, corn->x_size);
            const int ch = std::max(1, corn->y_size);
            for (int x = cw; x < panelW - cw; x += std::max(1, horz->x_size))
            {
                drawNativePanel(horz, x, 0);
                drawNativePanel(horz, x, panelH - horz->y_size);
            }
            for (int y = ch; y < panelH - ch; y += std::max(1, vert->y_size))
            {
                drawNativePanel(vert, 0, y);
                drawNativePanel(vert, panelW - cw, y);
            }
            drawNativePanel(corn, 0, 0);
            drawNativePanel(corn, panelW - cw, 0);
            drawNativePanel(corn, 0, panelH - ch);
            drawNativePanel(corn, panelW - cw, panelH - ch);
        }

        // Draw only the visible page, never off-canvas rows; all original
        // text stays in m_mission_debrief_lines for wheel/keyboard scrolling.
        for (int i = 0; i < layout.visible_lines; ++i)
        {
            const wxString& line = m_mission_debrief_lines[firstLine + i];
            if (line.empty()) continue; // preserve authored paragraph breaks
            wxBitmap lineBmp = MakeSpellTextBitmap(
                spell_data->font, line, text, innerW, true);
            if (lineBmp.IsOk())
                mem.DrawBitmap(lineBmp, spellcross_mission_debrief::TextX,
                    spellcross_mission_debrief::TextY + i * lineH, true);
        }

        if (layout.max_scroll_line > 0)
        {
            // An unobtrusive scrollbar inside the right frame margin.
            // Clicking the track jumps to that section; dragging the mouse
            // wheel / using PgUp/PgDn, arrows, Home/End also scrolls.
            const int trackH = layout.ScrollbarHeight();
            const int barX = spellcross_mission_debrief::ScrollbarX;
            const int barY = spellcross_mission_debrief::ScrollbarY;
            const int thumbH = (std::min)(trackH, (std::max)(12,
                trackH * layout.visible_lines / layout.total_lines));
            const int thumbY = barY + (trackH - thumbH) *
                firstLine / layout.max_scroll_line;
            mem.SetPen(wxPen(wxColour(96, 104, 91)));
            mem.SetBrush(wxBrush(wxColour(20, 29, 21)));
            mem.DrawRectangle(barX, barY, 8, trackH);
            mem.SetPen(wxPen(wxColour(190, 193, 174)));
            mem.SetBrush(wxBrush(wxColour(141, 151, 133)));
            mem.DrawRectangle(barX + 1, thumbY, 6, thumbH);

            wxBitmap indicator = MakeSpellTextBitmap(spell_data->font,
                wxString::Format("%d/%d", firstLine + 1, layout.total_lines),
                text, 94, true);
            if (indicator.IsOk())
                mem.DrawBitmap(indicator, (panelW - 94) / 2,
                    panelH - spellcross_mission_debrief::FooterHeight + 4, true);
        }
        mem.SelectObject(wxNullBitmap);
        panel.SetMask(new wxMask(panel, maskColour));

        panel = ScaleNearest(panel, scale);
        dc.DrawBitmap(panel, X(panelX), Y(panelY), true);
        return;
    }

    SpellGraphicItem* statItem = spell_data->gres.GetResource("WM_STAT");
    bool statDrawn = false;
    if (statItem)
    {
        std::unique_ptr<wxBitmap> statNative(statItem->Render(true));
        if (statNative && statNative->IsOk())
        {
            wxBitmap stats = ScaleNearest(*statNative, scale);
            dc.DrawBitmap(stats, X(116), Y(103), true);
            statDrawn = true;
        }
    }
    if (!statDrawn)
    {
        wxLogWarning("Mission result statistics resource WM_STAT is missing; using visible fallback panel.");
        dc.SetPen(wxPen(wxColour(135, 135, 135)));
        dc.SetBrush(wxBrush(wxColour(12, 18, 12)));
        dc.DrawRectangle(X(116), Y(103),
            (int)std::lround(408 * scale), (int)std::lround(175 * scale));
    }

    // WM_STAT.LZ native grid: x=116..523, y=103..277 in 640x480 space.
    drawText(spellcross_ui_locale::Tr("result.alliance_losses", "Alliance - losses"), 116 + 113, 103 + 25, 132, true);
    drawText(spellcross_ui_locale::Tr("result.enemy_losses", "Dark Side - losses"), 116 + 246, 103 + 25, 144, true);

    const wxString labels[4] = { spellcross_ui_locale::Tr("result.light", "Light units"), spellcross_ui_locale::Tr("result.heavy", "Heavy units"), spellcross_ui_locale::Tr("result.air", "Air units"), spellcross_ui_locale::Tr("result.commanders", "Commanders") };
    const int alliance[4] = { m_mission_result_stats.alliance_light, m_mission_result_stats.alliance_heavy,
        m_mission_result_stats.alliance_air, m_mission_result_stats.alliance_commanders };
    const int enemy[4] = { m_mission_result_stats.enemy_light, m_mission_result_stats.enemy_heavy,
        m_mission_result_stats.enemy_air, m_mission_result_stats.enemy_commanders };
    const int rowY[4] = { 53, 79, 106, 133 };
    for (int i = 0; i < 4; ++i)
    {
        drawText(labels[i], 116 + 18, 103 + rowY[i], 90, false);
        drawText(wxString::Format("%d", alliance[i]), 116 + 113, 103 + rowY[i], 132, true);
        drawText(wxString::Format("%d", enemy[i]), 116 + 246, 103 + rowY[i], 144, true);
    }
}

void MainFrame::StartMissionEndFlow()
{
    // 1) Pokud je video, přehraj ho a až pak pokračuj
    if (!m_mission_end_req.movie_path.empty())
    {

        // přehraj cutscénu
        bool video_ok = false;
        if (!FindWindowById(ID_VIDEO_BOX_WIN))
        {
            try
            {
                form_video_box = new FormVideoBox(
                    canvas,
                    ID_VIDEO_BOX_WIN,
                    spell_data,
                    std::string(m_mission_end_req.movie_path.begin(), m_mission_end_req.movie_path.end()),
                    2
                );
                video_ok = true;
            }
            catch (const std::exception& ex)
            {
                wxLogMessage("StartMissionEndFlow: video failed: %s", ex.what());
                form_video_box = nullptr;
            }
        }

        if (video_ok)
        {
            g_cutscene_handled = false;
            canvas->Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnCutsceneClosed, this, ID_VIDEO_BOX_WIN);
            return;
        }

        // Video failed to load – fall through to strategic level
    }

    // 2) Bez videa – rovnou přejdi na strategickou
    OpenStrategicAndLoadNext();
}

void MainFrame::PlayCutsceneFromStrategic(const std::string& video_entry_name)
{
    if (video_entry_name.empty() || !spell_data)
        return;

    // Mission endings, chapter outros and the next chapter's intros may all
    // request movies in the same call stack. Creating a new FormVideoBox here
    // used to destroy the previous one and then show the strategic wxFrame
    // ABOVE the canvas-hosted movie (audio-only symptom reported in #53).
    m_strategicCutsceneQueue.push_back(video_entry_name);
    if (!m_strategicCutscenePlaying && !m_strategicCutsceneScheduled)
    {
        m_strategicCutsceneScheduled = true;
        CallAfter([this]() {
            m_strategicCutsceneScheduled = false;
            PlayNextStrategicCutscene();
        });
    }
}

bool MainFrame::HasPendingStrategicCutscenes() const
{
    return m_strategicCutscenePlaying || m_strategicCutsceneScheduled ||
        !m_strategicCutsceneQueue.empty() || m_campaignCompletionPending || m_missionStartAfterCutscenes;
}

void MainFrame::StartTacticalGameAfterStrategicCutscenes()
{
    if (HasPendingStrategicCutscenes())
    {
        m_missionStartAfterCutscenes = true;
        return;
    }
    StartTacticalGame();
    ShowTacticalWindow();
}

void MainFrame::CompleteCampaignAfterCutscenes()
{
    if (m_campaignCompletionPending)
        return;

    // #181: final LEVEL_10 completion is a different destination from an
    // ordinary chapter. Keep the parent strategic frame alive until every
    // original cutscene has finished; do not reopen its exhausted territory map.
    m_campaignDefeatPending = false;
    m_campaignCompletionPending = true;
    const bool czech = spell_data && spell_data->GetTextLanguage() == SpellLang::CZE;
    for (const char* clip : spellcross_menu_video::Victory(czech))
        PlayCutsceneFromStrategic(clip);
    if (!m_strategicCutscenePlaying && !m_strategicCutsceneScheduled)
    {
        m_strategicCutsceneScheduled = true;
        CallAfter([this]() {
            m_strategicCutsceneScheduled = false;
            PlayNextStrategicCutscene();
        });
    }
}

void MainFrame::FailCampaignAfterCutscenes()
{
    if (m_campaignCompletionPending)
        return;
    m_campaignDefeatPending = true;
    m_campaignCompletionPending = true;
    PlayCutsceneFromStrategic(spellcross_menu_video::Defeat());
}

void MainFrame::PlayNextStrategicCutscene()
{
    if (m_strategicCutscenePlaying)
        return;

    while (!m_strategicCutsceneQueue.empty())
    {
        const std::string entry = m_strategicCutsceneQueue.front();
        m_strategicCutsceneQueue.erase(m_strategicCutsceneQueue.begin());

        // FormVideoBox is a child of this frame's canvas. It cannot be visible
        // above a separate top-level strategic window, so temporarily show the
        // canvas and hide strategic UI for the WHOLE cutscene queue.
        if (m_strategicLevel)
            m_strategicLevel->Hide();
        ShowTacticalWindow();

        try
        {
            form_video_box = new FormVideoBox(canvas, ID_VIDEO_BOX_WIN,
                spell_data, entry, 2);
            m_strategicCutscenePlaying = true;
            canvas->Bind(wxEVT_CLOSE_WINDOW,
                &MainFrame::OnStrategicCutsceneClosed, this, ID_VIDEO_BOX_WIN);
            return;
        }
        catch (const std::exception& ex)
        {
            form_video_box = nullptr;
            wxLogWarning("[VIDEO] Skipped strategic cutscene %s: %s",
                entry.c_str(), ex.what());
            // Continue with the following queued clip rather than abandoning
            // the transition with both gameplay windows hidden.
        }
    }

    // The final chapter has no LEVEL_11.DEF. Once its entire ordered outro
    // queue has completed, show congratulations and return to the MAIN menu,
    // never the inert LEVEL_10 strategic territory map (#181).
    if (m_campaignCompletionPending)
    {
        const bool defeated = m_campaignDefeatPending;
        m_campaignDefeatPending = false;
        m_campaignCompletionPending = false;
        HideTacticalWindow();

        if (m_strategicLevel)
        {
            m_strategicLevel->Show();
            m_strategicLevel->Raise();
        }
        wxWindow* owner = m_strategicLevel
            ? static_cast<wxWindow*>(m_strategicLevel)
            : static_cast<wxWindow*>(this);
        spellcross_dialog_ui::ShowThemedMessage(
            defeated ? "The Spellcross campaign has been lost." :
                "Congratulations!\n\nYou have completed the Spellcross campaign.",
            defeated ? "Campaign Defeat" : "Campaign Complete",
            wxOK | wxICON_INFORMATION, owner);

        if (m_strategicLevel)
        {
            auto* finished = m_strategicLevel;
            m_strategicLevel = nullptr;
            finished->Hide();
            finished->Destroy();
        }
        m_mainMenuReturnToTactical = false;
        ShowMainMenuWindow();
        return;
    }

    // A mission intro is a different destination from chapter/end videos.
    // Begin deployment only after the queue drains, including skipped clips.
    if (m_missionStartAfterCutscenes)
    {
        m_missionStartAfterCutscenes = false;
        StartTacticalGame();
        ShowTacticalWindow();
        return;
    }

    // Only the final clip returns to the new/current strategic frame.
    HideTacticalWindow();
    if (m_strategicLevel)
    {
        m_strategicLevel->Show();
        m_strategicLevel->Raise();
        // Chapter-intro events (including reinforcements and attacks) belong
        // to the new map. Never display them during the previous chapter's
        // finale or over the outgoing/incoming cutscenes.
        m_strategicLevel->RunDeferredChapterIntroEvents();
    }
}

void MainFrame::OnStrategicCutsceneClosed(wxCloseEvent& ev)
{
    ev.Skip(false);
    canvas->Unbind(wxEVT_CLOSE_WINDOW,
        &MainFrame::OnStrategicCutsceneClosed, this, ID_VIDEO_BOX_WIN);
    if (form_video_box)
    {
        delete form_video_box;
        form_video_box = nullptr;
    }
    m_strategicCutscenePlaying = false;
    // Wait until the wxCloseEvent dispatch is finished before creating
    // another movie window (and its media/audio resources).
    CallAfter([this]() { PlayNextStrategicCutscene(); });
}

// Forward declarations for helpers defined later in this file

// --- tactical camera edge-pan and Win32 cursor confinement ---
void MainFrame::OnTimer(wxTimerEvent& event)
{
    // Recover after a lost mouse-up in native fullscreen even if no new
    // cursor event arrives. Thirty 10ms ticks avoid racing normal wx events.
    if (m_boxSelectPending || m_rightPressActive)
    {
        const wxMouseState mouse = wxGetMouseState();
        if (spellcross_tactical::HasOrphanedPointerGesture(
            m_boxSelectPending, m_rightPressActive,
            mouse.LeftIsDown(), mouse.RightIsDown()))
        {
            if (++m_orphanedPointerTicks >= 30)
                ResetTransientTacticalPointerState("missing-button-up-watchdog");
        }
        else
            m_orphanedPointerTicks = 0;
    }
    else
        m_orphanedPointerTicks = 0;

    // One breadcrumb per minute, not one per 10ms timer/frame. This is also
    // a useful final marker when a player reports an intermittent hang.
    static auto next_heartbeat = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    UpdateTacticalCursorClip();
    if (now >= next_heartbeat)
    {
        next_heartbeat = now + std::chrono::minutes(1);
        if (spell_map && spell_map->IsLoaded() && IsShown())
        {
            const auto mission = std::filesystem::path(spell_map->map_path).filename().string();
            spellcross_diag::Log(spellcross_diag::Level::Info, "HEARTBEAT",
                "map=%s units=%llu enemy_phase=%d deployment=%d mission_end=%d"
                " fullscreen=%d focus_canvas=%d mouse_capture=%d box_pending=%d right_drag=%d",
                mission.c_str(), static_cast<unsigned long long>(spell_map->units.size()),
                static_cast<int>(spell_map->IsEnemyTurnRunning()),
                static_cast<int>(m_deployment_active), static_cast<int>(m_mission_end_flow),
                static_cast<int>(IsFullScreen()),
                static_cast<int>(canvas && wxWindow::FindFocus() == canvas),
                static_cast<int>(canvas && canvas->HasCapture()),
                static_cast<int>(m_boxSelectPending),
                static_cast<int>(m_rightPressActive));
        }
    }
    // The tactical controller stays alive under the independent main menu and
    // strategic frame. Never tick the hidden battlefield: Tick() would start
    // its ambient loops (including the last_map restored on application startup)
    // and could advance live tactical state while the player is elsewhere.
    if (!IsShown() || !spell_map || !spell_map->IsLoaded())
        return;

    // Mission-end presentation must never be painted underneath a tactical
    // FormMsgBox/video.  Once that window is gone, reveal the native result
    // page on the very next timer tick and force an immediate repaint.
    if (m_mission_result_pending_show && !CheckMessageState())
        ShowMissionResultOverlay();

    // The original result table is modal over the finished battlefield. Freeze
    // tactical simulation until the player dismisses it, otherwise AI/cleanup
    // ticks could keep changing the just-reported mission state underneath it.
    if (m_mission_result_visible)
    {
        if (m_mission_result_input_guard > 0)
            --m_mission_result_input_guard;
        return;
    }

    // Every cutscene is modal for gameplay, including chapter transitions
    // queued by the strategic frame. The canvas behind FormVideoBox is still
    // visible, so visibility alone must not allow Tick() to run combat/AI,
    // projectiles, mission events or ambient battle audio underneath it (#162).
    // Cover the CallAfter interval between consecutive chapter videos too.
    if (form_video_box || HasPendingStrategicCutscenes())
        return;

    // Once a mission result has been latched, the finished battlefield is
    // immutable until we return to strategy.  Previously only the visible
    // result overlay paused Tick(); dismissing it to play an outro video made
    // the tactical simulation run again behind the cutscene.  In M01_01A that
    // allowed the rescued ArmyUnit Commando to be killed after the mission had
    // already been declared complete, so it intermittently vanished before
    // LEVEL_02 was created.
    if (m_mission_end_flow)
        return;

    // The dossier is modal: do not advance combat, enemy AI, objectives or
    // scripted events while the player browses original unit information.
    if (m_unitInfoDialogOpen)
        return;

    // Run after input/overlay guards but before deployment returns. The
    // battlefield scrolls even if the pointer is held stationary at an edge.
    UpdateTacticalEdgePan(now);
    RefreshStationaryTacticalCursor(now);

    if (m_deployment_active)
    {
        // The retail placement icon flashes; the AI and mission events must
        // remain frozen until the player presses it. Main timer runs at 10 ms.
        if (++m_deployment_blink_ticks >= 40)
        {
            m_deployment_blink_ticks = 0;
            spell_map->deployment_blink_visible = !spell_map->deployment_blink_visible;
            spell_map->InvalidateHUDbuttons();
            if (canvas) canvas->Refresh();
        }
        return;
    }

    if (m_tutorial_stage == 1)
    {
        UpdateTutorialGuide();
        // Do not run enemies underneath the instructional text window.
        if (CheckMessageState())
            return;
    }

    try
    {
        const bool enemyPhaseBefore = spell_map->IsEnemyTurnRunning();
        const int roundBefore = spell_map->GetTacticalRound();
        const bool groupActionBefore = spell_map->IsQuickGroupActionRunning();
        const bool cursorWaitingBefore = IsTacticalCursorWaiting();
        const bool changed = spell_map->Tick();
        if (cursorWaitingBefore != IsTacticalCursorWaiting())
        {
            // Release WAIT as soon as the attack state becomes idle, rather
            // than waiting for movement of the mouse or the next 100ms poll.
            m_nextTacticalCursorRefresh = {};
            RefreshStationaryTacticalCursor(now);
        }
        if (changed || ((m_tacticalInfoVisible || m_quickUnitPanelVisible) &&
            (enemyPhaseBefore != spell_map->IsEnemyTurnRunning() ||
             roundBefore != spell_map->GetTacticalRound() ||
             groupActionBefore != spell_map->IsQuickGroupActionRunning())))
            canvas->Refresh();
    }
    catch (const std::exception& ex)
    {
        spellcross_diag::Log(spellcross_diag::Level::Error, "TACTICAL",
            "Exception during tactical Tick: %s", ex.what());
        throw;
    }
    catch (...)
    {
        spellcross_diag::Log(spellcross_diag::Level::Error, "TACTICAL",
            "Unknown exception during tactical Tick");
        throw;
    }

    // Mission-end flow (po ticku)
    // Note: do NOT require isGameMode() here — game mode may already be off
    // after all player units died (SetGameMode(0) runs after CheckAndTriggerMissionEnd).
    if (!m_mission_end_flow)
    {
        SpellMap::MissionEndRequest req;
        if (spell_map->ConsumeMissionEndRequest(req))
        {
            spellcross_diag::Log(spellcross_diag::Level::Info, "TACTICAL",
                "Mission result latched; success=%d", static_cast<int>(req.success));
            m_mission_end_flow = true;
            m_mission_end_req = req;

            // Snapshot mission-earned permanent companies NOW, before any
            // debrief/statistics/outro UI is shown.  First-mission success is
            // triggered by Alexander reaching the escape square, not by killing
            // every enemy, so waiting until after the outro used to leave the
            // rescued Commando exposed to background AI ticks.
            m_mission_earned_units.clear();
            if (m_mission_end_req.success)
            {
                for (auto* u : spell_map->units)
                {
                    if (!u || !u->unit || u->is_enemy || u->isDead())
                        continue;
                    if (u->strategic_uid != 0 || u->spec_type != MapUnitType::ArmyUnit)
                        continue;

                    LevelData::PlayerUnitAdd earned;
                    earned.unit_id = u->unit->type_id;
                    earned.count = 1;
                    // Apply exactly the same post-victory healing as
                    // ordinary strategic battles. The standalone opening
                    // mission has no strategic frame yet; without this fix
                    // wounded rescued ArmyUnit members were still lost (#155).
                    earned.health = spellcross_strategy::RecoveredStrategicHealth(
                        u->man, u->wounded, u->unit->cnt, u->damage_remainder,
                        u->unit->isSingleMan(), true);
                    earned.extra = u->name.empty() ? "-" : u->name;
                    earned.experience = std::max(0, u->experience);
                    earned.experience_level = std::clamp(u->experience_level > 0
                        ? u->experience_level : u->experience_init, 1, 12);
                    m_mission_earned_units.push_back(std::move(earned));
                }
            }

            // A strategic frame is usable only when it actually launched this
            // tactical mission.  Direct mission loads and New Game can otherwise
            // inherit an unrelated hidden level from a previous campaign load.
            if (m_strategicLevel && !StrategicContextMatchesLoadedMission(m_strategicLevel, spell_map))
            {
                wxLogDebug("[MISSION] Detaching stale strategic context before mission-end flow.");
                StrategicLevelFrame* stale = m_strategicLevel;
                m_strategicLevel = nullptr;
                stale->Hide();
                stale->Destroy();
            }

            // If no strategic level is active (e.g. first mission from main menu),
            // try to fill in movie_path and next_level_def from the parent LEVEL_XX.DEF.
            // This ensures the video plays before the strategic level opens.
            if (!m_strategicLevel && m_mission_end_req.movie_path.empty())
            {
                namespace fs = std::filesystem;
                std::string missionStem = fs::path(spell_map->map_path).stem().string();
                if (!missionStem.empty())
                {
                    std::string levelDefPath = FindLevelDefContainingMission(missionStem, spell_data);
                    if (!levelDefPath.empty())
                    {
                        LevelData currentLvl;
                        std::string err;
                        LevelLoader loader;
                        if (loader.LoadLevelDef(levelDefPath, currentLvl, &err))
                        {
                            // Set outro video as movie_path so StartMissionEndFlow() plays it
                            if (m_mission_end_req.success)
                            {
                                const std::string& preferredOutro =
                                    (!currentLvl.outro_can_video.empty() && currentLvl.outro_can_video != "none")
                                    ? currentLvl.outro_can_video : currentLvl.outro_video;
                                if (!preferredOutro.empty() && preferredOutro != "none")
                                    m_mission_end_req.movie_path = std::wstring(preferredOutro.begin(), preferredOutro.end());
                            }

                            // Set next_level_def so OpenStrategicAndLoadNext() can create the strategic level
                            if (m_mission_end_req.next_level_def.empty())
                            {
                                // Check mission-specific next_level_def first
                                std::string missionUpper = missionStem;
                                for (char& c : missionUpper) c = (char)std::toupper((unsigned char)c);
                                for (const auto& m : currentLvl.missions)
                                {
                                    std::string nameUp = m.name;
                                    for (char& c : nameUp) c = (char)std::toupper((unsigned char)c);
                                    if (nameUp == missionUpper && !m.next_level_def.empty() && m.next_level_def != "none")
                                    {
                                        m_mission_end_req.next_level_def = std::wstring(m.next_level_def.begin(), m.next_level_def.end());
                                        break;
                                    }
                                }

                                // Fall back to level-wide next_level_def
                                if (m_mission_end_req.next_level_def.empty() && !currentLvl.next_level_def.empty() && currentLvl.next_level_def != "none")
                                {
                                    m_mission_end_req.next_level_def = std::wstring(currentLvl.next_level_def.begin(), currentLvl.next_level_def.end());
                                }
                            }
                        }
                    }
                }
            }

            m_mission_result_pending_show = true;
            if (!CheckMessageState())
                ShowMissionResultOverlay();
        }
    }
}

//// on cutscene closed (after mission end)
//void MainFrame::OnCutsceneClosed(wxCloseEvent& ev)
//{
//    ev.Skip(); // neblokuj zavření
//
//    // pokračuj na strategickou
//    OpenStrategicAndLoadNext();
//}

void MainFrame::OnCutsceneClosed(wxCloseEvent& ev)
{
    if (g_cutscene_handled)
    {
        ev.Skip(false);
        return;
    }
    g_cutscene_handled = true;

    ev.Skip(false);

    // Odpoj handler – ať se po otevření LEVEL_02 nechytá další close eventy
    canvas->Unbind(wxEVT_CLOSE_WINDOW, &MainFrame::OnCutsceneClosed, this, ID_VIDEO_BOX_WIN);

    // Teprve teď smaž video box (destruktor udělá form->Destroy())
    if (form_video_box)
    {
        delete form_video_box;
        form_video_box = NULL;
    }

    OpenStrategicAndLoadNext();
}

static std::string find_def_candidate(const std::string& name, const SpellData* spellData)
{
    namespace fs = std::filesystem;

    std::error_code ec;
    const fs::path requested(name);
    if (fs::exists(requested, ec) && fs::is_regular_file(requested, ec))
        return fs::absolute(requested, ec).lexically_normal().string();

    const fs::path root = spellData ? fs::path(spellData->spell_data_root) : fs::path();
    const fs::path found = FindSpellDataFile(root, requested.filename().string());
    return found.empty() ? std::string() : found.string();
}

// Find the LEVEL_XX.DEF that contains a given mission name (e.g. "M01_01A").
// Scans LEVEL_01..LEVEL_99 in common locations.
// Returns the full path to the LEVEL DEF, or empty if not found.
std::string spellcross_main_detail::FindLevelDefContainingMission(const std::string& missionStem,
    const SpellData* spellData)
{
    if (missionStem.empty())
        return {};

    namespace fs = std::filesystem;

    const std::string missionUpper = [&]() {
        std::string s = missionStem;
        for (char& c : s) c = (char)std::toupper((unsigned char)c);
        return s;
    }();

    // Search the configured installation first; FindSpellDataFile also keeps
    // the project-local temp/COMMON export as a development fallback.
    const fs::path root = spellData ? fs::path(spellData->spell_data_root) : fs::path();

    for (int lvl = 1; lvl <= 99; ++lvl)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "LEVEL_%02d.DEF", lvl);
        const std::string levelName(buf);

        const fs::path candidate = FindSpellDataFile(root, levelName);
        if (candidate.empty())
            continue;

        // Quick scan: load the LEVEL DEF and check if it references our mission
        LevelData lvlData;
        std::string err;
        LevelLoader loader;
        if (!loader.LoadLevelDef(candidate.string(), lvlData, &err))
            continue;

        for (const auto& m : lvlData.missions)
        {
            std::string nameUp = m.name;
            for (char& c : nameUp) c = (char)std::toupper((unsigned char)c);
            if (nameUp == missionUpper)
                return candidate.string();
        }

        // Also check territory mission tokens (they may reference the mission
        // without the trailing variant letter, e.g. "m01_01" -> "M01_01A")
        for (const auto& t : lvlData.territories)
        {
            std::string tokUp = t.mission;
            for (char& c : tokUp) c = (char)std::toupper((unsigned char)c);
            // Mission stem without variant letter
            if (!tokUp.empty() && missionUpper.rfind(tokUp, 0) == 0)
                return candidate.string();
        }
    }

    return {};
}

void MainFrame::OpenStrategicAndLoadNext()
{
    // The original TUTORIAL.DEF specifies EndOKMission(none) and
    // EndBadMission(none) for all four lessons. Never advance the campaign
    // or silently force the next tutorial map.
    if (m_tutorial_stage > 0)
    {
        const bool success = m_mission_end_req.success;
        m_tutorial_stage = 0;
        m_tutorial_command = 0;
        m_mission_end_flow = false;
        m_mission_earned_units.clear();
        m_mission_end_req = SpellMap::MissionEndRequest();
        if (success)
            wxMessageBox("Training lesson completed.", "Tutorial",
                         wxOK | wxICON_INFORMATION, this);
        HideTacticalWindow();
        ShowMainMenuWindow();
        return;
    }
    const std::wstring nextW = m_mission_end_req.next_level_def;

    // Return to an existing strategic level only when it is the frame that
    // launched the battle being resolved.  A hidden frame from a previously
    // loaded campaign must never hijack a standalone/direct-loaded mission.
    if (m_strategicLevel && !StrategicContextMatchesLoadedMission(m_strategicLevel, spell_map))
    {
        wxLogDebug("[MISSION] Ignoring stale strategic context while resolving mission result.");
        StrategicLevelFrame* stale = m_strategicLevel;
        m_strategicLevel = nullptr;
        stale->Hide();
        stale->Destroy();
    }

    // Death of Alexander is a campaign loss, not a retriable mission.
    if (m_mission_end_req.campaign_defeat)
    {
        m_mission_earned_units.clear();
        m_mission_end_flow = false;
        m_mission_end_req = SpellMap::MissionEndRequest();
        FailCampaignAfterCutscenes();
        return;
    }

    // Return to existing strategic level with mission result
    if (m_strategicLevel)
    {
        // Pass mission result if we have pending mission info
        if (m_strategicLevel->m_pendingMission.valid)
        {
            m_strategicLevel->HandleMissionResult(
                m_strategicLevel->m_pendingMission.territory_id,
                m_mission_end_req.success,
                m_strategicLevel->m_pendingMission.mission_token
            );
        }
        // else: no pending mission to process

        // HandleMissionResult may have called AdvanceToNextLevel() which
        // replaced m_strategicLevel with a new window (already shown).
        // Show/Raise the current strategic level (whichever it is now).
        if (m_strategicLevel && !m_campaignCompletionPending)
        {
            HideTacticalWindow();
            m_strategicLevel->Show();
            m_strategicLevel->Raise();
        }

        // Reset flow state. Existing strategic missions import ArmyUnit/
        // VoluntUnit survivors through CollectAndApplyBattleResults().
        m_mission_earned_units.clear();
        m_mission_end_flow = false;

        // Exit game mode UI (return to editor-like state for strategic view)
        // Note: strategic level handles its own game mode state
        return;
    }

    // Mission failed without strategic level (e.g. first mission from main menu)
    // → offer retry or return to main menu
    if (!m_mission_end_req.success)
    {
        m_mission_end_flow = false;
        m_mission_earned_units.clear();
        m_mission_end_req = SpellMap::MissionEndRequest();

        int result = wxMessageBox(
            L"Mission failed!\nDo you want to retry the mission?",
            L"Mission Failed",
            wxYES_NO | wxICON_QUESTION,
            this
        );

        if (result == wxYES)
        {
            // Retry = same as NewGame from main menu
            wxCommandEvent dummy;
            OnMainMenuAction(FormMainMenuAction::NewGame);
        }
        else
        {
            // Show main menu over current state
            wxCommandEvent dummy;
            OnOpenMainMenu(dummy);
        }

        return;
    }

    // Fallback: no existing strategic level. Create one from next_level_def.
    // This path is used when a mission was launched outside the strategic UI
    // (e.g., direct map open, or first mission from main menu).
    // Note: movie_path and next_level_def may have been enriched by OnTimer()
    // from the parent LEVEL_XX.DEF before StartMissionEndFlow() was called.
    std::string nextDef = nextW.empty()
        ? std::string()
        : find_def_candidate(std::string(nextW.begin(), nextW.end()), spell_data);

    // If next_level_def is still empty, try to infer it from the current map's mission name.
    // This is a safety net in case the OnTimer enrichment didn't find it.
    if (nextDef.empty() && spell_map && spell_map->IsLoaded())
    {
        namespace fs = std::filesystem;
        std::string missionStem = fs::path(spell_map->map_path).stem().string();
        if (!missionStem.empty())
        {
            std::string levelDefPath = FindLevelDefContainingMission(missionStem, spell_data);
            if (!levelDefPath.empty())
            {
                LevelData currentLvl;
                std::string err;
                LevelLoader loader;
                if (loader.LoadLevelDef(levelDefPath, currentLvl, &err))
                {
                    // Determine next level DEF
                    std::string missionUpper = missionStem;
                    for (char& c : missionUpper) c = (char)std::toupper((unsigned char)c);
                    for (const auto& m : currentLvl.missions)
                    {
                        std::string nameUp = m.name;
                        for (char& c : nameUp) c = (char)std::toupper((unsigned char)c);
                        if (nameUp == missionUpper && !m.next_level_def.empty() && m.next_level_def != "none")
                        {
                            nextDef = find_def_candidate(m.next_level_def, spell_data);
                            break;
                        }
                    }

                    if (nextDef.empty() && !currentLvl.next_level_def.empty() && currentLvl.next_level_def != "none")
                    {
                        nextDef = find_def_candidate(currentLvl.next_level_def, spell_data);
                    }

                    // If still empty but success, open the current level's strategic view
                    if (nextDef.empty() && m_mission_end_req.success)
                    {
                        nextDef = levelDefPath;
                    }
                }
            }
        }
    }

    if (!nextDef.empty())
    {
        LevelData lvl;
        std::string err;
        LevelLoader loader;
        if (!loader.LoadLevelDef(nextDef, lvl, &err))
        {
            wxMessageBox("Failed to load next level DEF:\n" + err, "Error", wxOK | wxICON_ERROR, this);
        }
        else
        {
            // Carry mission-earned permanent companies into the first strategic
            // screen.  Do NOT infer this from unit type: the mission DEF itself
            // tells us the lifetime.  In M01_01A the rescued infantry are
            // MissionUnit (blue stripes, tactical-only), while the commando in
            // the palisades is ArmyUnit and therefore joins the permanent army.
            // Use the mission-end snapshot instead of re-reading the live map
            // after debrief/outro playback.  The snapshot is authoritative for
            // ArmyUnit rewards earned by a standalone mission such as M01_01A.
            std::vector<LevelData::PlayerUnitAdd> bonus_units = m_mission_earned_units;

            // Create strategic level with skipAutosave=true (no debug dialog)
            auto* win = new StrategicLevelFrame(this, lvl, true);
            m_strategicLevel = win;

            // Start fresh game mode directly (campaign progression)
            win->StartFreshGameMode(bonus_units);

            // The campaign-opening tactical mission can run before a strategic
            // frame exists. Preserve its casualties in the same global/level
            // statistics model once the first strategic frame is created.
            StrategicLevelFrame::LossBlock allianceLosses;
            allianceLosses.light = m_mission_result_stats.alliance_light;
            allianceLosses.heavy = m_mission_result_stats.alliance_heavy;
            allianceLosses.air = m_mission_result_stats.alliance_air;
            allianceLosses.commanders = m_mission_result_stats.alliance_commanders;
            StrategicLevelFrame::LossBlock enemyLosses;
            enemyLosses.light = m_mission_result_stats.enemy_light;
            enemyLosses.heavy = m_mission_result_stats.enemy_heavy;
            enemyLosses.air = m_mission_result_stats.enemy_air;
            enemyLosses.commanders = m_mission_result_stats.enemy_commanders;
            win->RecordStandaloneMissionStatistics(allianceLosses, enemyLosses, m_mission_end_req.success);

            HideTacticalWindow();
            win->Show();
            win->Raise();
        }
    }
    else
    {
        // No next_level_def and no strategic level
    }

    // reset flow flags
    m_mission_result_pending_show = false;
    m_mission_earned_units.clear();
    m_mission_end_flow = false;
}


