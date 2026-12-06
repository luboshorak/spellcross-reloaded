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

#include "../form_level.h"
#include "level_internal.h"
#include "../../game_menu_bar.h"
#include "../../game_controls.h"
#include "../../game_autodeploy.h"
#include "../../display_settings.h"
#include "../../strategic_ui_theme.h"
#include "../../game_dialogs.h"
#include "../../game_audio_settings.h"
#include "../form_about.h"
#include "../../app_identity.h"

#include "../../main.h"
#include "../../other.h"
#include "../../campaign_company_identity.h"

#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/choicdlg.h>
#include <wx/spinctrl.h>
#include <wx/dcscreen.h>
#include <wx/settings.h>
#include <wx/stdpaths.h>
#include <wx/textdlg.h>

#include <filesystem>
#include <functional>
#include <fstream>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <regex>
#include <array>
#include <sstream>
#include <iomanip>
#include <limits>
#include "../../LZ_spell.h"
#include "../../strategic_original_renderer.h"
#include "../../spell_ui_locale.h"
#include "../../runtime_diagnostics.h"
#include "../../strategic_countdown_rules.h"
#include "../../strategic_mission_flow.h"
#include "../../strategic_battle_recovery_rules.h"
#include "../../portable_level_def_path.h"
#include "../../strategic_commander_uid_rules.h"
#include "../../strategic_commander_experience_rules.h"
#include "../../strategic_random_attack_rules.h"
#include "../../strategic_unit_timer_rules.h"
#include "../../strategic_campaign_unlock_rules.h"
#include "../../strategic_research_event_rules.h"
#include "../../strategic_formation_bonus_rules.h"
#include "../../strategic_buy_variant_rules.h"
#include "../../strategic_hierarchy_layout.h"

using spellcross_level_detail::kMapChromeH;
using spellcross_level_detail::kMapChromeW;
using spellcross_level_detail::kMapViewportX;
using spellcross_level_detail::kMapViewportY;
using spellcross_level_detail::kMapViewportW;
using spellcross_level_detail::kMapViewportH;

void StrategicLevelFrame::SelectTerritoryById(int territory_id)
{
    // Find index in LevelData by id.
    int idx = -1;
    for (size_t i = 0; i < m_level.territories.size(); ++i)
    {
        if (m_level.territories[i].id == territory_id)
        {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0)
        return;

    m_selectedTerritory = territory_id;

    // Reuse existing logic by faking a button event id.
    wxCommandEvent ev(wxEVT_BUTTON, ID_TERRITORY_BASE + idx);
    OnTerritory(ev);
}


void StrategicLevelFrame::OnMapMouseMove(wxMouseEvent& ev)
{
    if (!m_hasClk || !m_hasBg || !m_bgBitmap.IsOk())
    {
        ev.Skip();
        return;
    }

    const wxPoint p = ev.GetPosition();

    // Use last paint transform
    const double s = (m_lastMapScale <= 0.0) ? 1.0 : m_lastMapScale;
    const int bw = m_lastBgW;
    const int bh = m_lastBgH;

    if (bw <= 0 || bh <= 0)
    {
        ev.Skip();
        return;
    }

    // Screen -> background pixel
    const int px = (int)std::floor(((double)(p.x - m_lastMapOffX)) / s);
    const int py = (int)std::floor(((double)(p.y - m_lastMapOffY)) / s);

    int newHover = 0;
    if (px >= 0 && py >= 0 && px < bw && py < bh)
    {
        // Background pixel -> CLK pixel (scale if sizes differ)
        const int cx = (int)std::floor((double)px * (double)m_clkW / (double)bw);
        const int cy = (int)std::floor((double)py * (double)m_clkH / (double)bh);

        if (cx >= 0 && cy >= 0 && cx < m_clkW && cy < m_clkH)
        {
            const size_t idx = (size_t)cy * (size_t)m_clkW + (size_t)cx;
            const uint8_t v = m_clkValues[idx];

            const int maxId = (int)m_visibleTerritory.size() - 1;
            int tid = 0;
            if (v >= 1 && v <= (uint8_t)maxId) tid = (int)v;
            else if (v >= 129 && v <= (uint8_t)(128 + maxId)) tid = (int)v - 128;

            if (tid > 0)
            {
                // In game mode, only hover visible territories
                if (!m_gameModeEnabled || (tid < (int)m_visibleTerritory.size() && m_visibleTerritory[tid]))
                {
                    // In resources view, only highlight owned territories
                    const bool resourcesView = (m_leftBook && m_leftBook->GetCurrentPage() == m_resourcesPanel);
                    if (!resourcesView ||
                        std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid) != m_ownedTerritories.end())
                    {
                        newHover = tid;
                    }
                }
            }
        }
    }

    if (newHover != m_hoverTerritory)
    {
        m_hoverTerritory = newHover;
        MarkOverlayDirty();
    }

    ev.Skip();
}
void StrategicLevelFrame::OnMapLeftDown(wxMouseEvent& ev)
{
    if (!m_hasBg || !m_bgBitmap.IsOk() || !m_hasClk || m_clkValues.empty())
    {
        ev.Skip();
        return;
    }

    wxWindow* target = wxDynamicCast(ev.GetEventObject(), wxWindow);
    if (!target)
        target = m_mapCanvas ? (wxWindow*)m_mapCanvas : (wxWindow*)m_mapPanel;
    const bool resourcesView = (target == m_resourcesCanvas);
    if (!target)
    {
        ev.Skip();
        return;
    }

    int pw, ph;
    target->GetClientSize(&pw, &ph);
    const int bw = m_bgBitmap.GetWidth();
    const int bh = m_bgBitmap.GetHeight();
    if (pw <= 0 || ph <= 0 || bw <= 0 || bh <= 0)
    {
        ev.Skip();
        return;
    }

    int dw = 0;
    int dh = 0;
    int ox = 0;
    int oy = 0;
    if (!resourcesView && m_mapChromeBitmap.IsOk())
    {
        const double chromeScale = std::min(
            (double)pw / (double)kMapChromeW,
            (double)ph / (double)kMapChromeH);
        const int chromeW = std::max(1, (int)std::lround(kMapChromeW * chromeScale));
        const int chromeH = std::max(1, (int)std::lround(kMapChromeH * chromeScale));
        const int chromeX = (pw - chromeW) / 2;
        const int chromeY = (ph - chromeH) / 2;
        ox = chromeX + (int)std::lround(kMapViewportX * chromeScale);
        oy = chromeY + (int)std::lround(kMapViewportY * chromeScale);
        dw = std::max(1, (int)std::lround(kMapViewportW * chromeScale));
        dh = std::max(1, (int)std::lround(kMapViewportH * chromeScale));
    }
    else
    {
        const double sx = (double)pw / (double)bw;
        const double sy = (double)ph / (double)bh;
        const double mapScale = std::min(sx, sy);
        dw = std::max(1, (int)std::lround((double)bw * mapScale));
        dh = std::max(1, (int)std::lround((double)bh * mapScale));
        ox = (pw - dw) / 2;
        oy = (ph - dh) / 2;
    }

    const wxPoint p = ev.GetPosition();
    if (p.x < ox || p.y < oy || p.x >= ox + dw || p.y >= oy + dh)
        return;

    // Map click from scaled bitmap to original pixel coords.
    const int mx = (int)std::floor(((double)(p.x - ox) * (double)bw) / (double)dw);
    const int my = (int)std::floor(((double)(p.y - oy) * (double)bh) / (double)dh);
    if (mx < 0 || my < 0 || mx >= bw || my >= bh)
        return;

    // CLK map must match bitmap dimensions.
    if (m_clkW != bw || m_clkH != bh || (size_t)m_clkW * (size_t)m_clkH != m_clkValues.size())
        return;

    //const unsigned char tid = m_clkValues[(size_t)my * (size_t)m_clkW + (size_t)mx];
    //if(tid == 0)
    //    return;

    //SelectTerritoryById((int)tid);

    const unsigned char rawClk = m_clkValues[(size_t)my * (size_t)m_clkW + (size_t)mx];
    if (rawClk == 0)
        return;

    // CLK value can be either:
    // - territory id (matches LevelTerritory::id),
    // - a border pixel encoded as 128 + territory id, or
    // - 1-based region index (1..N) into m_level.territories
    const int decodedClk = rawClk >= 129 ? (int)rawClk - 128 : (int)rawClk;
    int chosenTerritoryId = decodedClk;

    auto isVisible = [&](int tid2) -> bool
        {
            if (!m_gameModeEnabled)
                return true;
            if (tid2 <= 0 || tid2 >= (int)m_visibleTerritory.size())
                return false;
            return m_visibleTerritory[tid2] != 0;
        };

    // 1) Try direct match by id
    bool idFound = false;
    for (const auto& t : m_level.territories)
    {
        if (t.id == chosenTerritoryId)
        {
            idFound = true;
            break;
        }
    }

    if (idFound)
    {
        if (!isVisible(chosenTerritoryId))
            return;
        // In resources view, only select owned territories
        if (resourcesView)
        {
            const bool owned = std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), chosenTerritoryId) != m_ownedTerritories.end();
            if (!owned) return;
        }
        SelectTerritoryById(chosenTerritoryId);
        return;
    }

    // 2) Fallback: treat the decoded value as a 1-based region index.
    const size_t idx = (size_t)decodedClk - 1;
    if (idx < m_level.territories.size())
    {
        const int fallbackId = m_level.territories[idx].id;
        if (!isVisible(fallbackId))
            return;
        if (resourcesView &&
            std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), fallbackId) == m_ownedTerritories.end())
            return;
        SelectTerritoryById(fallbackId);
        return;
    }
    // Out of range -> ignore click
}

void StrategicLevelFrame::OnMapPaint(wxPaintEvent& ev)
{
    wxWindow* target = wxDynamicCast(ev.GetEventObject(), wxWindow);
    if (!target)
        target = m_mapCanvas ? (wxWindow*)m_mapCanvas : (wxWindow*)m_mapPanel;
    if (!target)
        return;

    const bool resourcesView = (target == m_resourcesCanvas);

    wxAutoBufferedPaintDC dc(target);
    dc.SetBackground(wxBrush(spellcross_menu::Background()));
    dc.Clear();

    if (m_hasBg && m_bgBitmap.IsOk())
    {
        int pw, ph;
        target->GetClientSize(&pw, &ph);

        const int bw = m_bgBitmap.GetWidth();
        const int bh = m_bgBitmap.GetHeight();
        if (pw <= 0 || ph <= 0 || bw <= 0 || bh <= 0)
            return;

        double s = 1.0;
        int dw = 0;
        int dh = 0;
        int x = 0;
        int y = 0;

        const bool useLegacyMapChrome = false;
        if (useLegacyMapChrome && !resourcesView && m_mapChromeBitmap.IsOk())
        {
            // Fit the complete original frame, then place LEVEL_XX exactly in
            // the same viewport used by the DOS strategic screen.
            const double chromeScale = std::min(
                (double)pw / (double)kMapChromeW,
                (double)ph / (double)kMapChromeH);
            const int chromeW = std::max(1, (int)std::lround(kMapChromeW * chromeScale));
            const int chromeH = std::max(1, (int)std::lround(kMapChromeH * chromeScale));
            const int chromeX = (pw - chromeW) / 2;
            const int chromeY = (ph - chromeH) / 2;

            if (!m_mapChromeBitmapScaled.IsOk() ||
                m_mapChromeScaledW != chromeW || m_mapChromeScaledH != chromeH)
            {
                wxImage chrome = m_mapChromeBitmap.ConvertToImage();
                m_mapChromeBitmapScaled = wxBitmap(chrome.Scale(chromeW, chromeH, wxIMAGE_QUALITY_NEAREST));
                m_mapChromeScaledW = chromeW;
                m_mapChromeScaledH = chromeH;
            }
            dc.DrawBitmap(m_mapChromeBitmapScaled.IsOk() ? m_mapChromeBitmapScaled : m_mapChromeBitmap,
                chromeX, chromeY, false);

            x = chromeX + (int)std::lround(kMapViewportX * chromeScale);
            y = chromeY + (int)std::lround(kMapViewportY * chromeScale);
            dw = std::max(1, (int)std::lround(kMapViewportW * chromeScale));
            dh = std::max(1, (int)std::lround(kMapViewportH * chromeScale));
            s = (double)dw / (double)bw;
        }
        else
        {
            // Auxiliary resources view keeps the old map-only fit.
            const double sx = (double)pw / (double)bw;
            const double sy = (double)ph / (double)bh;
            s = std::min(sx, sy);
            dw = std::max(1, (int)std::lround((double)bw * s));
            dh = std::max(1, (int)std::lround((double)bh * s));
            x = (pw - dw) / 2;
            y = (ph - dh) / 2;
        }

        // Cache the scaled bitmap so we don't rescale on every paint.
        if (!m_bgBitmapScaled.IsOk() || m_bgScaledW != dw || m_bgScaledH != dh)
        {
            wxImage img = m_bgBitmap.ConvertToImage();
            m_bgBitmapScaled = wxBitmap(img.Scale(dw, dh, wxIMAGE_QUALITY_NEAREST));
            m_bgScaledW = dw;
            m_bgScaledH = dh;
        }

        dc.DrawBitmap(m_bgBitmapScaled.IsOk() ? m_bgBitmapScaled : m_bgBitmap, x, y, false);

        // Store transform for hit-testing / hover.
        m_lastMapScale = s;
        m_lastMapOffX = x;
        m_lastMapOffY = y;
        m_lastBgW = bw;
        m_lastBgH = bh;

        // Resources view overlay: show only owned territories, green while remaining>0, gray when depleted.
        if (resourcesView && m_hasClk && m_clkW > 0 && m_clkH > 0 && !m_clkValues.empty())
        {
            if (m_overlayDirty || !m_overlayBitmap.IsOk() || m_overlayBitmap.GetWidth() != bw || m_overlayBitmap.GetHeight() != bh)
            {
                wxImage ovImg(bw, bh, true);
                ovImg.InitAlpha();
                // Start fully black – covers background AND areas outside all territories
                std::memset(ovImg.GetData(), 0, (size_t)bw * (size_t)bh * 3);
                std::memset(ovImg.GetAlpha(), 255, (size_t)bw * (size_t)bh);

                auto isOwned = [&](int tid) -> bool {
                    return std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid) != m_ownedTerritories.end();
                    };

                auto decodeTid = [&](uint8_t v, bool& isBorder) -> int
                    {
                        isBorder = false;
                        if (v == 0) return 0;
                        if (v >= 1 && v <= 128) return (int)v;
                        if (v >= 129) { isBorder = true; return (int)(v - 128); }
                        return 0;
                    };

                for (int py = 0; py < bh; ++py)
                {
                    for (int px = 0; px < bw; ++px)
                    {
                        const uint8_t v = m_clkValues[(size_t)py * (size_t)bw + (size_t)px];
                        bool isBorder = false;
                        const int tid = decodeTid(v, isBorder);
                        if (tid <= 0) continue;

                        unsigned char r, g, b, a;
                        if (!isOwned(tid))
                        {
                            // Already black from initial fill – no change needed
                            continue;
                        }
                        else
                        {
                            auto it = m_territoryResources.find(tid);
                            TerritoryResourceState st = (it != m_territoryResources.end()) ? it->second : TerritoryResourceState{};
                            const bool depleted = (st.remaining <= 0);
                            const bool selected = (tid == m_selectedTerritory);

                            if (selected)
                            {
                                r = 0xFF; g = 0xF6; b = 0x04; a = 130;
                            }  // yellow highlight
                            else if (depleted)
                            {
                                r = 0x88; g = 0x44; b = 0x44; a = 160;
                            }  // red-grey
                            else
                            {
                                r = 0x10; g = 0xD0; b = 0x10; a = 120;
                            }  // green
                        }

                        ovImg.SetRGB(px, py, r, g, b);
                        ovImg.SetAlpha(px, py, a);
                    }
                }

                m_overlayBitmap = wxBitmap(ovImg);
                m_overlayBitmapScaled = wxBitmap();
                m_overlayScaledW = -1;
                m_overlayScaledH = -1;
                m_overlayDirty = false;
            }

            if (m_overlayBitmap.IsOk())
            {
                if (!m_overlayBitmapScaled.IsOk() || m_overlayScaledW != dw || m_overlayScaledH != dh)
                {
                    wxImage oi = m_overlayBitmap.ConvertToImage();
                    m_overlayBitmapScaled = wxBitmap(oi.Scale(dw, dh, wxIMAGE_QUALITY_NEAREST));
                    m_overlayScaledW = dw;
                    m_overlayScaledH = dh;
                }
                dc.DrawBitmap(m_overlayBitmapScaled.IsOk() ? m_overlayBitmapScaled : m_overlayBitmap, x, y, true);
            }
        }
        // Game mode overlay (fog + visible neighbors + hover highlight)
        else if (m_gameModeEnabled && m_hasClk && m_clkW > 0 && m_clkH > 0 && !m_clkValues.empty())
        {
            // Rebuild visibility if needed (e.g., after loading background)
            if (m_visibleTerritory.empty())
                ApplyTerritoryVisibility();

            // Build base overlay bitmap at background resolution (bw x bh)
            if (m_overlayDirty || !m_overlayBitmap.IsOk() || m_overlayBitmap.GetWidth() != bw || m_overlayBitmap.GetHeight() != bh)
            {
                wxImage ovImg(bw, bh, true);
                ovImg.InitAlpha();

                // InitAlpha() nastaví defaultně alpha=255 (neprůhledné). My chceme defaultně plně průhledné.
                std::memset(ovImg.GetAlpha(), 0, (size_t)bw * (size_t)bh);

                const int maxId = (int)m_visibleTerritory.size() - 1;

                // Helper: decode territory id from CLK byte (interior: 1..N, border: 129..128+N)
                auto decodeTid = [&](uint8_t vv) -> int
                    {
                        if (vv >= 1 && vv <= (uint8_t)maxId) return (int)vv;
                        if (vv >= 129 && vv <= (uint8_t)(128 + maxId)) return (int)vv - 128;
                        return 0;
                    };
                auto isVisibleTid = [&](int t) -> bool
                    {
                        return (t > 0 && t < (int)m_visibleTerritory.size() && m_visibleTerritory[t] != 0);
                    };
                std::vector<uint8_t> ownedLookup(static_cast<size_t>(std::max(0, maxId)) + 1u, 0);
                for (int ownedTid : m_ownedTerritories)
                    if (ownedTid > 0 && ownedTid <= maxId)
                        ownedLookup[static_cast<size_t>(ownedTid)] = 1;
                auto isOwnedTid = [&](int t) -> bool
                    {
                        return t > 0 && t <= maxId && ownedLookup[static_cast<size_t>(t)] != 0;
                    };

                for (int py = 0; py < bh; ++py)
                {
                    // Map bg y -> clk y
                    const int cy = (int)std::floor((double)py * (double)m_clkH / (double)bh);
                    if (cy < 0 || cy >= m_clkH) continue;

                    for (int px = 0; px < bw; ++px)
                    {
                        const int cx = (int)std::floor((double)px * (double)m_clkW / (double)bw);
                        if (cx < 0 || cx >= m_clkW) continue;

                        const size_t cidx = (size_t)cy * (size_t)m_clkW + (size_t)cx;
                        if (cidx >= m_clkValues.size()) continue;

                        const uint8_t v = m_clkValues[cidx];
                        const bool isBorder = (v >= 129);

                        const int tid = decodeTid(v);
                        if (tid <= 0) continue;

                        const bool isVis = isVisibleTid(tid);
                        const bool isOwned = isOwnedTid(tid);
                        const bool isHover = (m_hoverTerritory == tid);

                        // Border pixels in CLK may be attributed to either side of a
                        // shared edge.  Inspect the four neighbours as well, otherwise
                        // parts of an owned territory outline disappear depending on
                        // which territory id the original CLK happened to store there.
                        int tL = 0, tR = 0, tU = 0, tD = 0;
                        if (isBorder)
                        {
                            auto nt = [&](int nx, int ny) -> int
                                {
                                    if (nx < 0 || ny < 0 || nx >= m_clkW || ny >= m_clkH) return 0;
                                    const size_t ni = (size_t)ny * (size_t)m_clkW + (size_t)nx;
                                    if (ni >= m_clkValues.size()) return 0;
                                    return decodeTid(m_clkValues[ni]);
                                };
                            tL = nt(cx - 1, cy);
                            tR = nt(cx + 1, cy);
                            tU = nt(cx, cy - 1);
                            tD = nt(cx, cy + 1);
                        }
                        const bool borderTouchesOwned = isBorder &&
                            (isOwned || isOwnedTid(tL) || isOwnedTid(tR) || isOwnedTid(tU) || isOwnedTid(tD));

                        // Unknown edges are still fogged for non-owned territory,
                        // but conquered territory outlines remain black exactly as in
                        // the DOS strategic map.
                        bool borderToUnknown = false;
                        if (m_gameModeEnabled && isBorder && isVis && !borderTouchesOwned)
                        {
                            auto unknownOther = [&](int t) -> bool
                                {
                                    if (t == 0) return true;      // outside any territory (background)
                                    if (t == tid) return false;   // same territory
                                    return !isVisibleTid(t);      // different and not visible => unknown
                                };

                            if (unknownOther(tL) || unknownOther(tR) || unknownOther(tU) || unknownOther(tD))
                                borderToUnknown = true;
                        }

                        unsigned char r = 0, g = 0, b = 0, a = 0;

                        // Fog tone: keeps terrain visible but hides borders
                        const unsigned char fogR = 10, fogG = 20, fogB = 10;
                        const unsigned char fogInteriorA = 180;
                        const unsigned char fogBorderA = 160;

                        // 1) Conquered territory boundaries are always the strong black
                        //    separators visible in the original strategic map.
                        if (borderTouchesOwned)
                        {
                            r = 8; g = 8; b = 8;
                            a = 255;
                        }
                        // 2) Other borders remain visible only when both sides are known.
                        else if (isBorder && isVis && !borderToUnknown)
                        {
                            r = 20; g = 20; b = 20;
                            a = 255;
                        }
                        // 3) Border that touches unknown -> gently fog it.
                        else if (borderToUnknown)
                        {
                            // Pokud už nemáš baked borders, můžeš klidně nechat a=0.
                            // Když chceš jemně "utopit" hranu do mlhy, nech fogBorderA:
                            r = fogR; g = fogG; b = fogB;
                            a = fogBorderA;
                        }
                        else if (!isVis)
                        {
                            // Unknown (not discovered): keep terrain visible
                            r = fogR; g = fogG; b = fogB;
                            a = fogInteriorA;
                        }
                        else if (!isOwned)
                        {
                            // visible but not owned: red tint + simple hatch (interior only)
                            r = 200; g = 40; b = 40;
                            a = 70;
                            if (((px + py) / 6) % 2 == 0)
                            {
                                r = 255; g = 80; b = 80;
                                a = 110;
                            }
                        }


                        if (isHover)
                        {
                            // hover highlight (red)
                            r = 178; g = 45; b = 35;
                            a = std::max<unsigned char>(a, 120);
                        }

                        if (a > 0)
                        {
                            ovImg.SetRGB(px, py, r, g, b);
                            ovImg.SetAlpha(px, py, a);
                        }
                    }
                }

                m_overlayBitmap = wxBitmap(ovImg);
                m_overlayBitmapScaled = wxBitmap();
                m_overlayScaledW = -1;
                m_overlayScaledH = -1;
                m_overlayDirty = false;
            }

            // Scale overlay to current draw size and draw it on top
            if (m_overlayBitmap.IsOk())
            {
                if (!m_overlayBitmapScaled.IsOk() || m_overlayScaledW != dw || m_overlayScaledH != dh)
                {
                    wxImage oi = m_overlayBitmap.ConvertToImage();
                    m_overlayBitmapScaled = wxBitmap(oi.Scale(dw, dh, wxIMAGE_QUALITY_NEAREST));
                    m_overlayScaledW = dw;
                    m_overlayScaledH = dh;
                }

                dc.DrawBitmap(m_overlayBitmapScaled.IsOk() ? m_overlayBitmapScaled : m_overlayBitmap, x, y, true);
            }
        }

        // Territory labels directly on the map (replacement for the temporary button grid).
        // Prefer centroids computed from CLK (exact), fallback to LEVEL_XX.DEF "strategic_x/y".
        {
            dc.SetFont(m_fontText);

            // Heuristic: many DEFs store strategic_x/y in a 0..255 logical space (not pixel coords).
            int maxSX = 0, maxSY = 0;
            for (const auto& t : m_level.territories)
            {
                maxSX = std::max(maxSX, t.strategic_x);
                maxSY = std::max(maxSY, t.strategic_y);
            }
            const bool defLooksLike256 =
                (maxSX > 0 && maxSY > 0 && maxSX <= 255 && maxSY <= 255 && (bw > 255 || bh > 255));

            auto getPx = [&](const LevelTerritory& t, int& px, int& py) -> bool
                {
                    // 1) Exact centroid from CLK
                    auto it = m_territoryCentroids.find(t.id);
                    if (it != m_territoryCentroids.end())
                    {
                        px = it->second.x;
                        py = it->second.y;
                        return true;
                    }

                    // 2) Fallback: DEF point
                    if (t.strategic_x <= 0 || t.strategic_y <= 0)
                        return false;

                    if (defLooksLike256)
                    {
                        px = (int)std::lround(((double)t.strategic_x * (double)bw) / 256.0);
                        py = (int)std::lround(((double)t.strategic_y * (double)bh) / 256.0);
                    }
                    else
                    {
                        px = t.strategic_x;
                        py = t.strategic_y;
                    }
                    return true;
                };

            // Draw all territory IDs.
            for (const auto& t : m_level.territories)
            {
                // In game mode: hide labels for undiscovered territories
                if (m_gameModeEnabled)
                {
                    if (t.id <= 0 || t.id >= (int)m_visibleTerritory.size() || m_visibleTerritory[t.id] == 0)
                        continue;
                }

                int px = 0, py = 0;
                if (!getPx(t, px, py))
                    continue;

                const int tx = x + (int)std::lround((double)px * s);
                const int ty = y + (int)std::lround((double)py * s);

                // In game mode: no text labels (T01, T02...), only markers at centroid
                if (m_gameModeEnabled && !resourcesView)
                {
                    DrawTerritoryMarker(dc, t.id, tx, ty, s);
                    continue;
                }

                wxString label;
                if (resourcesView)
                {
                    // Only show owned territories in Resources view
                    if (std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), t.id) == m_ownedTerritories.end())
                        continue;
                    const auto itR = m_territoryResources.find(t.id);
                    const TerritoryResourceState st = (itR != m_territoryResources.end()) ? itR->second : TerritoryResourceState{};
                    label = wxString::Format("%d (%d)", st.total, st.remaining);
                }
                else
                {
                    label = wxString::Format("T%02d", t.id);
                }

                // Tiny shadow for readability.
                dc.SetTextForeground(m_palette.shadow);
                dc.DrawText(label, tx + 1, ty + 1);
                if (resourcesView)
                {
                    const auto itR2 = m_territoryResources.find(t.id);
                    const TerritoryResourceState st2 = (itR2 != m_territoryResources.end()) ? itR2->second : TerritoryResourceState{};
                    dc.SetTextForeground(st2.remaining <= 0 ? m_palette.inactive : m_palette.text);
                }
                else
                {
                    dc.SetTextForeground(m_palette.text);
                }
                dc.DrawText(label, tx, ty);
            }

            // Simple selection marker at the selected territory point.
            if (m_selectedTerritory > 0)
            {
                const LevelTerritory* sel = nullptr;
                for (const auto& t : m_level.territories)
                {
                    if (t.id == m_selectedTerritory) { sel = &t; break; }
                }

                int px = 0, py = 0;
                if (sel && getPx(*sel, px, py))
                {
                    const int tx = x + (int)std::lround((double)px * s);
                    const int ty = y + (int)std::lround((double)py * s);
                    const int r = std::max(6, (int)std::lround(6.0 * s));

                    dc.SetPen(wxPen(m_palette.heading, 2));
                    dc.SetBrush(*wxTRANSPARENT_BRUSH);
                    dc.DrawCircle(tx, ty, r);
                }
            }
        };
    }
}

void StrategicLevelFrame::OnActivate(wxActivateEvent& ev)
{
    if (ev.GetActive())
        Raise();
    ev.Skip();
}


// ============================================================
// STRATEGIC LEVEL INTEGRATION - Mission Result Handling
// ============================================================

void StrategicLevelFrame::EnsureStrategicIconsLoaded()
{
    if (m_strategicIconsLoaded)
        return;
    m_strategicIconsLoaded = true;

    if (!m_spellData)
        return;

    auto& gres = m_spellData->gres;

    // Load VM_0 .. VM_9 (timeout countdown digits)
    for (int i = 0; i < 10; ++i)
    {
        char name[8];
        std::snprintf(name, sizeof(name), "VM_%d", i);
        SpellGraphicItem* item = gres.GetResource(name);
        if (item)
        {
            wxBitmap* bmp = item->Render(true); // transparent
            if (bmp && bmp->IsOk())
            {
                m_icoVM[i] = *bmp;
                delete bmp;
            }
        }
    }

    // Load LASTTERT (crossed swords for final territory)
    {
        SpellGraphicItem* item = gres.GetResource("LASTTERT");
        if (item)
        {
            wxBitmap* bmp = item->Render(true);
            if (bmp && bmp->IsOk())
            {
                m_icoLastTert = *bmp;
                delete bmp;
            }
        }
    }
}

// Helper: draw a wxBitmap centered at (cx, cy) with optional scaling
static void DrawIconCentered(wxDC& dc, const wxBitmap& bmp, int cx, int cy, double scale)
{
    if (!bmp.IsOk())
        return;

    const int srcW = bmp.GetWidth();
    const int srcH = bmp.GetHeight();
    if (srcW <= 0 || srcH <= 0)
        return;

    const int dstW = std::max(1, (int)std::lround(srcW * scale));
    const int dstH = std::max(1, (int)std::lround(srcH * scale));

    if (dstW == srcW && dstH == srcH)
    {
        // No scaling needed
        dc.DrawBitmap(bmp, cx - srcW / 2, cy - srcH / 2, true);
    }
    else
    {
        wxImage img = bmp.ConvertToImage();
        wxBitmap scaled(img.Scale(dstW, dstH, wxIMAGE_QUALITY_HIGH));
        dc.DrawBitmap(scaled, cx - dstW / 2, cy - dstH / 2, true);
    }
}

void StrategicLevelFrame::DrawTerritoryMarker(wxDC& dc, int territory_id, int x, int y, double scale)
{
    EnsureStrategicIconsLoaded();

    // Scale markers with the map but cap so they don't become huge.
    // VM icons are low-res sprites (designed for 320x200), so they need some
    // scaling on modern displays, but full map zoom (2-3x) is too much.
    const double markerScale = std::clamp(scale, 0.8, 1.6);
    const int baseRadius = 10;
    int radius = static_cast<int>(baseRadius * markerScale);
    if (radius < 6) radius = 6;

    bool isOwned = std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), territory_id) 
                   != m_ownedTerritories.end();

    bool isFinal = IsFinalTerritory(territory_id);
    int timeoutRemaining = GetTerritoryTimeoutRemaining(territory_id);

    // LASTTERT is the story/final-territory symbol. Counter-attacks on
    // friendly sectors were never marked with it in the DOS strategic map.
    if (isFinal && !isOwned)
    {
        // LASTTERT - crossed swords icon for the final territory
        if (m_icoLastTert.IsOk())
        {
            DrawIconCentered(dc, m_icoLastTert, x, y, markerScale);
        }
        else
        {
            // Fallback: primitive crossed lines
            dc.SetPen(wxPen(wxColour(200, 50, 50), 2));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            int len = radius;
            dc.DrawLine(x - len, y - len, x + len, y + len);
            dc.DrawLine(x + len, y - len, x - len, y + len);
            int handleR = radius / 3;
            dc.DrawCircle(x - len, y - len, handleR);
            dc.DrawCircle(x + len, y - len, handleR);
        }
    }
    else if (timeoutRemaining > 0 && !isOwned)
    {
        // VM_0..VM_9 are individual, variable-width retail glyphs.  Compose
        // all decimal places (e.g. Time(10) -> VM_1 + VM_0), centered over the
        // territory.  Never clamp a real countdown to the graphic for 9.
        std::array<int, 10> digitWidths{};
        for (int digit = 0; digit < 10; ++digit)
        {
            if (m_icoVM[digit].IsOk())
                digitWidths[digit] = std::max(1,
                    static_cast<int>(std::lround(m_icoVM[digit].GetWidth() * markerScale)));
        }
        const int digitGap = std::max(1, static_cast<int>(std::lround(markerScale)));
        const auto glyphs = spellcross_strategy::LayoutCountdownDigits(
            timeoutRemaining, digitWidths, digitGap);
        if (!glyphs.empty())
        {
            for (const auto& glyph : glyphs)
                DrawIconCentered(dc, m_icoVM[glyph.digit],
                    x + glyph.x_offset + glyph.scaled_width / 2, y, markerScale);
        }
        else
        {
            // Fallback: draw number as text with colored circle
            wxColour color;
            if (timeoutRemaining <= 2)
                color = wxColour(255, 50, 50);
            else if (timeoutRemaining <= 5)
                color = wxColour(255, 165, 0);
            else
                color = wxColour(255, 255, 100);

            dc.SetPen(wxPen(color, 2));
            dc.SetBrush(wxBrush(color, wxBRUSHSTYLE_TRANSPARENT));
            dc.DrawCircle(x, y, radius);

            dc.SetTextForeground(color);
            wxFont font(wxFontInfo(radius).Bold());
            dc.SetFont(font);

            wxString num = wxString::Format("%d", timeoutRemaining);
            wxSize textSize = dc.GetTextExtent(num);
            dc.DrawText(num, x - textSize.x / 2, y - textSize.y / 2);
        }
    }
    // else: visible but not owned, no special state — no marker drawn
}

