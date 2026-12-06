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
#include "level_original_ui_internal.h"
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

using spellcross_level_detail::kCleanUiMargin;
using spellcross_level_detail::kStrategicScreenW;
using spellcross_level_detail::kCleanUiGap;
using spellcross_level_detail::kCleanSidebarWidth;
using spellcross_level_detail::BindStrategicScreenSlice;
using spellcross_level_detail::CreateStrategicButton;
using spellcross_level_detail::RetailOriginalText;
using spellcross_level_detail::BundledDataDir;
using spellcross_level_detail::ParseJsonStringField;
using spellcross_level_detail::trim;
using spellcross_level_detail::to_upper;
using spellcross_level_detail::to_lower;
using spellcross_level_detail::GetStrategicSaveSlotPath;
using spellcross_level_detail::PeekStrategicSaveSummary;
using spellcross_level_detail::GetStrategicStatePath;
using spellcross_level_detail::FindPreviousLevelSavePath;
using spellcross_level_detail::ChooseStartTerritories_NoBriefing;
using spellcross_level_detail::kMapChromeH;
using spellcross_level_detail::LocalizedOriginalRankAbbrev;
using spellcross_level_detail::ParseJsonIntField;
using spellcross_level_detail::BindListGridOverlay;
using spellcross_level_detail::kResourcesMetaTerritoryId;
using spellcross_level_detail::GetStableBaseDir;
using spellcross_level_detail::StrategicLevelNumberFromPath;
using spellcross_level_detail::kStrategicScreenH;
using spellcross_level_detail::kMapChromeW;
using spellcross_level_detail::kCleanButtonHeight;
using spellcross_level_detail::MakeHierarchyPoolDropTarget;

using spellcross_level_detail::kMapViewportX;
using spellcross_level_detail::kMapViewportY;
using spellcross_level_detail::kMapViewportW;
using spellcross_level_detail::kMapViewportH;
using spellcross_level_detail::LoadMenuIcon;
using spellcross_level_detail::strategic_english;
using namespace spellcross_original_ui_detail;

void StrategicLevelFrame::OnOriginalStrategicLeftDown(wxMouseEvent& ev)
{
    if (!m_originalStrategicPanel || m_originalStrategicDrawRect.width <= 0 ||
        m_originalStrategicDrawRect.height <= 0)
    {
        ev.Skip();
        return;
    }

    const wxPoint p = ev.GetPosition();
    if (!m_originalStrategicDrawRect.Contains(p))
        return;

    const int lx = static_cast<int>(
        (static_cast<long long>(p.x - m_originalStrategicDrawRect.x) * StrategicOriginalRenderer::kScreenW) /
        m_originalStrategicDrawRect.width);
    const int ly = static_cast<int>(
        (static_cast<long long>(p.y - m_originalStrategicDrawRect.y) * StrategicOriginalRenderer::kScreenH) /
        m_originalStrategicDrawRect.height);

    auto refreshRestored = [this]()
    {
        m_originalStrategicDirty = true;
        if (m_originalStrategicPanel)
            m_originalStrategicPanel->Refresh();
    };

    // One native drag handler serves all strategic scrollable lists.
    // The arrows are still handled by each screen's existing click logic.
    if (m_originalScrollbarValue && m_originalScrollbarMax > 0)
    {
        const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, m_originalScrollbarHeight};
        const wxRect thumb = OriginalScrollbarThumb(g, *m_originalScrollbarValue,
            m_originalScrollbarMax, m_originalScrollbarVisible);
        if (lx >= g.x + 3 && lx < g.x + 19 &&
            ly >= g.trackY() && ly < g.downY())
        {
            if (thumb.Contains(lx, ly))
            {
                m_originalScrollbarDragging = true;
                m_originalScrollbarDragOffset = ly - thumb.y;
                m_originalStrategicPanel->CaptureMouse();
            }
            else
            {
                *m_originalScrollbarValue = std::clamp(*m_originalScrollbarValue +
                    (ly < thumb.y ? -m_originalScrollbarVisible : m_originalScrollbarVisible),
                    0, m_originalScrollbarMax);
                refreshRestored();
            }
            return;
        }
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Hierarchy)
    {
        // Lower-right turn panel remains live on every restored strategic page.
        if (lx >= 578 && ly >= 420)
        {
            wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_ENDTURN);
            OnEndTurn(dummy);
            refreshRestored();
            return;
        }

        // Restored toolbar: map, hierarchy and unit management stay in the new
        // renderer. Pages not yet restored still fall back to current UI.
        if (lx >= kOriginalToolbarX0 && lx < kOriginalToolbarX1 &&
            ly >= kOriginalToolbarY0 && ly < kOriginalToolbarY0 + kOriginalToolbarCount * kOriginalToolbarPitch)
        {
            const int slot = (ly - kOriginalToolbarY0) / kOriginalToolbarPitch;
            if (slot >= 0 && slot < 9)
            {
                wxCommandEvent dummy(wxEVT_BUTTON, wxID_ANY);
                switch (slot)
                {
                case 0:
                    m_originalStrategicScreen = OriginalStrategicScreen::Map;
                    refreshRestored();
                    return;
                case 1:
                    return;
                case 2:
                    m_originalStrategicScreen = OriginalStrategicScreen::Units;
                    if (m_unitsSelectedUnit < 0 && !m_playerUnits.empty())
                        m_unitsSelectedUnit = 0;
                    if (m_unitsCurrentTab == UNITS_TAB_RECRUIT &&
                        (m_unitsSelectedUpgrade < 0 || m_unitsSelectedUpgrade >= RECRUIT_QUALITY_COUNT))
                        m_unitsSelectedUpgrade = 1;
                    refreshRestored();
                    return;
                case 3:
                    m_originalStrategicScreen = OriginalStrategicScreen::Buy;
                    refreshRestored();
                    return;
                case 4:
                    m_originalStrategicScreen = OriginalStrategicScreen::Research;
                    EnsureResearchLoaded();
                    refreshRestored();
                    return;
                case 5:
                    m_originalStrategicScreen = OriginalStrategicScreen::Info;
                    EnsureResearchLoaded();
                    refreshRestored();
                    return;
                case 6:
                    m_originalStrategicScreen = OriginalStrategicScreen::Resources;
                    refreshRestored();
                    return;
                case 7:
                    m_originalStrategicScreen = OriginalStrategicScreen::Stats;
                    refreshRestored();
                    return;
                case 8:
                    m_originalStrategicScreen = OriginalStrategicScreen::Options;
                    refreshRestored();
                    return;
                default:
                    break;
                }
            }
        }

        // Shared strategic scrollbar: same geometry and arrow direction as MAP.
        {
            const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, 472};
            const int delta = OriginalScrollbarArrowDelta(g, lx, ly);
            if (delta != 0)
            {
                int totalUnitRows = 0;
                for (size_t i = 0; i < m_playerUnits.size(); ++i)
                    if (!IsTemporaryUnitIndex(i))
                        ++totalUnitRows;
                const int maxScroll = spellcross_strategy::HierarchyPoolMaxScroll(
                    totalUnitRows, static_cast<int>(m_playerCommanders.size()),
                    kOriginalHierarchyVisibleRows);
                if (maxScroll > 0)
                {
                    m_originalHierarchyUnitScroll = std::clamp(
                        m_originalHierarchyUnitScroll + delta, 0, maxScroll);
                    refreshRestored();
                }
                return;
            }
        }

        // Clicking the native right-hand pools now selects a concrete unit or
        // commander first; the next click on the tree places that selection.
        // This matches the intended two-step workflow much better than opening
        // a chooser dialog for every single slot.
        {
            struct HierarchyPoolUnitRow
            {
                int playerIndex = -1;
                uint32_t uid = 0;
            };
            RebuildRosterRowUidsFromUnitStates();
            std::vector<HierarchyPoolUnitRow> flatUnits;
            flatUnits.reserve(m_playerUnits.size());
            for (size_t pIdx = 0; pIdx < m_playerUnits.size(); ++pIdx)
            {
                if (IsTemporaryUnitIndex(pIdx))
                    continue;
                HierarchyPoolUnitRow row;
                row.playerIndex = static_cast<int>(pIdx);
                if (pIdx < m_unitStates.size())
                    row.uid = m_unitStates[pIdx].uid;
                flatUnits.push_back(row);
            }

            if (lx >= 420 && lx < 552 && ly >= 27 && ly < 27 + kOriginalHierarchyVisibleRows * 14)
            {
                const int row = (ly - 27) / 14;
                const int flat = m_originalHierarchyUnitScroll + row;
                if (flat >= 0 && flat < static_cast<int>(flatUnits.size()))
                {
                    const auto& picked = flatUnits[static_cast<size_t>(flat)];
                    if (picked.playerIndex >= 0 && picked.playerIndex < static_cast<int>(m_playerUnits.size()))
                    {
                        const wxString display = GetUnitDisplayName(
                            m_playerUnits[static_cast<size_t>(picked.playerIndex)].unit_id);
                        const bool same =
                            m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Unit &&
                            picked.uid != 0 && picked.uid == m_originalHierarchySelectedUnitUid;
                        if (same)
                            ClearOriginalHierarchyPoolSelection();
                        else
                        {
                            ClearOriginalHierarchyPoolSelection();
                            m_originalHierarchyPoolSelectionKind = OriginalHierarchyPoolSelectionKind::Unit;
                            m_originalHierarchySelectedUnitUid = picked.uid;
                            m_originalHierarchySelectedUnitDisplay = display;
                        }
                        refreshRestored();
                    }
                }
                const int commanderRow = flat - static_cast<int>(flatUnits.size()) - 2;
                if (commanderRow >= 0 && commanderRow < static_cast<int>(m_playerCommanders.size()))
                {
                    const auto& commander = m_playerCommanders[static_cast<size_t>(commanderRow)];
                    const bool same =
                        m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Commander &&
                        commander.uid != 0 && commander.uid == m_originalHierarchySelectedCommanderUid;
                    if (same)
                        ClearOriginalHierarchyPoolSelection();
                    else
                    {
                        ClearOriginalHierarchyPoolSelection();
                        m_originalHierarchyPoolSelectionKind = OriginalHierarchyPoolSelectionKind::Commander;
                        m_originalHierarchySelectedCommanderUid = commander.uid;
                        m_originalHierarchySelectedCommanderRank = commander.rank;
                        m_originalHierarchySelectedCommanderName = wxString::FromUTF8(commander.name);
                    }
                    refreshRestored();
                }
                return;
            }
        }

        // Original "Část" switch at the bottom of the hierarchy tree.
        if (wxRect(323, 439, 72, 28).Contains(lx, ly))
        {
            m_originalHierarchyPage = (m_originalHierarchyPage == 1) ? 2 : 1;
            refreshRestored();
            return;
        }

        for (const auto& hs : OriginalHierarchySlotsForPage(m_originalHierarchyPage))
        {
            if (!hs.rect.Contains(lx, ly))
                continue;

            bool handled = false;
            if (m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Commander)
            {
                if (hs.commander)
                    handled = AssignCommanderToHierarchySlot(hs.id,
                        m_originalHierarchySelectedCommanderUid,
                        m_originalHierarchySelectedCommanderRank,
                        m_originalHierarchySelectedCommanderName);
            }
            else if (m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Unit)
            {
                if (!hs.commander)
                    handled = AssignUnitToHierarchySlot(hs.id,
                        m_originalHierarchySelectedUnitUid,
                        m_originalHierarchySelectedUnitDisplay);
            }
            else
            {
                // Occupied tree slots can be picked just like pool rows. Empty
                // slots wait for a selection; ordinary clicks never open a chooser.
                const auto it = m_hierarchySlotIndex.find(hs.id);
                if (it != m_hierarchySlotIndex.end())
                {
                    const HierarchySlot& slot = m_hierarchySlots[it->second];
                    if (hs.commander && slot.commander_uid != 0)
                    {
                        m_originalHierarchyPoolSelectionKind = OriginalHierarchyPoolSelectionKind::Commander;
                        m_originalHierarchySelectedCommanderUid = slot.commander_uid;
                        m_originalHierarchySelectedCommanderRank = slot.rank;
                        m_originalHierarchySelectedCommanderName = wxString::FromUTF8(slot.commander_name);
                    }
                    else if (!hs.commander && slot.unit_uid != 0)
                    {
                        m_originalHierarchyPoolSelectionKind = OriginalHierarchyPoolSelectionKind::Unit;
                        m_originalHierarchySelectedUnitUid = slot.unit_uid;
                        m_originalHierarchySelectedUnitDisplay = slot.unit_display;
                    }
                }
            }

            if (handled)
            {
                ClearOriginalHierarchyPoolSelection();
                SaveStrategicState();
            }
            refreshRestored();
            return;
        }
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Units)
    {
        // End turn stays live on every restored strategic page.
        if (lx >= 578 && ly >= 420)
        {
            wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_ENDTURN);
            OnEndTurn(dummy);
            refreshRestored();
            return;
        }

        // Common original toolbar. Map/Hierarchy/Units remain inside the restored
        // renderer; later pages still use the current implementation until restored.
        if (lx >= kOriginalToolbarX0 && lx < kOriginalToolbarX1 &&
            ly >= kOriginalToolbarY0 && ly < kOriginalToolbarY0 + kOriginalToolbarCount * kOriginalToolbarPitch)
        {
            const int slot = (ly - kOriginalToolbarY0) / kOriginalToolbarPitch;
            wxCommandEvent dummy(wxEVT_BUTTON, wxID_ANY);
            switch (slot)
            {
            case 0:
                m_originalStrategicScreen = OriginalStrategicScreen::Map;
                refreshRestored();
                return;
            case 1:
                m_originalStrategicScreen = OriginalStrategicScreen::Hierarchy;
                refreshRestored();
                return;
            case 2:
                return;
            case 3:
                m_originalStrategicScreen = OriginalStrategicScreen::Buy;
                refreshRestored();
                return;
            case 4:
                m_originalStrategicScreen = OriginalStrategicScreen::Research;
                EnsureResearchLoaded();
                refreshRestored();
                return;
            case 5:
                m_originalStrategicScreen = OriginalStrategicScreen::Info;
                EnsureResearchLoaded();
                refreshRestored();
                return;
            case 6:
                m_originalStrategicScreen = OriginalStrategicScreen::Resources;
                refreshRestored();
                return;
            case 7:
                m_originalStrategicScreen = OriginalStrategicScreen::Stats;
                refreshRestored();
                return;
            case 8:
                m_originalStrategicScreen = OriginalStrategicScreen::Options;
                refreshRestored();
                return;
            default:
                break;
            }
        }

        // The native VMU screen has both pools: permanent/core companies in
        // the upper 2x16 grid and support companies in the lower 2x8 grid.
        // These hit cells follow the physical UNITS.LZ / VMU_SLCT geometry,
        // not the broader semantic rectangles from STRUPG.QH.
        if ((lx >= 16 && lx < 314 && ly >= 11 && ly < 315) ||
            (lx >= 16 && lx < 314 && ly >= 321 && ly < 471))
        {
            std::vector<int> coreUnits;
            std::vector<int> supportUnits;
            for (size_t i = 0; i < m_playerUnits.size(); ++i)
            {
                if (IsTemporaryUnitIndex(i)) supportUnits.push_back(static_cast<int>(i));
                else                         coreUnits.push_back(static_cast<int>(i));
            }

            int pickedIndex = -1;
            if (ly >= 11 && ly < 315 && lx >= 16 && lx < 314)
            {
                const int col = (lx >= 168) ? 1 : 0;
                const int cellX = 16 + col * 152;
                const int row = (ly - 11) / 19;
                const int cellY = 11 + row * 19;
                const int slot = col * 16 + row;
                if (row >= 0 && row < 16 && lx >= cellX && lx < cellX + 146 &&
                    ly >= cellY && ly < cellY + 17 &&
                    slot < static_cast<int>(coreUnits.size()))
                    pickedIndex = coreUnits[static_cast<size_t>(slot)];
            }
            else if (ly >= 321 && ly < 471 && lx >= 16 && lx < 314)
            {
                const int col = (lx >= 168) ? 1 : 0;
                const int cellX = 16 + col * 152;
                const int row = (ly - 321) / 19;
                const int cellY = 321 + row * 19;
                const int slot = col * 8 + row;
                if (row >= 0 && row < 8 && lx >= cellX && lx < cellX + 146 &&
                    ly >= cellY && ly < cellY + 17 &&
                    slot < static_cast<int>(supportUnits.size()))
                    pickedIndex = supportUnits[static_cast<size_t>(slot)];
            }

            if (pickedIndex >= 0)
            {
                if (static_cast<size_t>(pickedIndex) < m_unitStates.size() &&
                    CancelPendingUnitOperation(static_cast<size_t>(pickedIndex), true))
                {
                    refreshRestored();
                    return;
                }
                m_unitsSelectedUnit = pickedIndex;
                if (m_unitsCurrentTab == UNITS_TAB_RECRUIT &&
                    (m_unitsSelectedUpgrade < 0 || m_unitsSelectedUpgrade >= RECRUIT_QUALITY_COUNT))
                    m_unitsSelectedUpgrade = 1;
                m_unitsSelectedRearmUnitId = -1;
                m_originalUnitsOptionScroll = 0;
                refreshRestored();
                return;
            }
        }

        // Original mode selector hit boxes from STRUPG.QH.
        if (wxRect(346, 235, 58, 14).Contains(lx, ly) ||
            wxRect(346, 247, 58, 14).Contains(lx, ly) ||
            wxRect(346, 262, 58, 14).Contains(lx, ly))
        {
            if (wxRect(346, 235, 58, 14).Contains(lx, ly))
            {
                m_unitsCurrentTab = UNITS_TAB_UPGRADE;
                m_unitsSelectedUpgrade = -1;
            }
            else if (wxRect(346, 247, 58, 14).Contains(lx, ly))
            {
                m_unitsCurrentTab = UNITS_TAB_RECRUIT;
                m_unitsSelectedUpgrade = 1;
            }
            else
            {
                m_unitsCurrentTab = UNITS_TAB_INFO;
                m_unitsSelectedUpgrade = -1;
            }
            m_unitsSelectedRearmUnitId = -1;
            m_originalUnitsOptionScroll = 0;
            refreshRestored();
            return;
        }

        // Upper-right option list uses the same MAP-style scrollbar and hit logic.
        if (m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < static_cast<int>(m_playerUnits.size()))
        {
            const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, 287};
            const int delta = OriginalScrollbarArrowDelta(g, lx, ly);
            if (delta != 0)
            {
                EnsureUpgradeDefsLoaded();
                EnsureResearchLoaded();
                const auto& scrollUnit = m_playerUnits[static_cast<size_t>(m_unitsSelectedUnit)];
                const auto upgrades = GetAvailableUpgradesForUnit(scrollUnit.unit_id);
                int rows = 3;
                for (int id : upgrades)
                {
                    const auto it = m_upgradeDefs.find(id);
                    if (it != m_upgradeDefs.end() && it->second.kind != UpgradeDefRec::Unknown)
                        ++rows;
                }
                if (m_unitsCurrentTab == UNITS_TAB_UPGRADE)
                {
                    const auto rearm = GetAvailableUnitTypesForUpgrade(scrollUnit.unit_id);
                    if (!rearm.empty()) rows += 1 + static_cast<int>(rearm.size());
                }
                const wxRect unitsOptionContent(418, 6, 135, 253);
                const int visible = std::max(1, OriginalStrategicListVisibleRows(
                    m_spellData ? m_spellData->font : nullptr, unitsOptionContent, 8, 14));
                const int maxScroll = std::max(0, rows - visible);
                if (maxScroll > 0)
                {
                    m_originalUnitsOptionScroll = std::clamp(
                        m_originalUnitsOptionScroll + delta, 0, maxScroll);
                    refreshRestored();
                }
                return;
            }
        }

        if (m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < static_cast<int>(m_playerUnits.size()))
        {
            const auto& unit = m_playerUnits[static_cast<size_t>(m_unitsSelectedUnit)];

            // Recruitment choices live in the lower info panel in the original.
            if (m_unitsCurrentTab == UNITS_TAB_RECRUIT && lx >= 347 && lx <= 568 && ly >= 352 && ly < 412)
            {
                const int q = std::clamp((ly - 352) / 19, 0, RECRUIT_QUALITY_COUNT - 1);
                m_unitsSelectedUpgrade = q;
                m_unitsSelectedRearmUnitId = -1;
                refreshRestored();
                return;
            }

            // In Upgrade mode the upper-right grouped list is interactive.
            if (m_unitsCurrentTab == UNITS_TAB_UPGRADE && lx >= 418 && lx < 553 && ly >= 8 && ly < 258)
            {
                EnsureUpgradeDefsLoaded();
                EnsureResearchLoaded();
                const auto upgrades = GetAvailableUpgradesForUnit(unit.unit_id);
                const auto rearm = GetAvailableUnitTypesForUpgrade(unit.unit_id);
                std::vector<std::pair<int,int>> targets; // upgradeId, rearmUnitId; {-1,-1}=heading
                auto appendKind = [&](UpgradeDefRec::Kind kind)
                {
                    targets.push_back({-1,-1});
                    for (int id : upgrades)
                    {
                        const auto it = m_upgradeDefs.find(id);
                        if (it != m_upgradeDefs.end() && it->second.kind == kind)
                            targets.push_back({id,-1});
                    }
                };
                appendKind(UpgradeDefRec::Engine);
                appendKind(UpgradeDefRec::Weapon);
                appendKind(UpgradeDefRec::Armor);
                if (!rearm.empty())
                {
                    targets.push_back({-1,-1});
                    for (int id : rearm) targets.push_back({-1,id});
                }
                const wxRect unitsOptionContent(418, 6, 135, 253);
                const int visible = std::max(1, OriginalStrategicListVisibleRows(
                    m_spellData ? m_spellData->font : nullptr, unitsOptionContent, 8, 14));
                const int maxScroll = std::max(0, static_cast<int>(targets.size()) - visible);
                m_originalUnitsOptionScroll = std::clamp(m_originalUnitsOptionScroll, 0, maxScroll);
                const int idx = m_originalUnitsOptionScroll + (ly - 8) / 14;
                if (idx >= 0 && idx < static_cast<int>(targets.size()))
                {
                    const auto t = targets[static_cast<size_t>(idx)];
                    if (t.first >= 0)
                    {
                        m_unitsSelectedUpgrade = t.first;
                        m_unitsSelectedRearmUnitId = -1;
                        refreshRestored();
                    }
                    else if (t.second >= 0)
                    {
                        m_unitsSelectedRearmUnitId = t.second;
                        m_unitsSelectedUpgrade = -1;
                        refreshRestored();
                    }
                }
                return;
            }
        }

        // Release unit.
        if (wxRect(348, 442, 69, 26).Contains(lx, ly))
        {
            wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_UNITS_ACTION);
            OnUnitsDisband(dummy);
            refreshRestored();
            return;
        }

        // Confirm recruit / upgrade. Info mode is informational and keeps the page open.
        if (wxRect(496, 442, 69, 26).Contains(lx, ly))
        {
            if (m_unitsCurrentTab != UNITS_TAB_INFO)
            {
                wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_UNITS_ACTION);
                OnUnitsAction(dummy);
            }
            refreshRestored();
            return;
        }
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Buy)
    {
        // End turn remains active on the restored purchase page.
        if (lx >= 578 && ly >= 420)
        {
            wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_ENDTURN);
            OnEndTurn(dummy);
            refreshRestored();
            return;
        }

        // Common strategic toolbar. The first four pages now stay entirely in
        // the restored framebuffer; the remaining pages still use current UI.
        if (lx >= kOriginalToolbarX0 && lx < kOriginalToolbarX1 &&
            ly >= kOriginalToolbarY0 && ly < kOriginalToolbarY0 + kOriginalToolbarCount * kOriginalToolbarPitch)
        {
            const int slot = (ly - kOriginalToolbarY0) / kOriginalToolbarPitch;
            wxCommandEvent dummy(wxEVT_BUTTON, wxID_ANY);
            switch (slot)
            {
            case 0:
                m_originalStrategicScreen = OriginalStrategicScreen::Map;
                refreshRestored();
                return;
            case 1:
                m_originalStrategicScreen = OriginalStrategicScreen::Hierarchy;
                refreshRestored();
                return;
            case 2:
                m_originalStrategicScreen = OriginalStrategicScreen::Units;
                if (m_unitsSelectedUnit < 0 && !m_playerUnits.empty())
                    m_unitsSelectedUnit = 0;
                refreshRestored();
                return;
            case 3:
                return;
            case 4:
                m_originalStrategicScreen = OriginalStrategicScreen::Research;
                EnsureResearchLoaded();
                refreshRestored();
                return;
            case 5:
                m_originalStrategicScreen = OriginalStrategicScreen::Info;
                EnsureResearchLoaded();
                refreshRestored();
                return;
            case 6:
                m_originalStrategicScreen = OriginalStrategicScreen::Resources;
                refreshRestored();
                return;
            case 7:
                m_originalStrategicScreen = OriginalStrategicScreen::Stats;
                refreshRestored();
                return;
            case 8:
                m_originalStrategicScreen = OriginalStrategicScreen::Options;
                refreshRestored();
                return;
            default:
                break;
            }
        }

        const auto buyRows = BuildOriginalBuyRows();
        constexpr int buyListY = 10;
        constexpr int buyListRowH = 14;
        const wxRect buyListViewport(418, 6, 135, 281);
        const int buyVisibleRows = OriginalStrategicListVisibleRows(m_spellData ? m_spellData->font : nullptr, buyListViewport, buyListY, buyListRowH);
        const int buyMaxScroll = std::max(0, static_cast<int>(buyRows.size()) - buyVisibleRows);
        m_originalBuyListScroll = std::clamp(m_originalBuyListScroll, 0, buyMaxScroll);

        // Shared MAP-style scrollbar buttons.
        {
            const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, 287};
            const int delta = OriginalScrollbarArrowDelta(g, lx, ly);
            if (delta != 0)
            {
                if (buyMaxScroll > 0)
                {
                    m_originalBuyListScroll = std::clamp(
                        m_originalBuyListScroll + delta, 0, buyMaxScroll);
                    refreshRestored();
                }
                return;
            }
        }

        // Select an available unit/commander. Headings and blank separators are
        // deliberately inert just like the DOS list.
        if (lx >= 418 && lx < 553 && ly >= buyListY && ly < 286)
        {
            const int visible = (ly - buyListY) / buyListRowH;
            const int idx = m_originalBuyListScroll + visible;
            if (visible >= 0 && visible < buyVisibleRows &&
                idx >= 0 && idx < static_cast<int>(buyRows.size()))
            {
                const auto& row = buyRows[static_cast<size_t>(idx)];
                if (row.kind == OriginalBuyRowKind::Unit)
                {
                    m_originalBuySelectedUnitId = row.id;
                    m_originalBuySelectedCommander = -1;
                    refreshRestored();
                }
                else if (row.kind == OriginalBuyRowKind::Commander)
                {
                    m_originalBuySelectedCommander = row.id;
                    m_originalBuySelectedUnitId = -1;
                    refreshRestored();
                }
            }
            return;
        }

        // Native Koupit button.
        if (wxRect(496, 442, 69, 26).Contains(lx, ly))
        {
            EnsureUnitCostsLoaded();
            int maxUnits = 32;
            int maxCommanders = 14;
            GetOriginalBuyLimits(maxUnits, maxCommanders);

            if (m_originalBuySelectedUnitId >= 0)
            {
                int ownedUnits = 0;
                for (size_t i = 0; i < m_playerUnits.size(); ++i)
                    if (!IsTemporaryUnitIndex(i))
                        ++ownedUnits;
                const int cost = GetUnitBuyCost(m_originalBuySelectedUnitId);
                if (!spellcross_strategy::IsStrategicPurchasableUnitType(m_originalBuySelectedUnitId) ||
                    ownedUnits >= maxUnits || cost <= 0 || m_money < cost)
                    return;

                // Keep the per-roster state vector aligned even when the player
                // reaches this page before ever opening Unit Management.
                while (m_unitStates.size() < m_playerUnits.size())
                {
                    UnitInstanceState existingState;
                    existingState.uid = m_nextRosterUid++;
                    m_unitStates.push_back(existingState);
                }

                LevelData::PlayerUnitAdd add;
                add.unit_id = m_originalBuySelectedUnitId;
                add.count = 1;
                add.health = 100;
                add.extra = "-";
                m_playerUnits.push_back(add);

                // The original manual and BUY screen both use a two-turn delay
                // for newly purchased permanent units.
                UnitInstanceState state;
                state.uid = m_nextRosterUid++;
                state.cooldown_turns = 2;
                state.cooldown_reason = 4;
                m_unitStates.push_back(state);
                if (!m_rosterRowUids.empty())
                    m_rosterRowUids.push_back(state.uid);

                m_money -= cost;
            }
            else if (m_originalBuySelectedCommander >= 0 &&
                     m_originalBuySelectedCommander < static_cast<int>(m_availableCommanders.size()))
            {
                if (static_cast<int>(m_playerCommanders.size()) >= maxCommanders)
                    return;
                CommanderRec commander = m_availableCommanders[static_cast<size_t>(m_originalBuySelectedCommander)];
                if (commander.uid == 0)
                    commander.uid = m_nextCommanderUid++;
                m_playerCommanders.push_back(std::move(commander));
                m_availableCommanders.erase(
                    m_availableCommanders.begin() + m_originalBuySelectedCommander);
                m_originalBuySelectedCommander = -1;
            }
            else
            {
                return;
            }

            SaveStrategicState();
            RefreshUI();
            refreshRestored();
            return;
        }
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Research ||
        m_originalStrategicScreen == OriginalStrategicScreen::Info ||
        m_originalStrategicScreen == OriginalStrategicScreen::Resources ||
        m_originalStrategicScreen == OriginalStrategicScreen::Stats ||
        m_originalStrategicScreen == OriginalStrategicScreen::Options)
    {
        // End-turn plate is shared by every strategic page.
        if (lx >= 578 && ly >= 420)
        {
            wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_ENDTURN);
            OnEndTurn(dummy);
            refreshRestored();
            return;
        }

        // Shared nine-button original toolbar. All nine strategic pages now
        // remain inside the restored 640x480 renderer.
        if (lx >= kOriginalToolbarX0 && lx < kOriginalToolbarX1 &&
            ly >= kOriginalToolbarY0 && ly < kOriginalToolbarY0 + kOriginalToolbarCount * kOriginalToolbarPitch)
        {
            const int slot = (ly - kOriginalToolbarY0) / kOriginalToolbarPitch;
            wxCommandEvent dummy(wxEVT_BUTTON, wxID_ANY);
            switch (slot)
            {
            case 0: m_originalStrategicScreen = OriginalStrategicScreen::Map; break;
            case 1: m_originalStrategicScreen = OriginalStrategicScreen::Hierarchy; break;
            case 2:
                m_originalStrategicScreen = OriginalStrategicScreen::Units;
                if (m_unitsSelectedUnit < 0 && !m_playerUnits.empty()) m_unitsSelectedUnit = 0;
                break;
            case 3: m_originalStrategicScreen = OriginalStrategicScreen::Buy; break;
            case 4: m_originalStrategicScreen = OriginalStrategicScreen::Research; EnsureResearchLoaded(); break;
            case 5: m_originalStrategicScreen = OriginalStrategicScreen::Info; EnsureResearchLoaded(); break;
            case 6: m_originalStrategicScreen = OriginalStrategicScreen::Resources; break;
            case 7: m_originalStrategicScreen = OriginalStrategicScreen::Stats; break;
            case 8: m_originalStrategicScreen = OriginalStrategicScreen::Options; break;
            default: return;
            }
            refreshRestored();
            return;
        }

        if (m_originalStrategicScreen == OriginalStrategicScreen::Research)
        {
            EnsureResearchLoaded();
            struct Row { bool heading=false; int index=-1; };
            std::vector<Row> rows;
            wxString lastGroup;
            for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
            {
                const auto& it = m_researchDb[static_cast<size_t>(i)];
                if (!IsResearchAvailable(it)) continue;
                if (it.group != lastGroup)
                {
                    lastGroup = it.group;
                    if (!lastGroup.empty()) rows.push_back({true, -1});
                }
                rows.push_back({false, i});
            }
            constexpr int rowY = 12, rowH = 14;
            const wxRect researchListViewport(417, 12, 136, 464);
            const int visibleRows = OriginalStrategicListVisibleRows(
                m_spellData ? m_spellData->font : nullptr, researchListViewport, rowY, rowH);
            if (lx >= researchListViewport.x && lx < researchListViewport.x + researchListViewport.width &&
                ly >= rowY && ly < std::min(researchListViewport.y + researchListViewport.height, rowY + visibleRows * rowH))
            {
                const int ri = m_originalResearchListScroll + (ly - rowY) / rowH;
                if (ri >= 0 && ri < static_cast<int>(rows.size()) && !rows[static_cast<size_t>(ri)].heading)
                {
                    // Reuse the exact state transition used by the working wx UI.
                    SelectResearchIndex(rows[static_cast<size_t>(ri)].index);
                    m_originalResearchBrowseTextScroll = 0;
                    refreshRestored();
                }
                return;
            }
            // Shared MAP-style list scrollbar.
            const int maxScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
            {
                const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, 472};
                const int delta = OriginalScrollbarArrowDelta(g, lx, ly);
                if (delta != 0)
                {
                    if (maxScroll > 0)
                    {
                        m_originalResearchListScroll = std::clamp(
                            m_originalResearchListScroll + delta, 0, maxScroll);
                        refreshRestored();
                    }
                    return;
                }
            }
            if (wxRect(305, 227, 69, 28).Contains(lx, ly))
            {
                // Native STOP pauses the active project; OK below starts/resumes
                // the currently browsed project through the shared backend.
                if (m_researchAllocPerTurn > 0)
                {
                    m_researchAllocPerTurn = 0;
                    RefreshResearchUI();
                    SaveStrategicState();
                }
                refreshRestored();
                return;
            }
            if (wxRect(305, 438, 69, 28).Contains(lx, ly))
            {
                // The original explicitly requires stopping the current project
                // before another item can be started. While research is running
                // the OK button is disabled/inert (as in the reference screen).
                if (m_researchAllocPerTurn <= 0 && StartResearchIndex(m_researchBrowseIndex))
                {
                    m_originalResearchActiveTextScroll = 0;
                    RefreshResearchUI();
                    SaveStrategicState();
                }
                refreshRestored();
                return;
            }
            return;
        }

        if (m_originalStrategicScreen == OriginalStrategicScreen::Info)
        {
            EnsureResearchLoaded();
            struct Row { bool heading=false; int index=-1; };
            std::vector<Row> rows;
            wxString lastGroup;
            for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
            {
                const auto& it = m_researchDb[static_cast<size_t>(i)];
                if (!IsInfoItemVisible(it)) continue;
                if (it.group != lastGroup)
                {
                    lastGroup = it.group;
                    if (!lastGroup.empty()) rows.push_back({true, -1});
                }
                rows.push_back({false, i});
            }
            constexpr int rowY = 12, rowH = 14;
            const wxRect infoListViewport(417, 7, 136, 467);
            const int visibleRows = OriginalStrategicListVisibleRows(
                m_spellData ? m_spellData->font : nullptr, infoListViewport, rowY, rowH);
            if (lx >= infoListViewport.x && lx < infoListViewport.x + infoListViewport.width &&
                ly >= rowY && ly < std::min(infoListViewport.y + infoListViewport.height, rowY + visibleRows * rowH))
            {
                const int ri = m_originalInfoListScroll + (ly - rowY) / rowH;
                if (ri >= 0 && ri < static_cast<int>(rows.size()) && !rows[static_cast<size_t>(ri)].heading)
                {
                    SelectInfoIndex(rows[static_cast<size_t>(ri)].index);
                    m_originalInfoTextScroll = 0;
                    refreshRestored();
                }
                return;
            }
            const int maxListScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
            {
                const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, 472};
                const int delta = OriginalScrollbarArrowDelta(g, lx, ly);
                if (delta != 0)
                {
                    if (maxListScroll > 0)
                    {
                        m_originalInfoListScroll = std::clamp(
                            m_originalInfoListScroll + delta, 0, maxListScroll);
                        refreshRestored();
                    }
                    return;
                }
            }
            if (wxRect(190, 438, 82, 34).Contains(lx, ly))
            {
                m_originalInfoTextScroll += 3;
                refreshRestored();
                return;
            }
            if (wxRect(280, 438, 88, 34).Contains(lx, ly))
            {
                m_originalInfoTextScroll = std::max(0, m_originalInfoTextScroll - 3);
                refreshRestored();
                return;
            }
            return;
        }

        if (m_originalStrategicScreen == OriginalStrategicScreen::Resources)
        {
            // Native FACTORY.LZ controls.  Keep the generous arrow hit boxes
            // around the original sprites, but do not move them with text.
            if (wxRect(225, 419, 34, 28).Contains(lx, ly))
            {
                SetGlobalResearchAllocation(m_resourcesGlobalResearch - 1);
                SaveStrategicState();
                RefreshResourcesPage();
                refreshRestored();
                return;
            }
            if (wxRect(319, 419, 34, 28).Contains(lx, ly))
            {
                SetGlobalResearchAllocation(m_resourcesGlobalResearch + 1);
                SaveStrategicState();
                RefreshResourcesPage();
                refreshRestored();
                return;
            }

            // Direct clicks use the exact dynamic slider interior.
            constexpr int meterX = 251, meterY = 422, meterW = 67, meterH = 16;
            if (wxRect(meterX, meterY, meterW, meterH).Contains(lx, ly))
            {
                const int maxResearch = GetCurrentStrategicPointIncome() / 3;
                const int rel = std::clamp(lx - meterX, 0, meterW - 1);
                const int value = maxResearch > 0
                    ? std::clamp((rel * maxResearch + (meterW - 1) / 2) / (meterW - 1), 0, maxResearch)
                    : 0;
                SetGlobalResearchAllocation(value);
                SaveStrategicState();
                RefreshResourcesPage();
                refreshRestored();
                return;
            }

            constexpr int mapX = 99, mapY = 18, mapW = 379, mapH = 259;
            if (lx >= mapX && lx < mapX + mapW && ly >= mapY && ly < mapY + mapH &&
                m_hasClk && m_clkW == mapW && m_clkH == mapH &&
                m_clkValues.size() == static_cast<size_t>(mapW * mapH))
            {
                const int mx = lx - mapX, my = ly - mapY;
                const uint8_t raw = m_clkValues[static_cast<size_t>(my) * mapW + mx];
                const int tid = raw >= 129 ? static_cast<int>(raw) - 128 : static_cast<int>(raw);
                if (tid > 0 && std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid) != m_ownedTerritories.end())
                {
                    m_selectedTerritory = tid;
                    RefreshResourcesPage();
                    refreshRestored();
                }
            }
            return;
        }

        if (m_originalStrategicScreen == OriginalStrategicScreen::Options)
        {
            // Nine native save/load rows inside the STROPT.QH columns.
            // Row 0 is y=22..49 inclusive and rows repeat every 31 px.
            for (int i = 0; i < kOptSaveSlotCount; ++i)
            {
                const int y = kOptLoadColumn.y + i * kOptSaveRowPitch;
                if (ly < y || ly >= y + kOptSaveButtonH)
                    continue;
                const int slot = i + 1;
                if (lx >= kOptLoadColumn.x && lx < kOptLoadColumn.x + kOptLoadColumn.w)
                {
                    LoadStrategicGameFromSlot(slot, false);
                    refreshRestored();
                    return;
                }
                if (lx >= kOptSaveColumn.x && lx < kOptSaveColumn.x + kOptSaveColumn.w)
                {
                    SaveStrategicGameToSlot(slot, false);
                    refreshRestored();
                    return;
                }
            }

            auto sliderPercentFromX = [](int x)
            {
                // 140 px groove x=47..186; 10 px thumb travels x=47..177.
                constexpr int travel = kOptSliderTrackW - kOptSliderThumbW;
                return std::clamp(((x - kOptSliderTrackX) * 100 + travel / 2) / travel, 0, 100);
            };
            auto sliderHit = [&](const OriginalUiRect& track, int current,
                                 const std::function<void(int)>& apply) -> bool
            {
                if (ly < track.y || ly >= track.y + track.h ||
                    lx < track.x || lx >= track.x + track.w)
                    return false;

                int value = current;
                if (lx < kOptSliderTrackX)
                    value = std::max(0, current - 5);
                else if (lx >= kOptSliderTrackX + kOptSliderTrackW)
                    value = std::min(100, current + 5);
                else
                    value = sliderPercentFromX(lx);

                apply(value);
                refreshRestored();
                return true;
            };

            SpellMap* spellMap = m_main ? m_main->GetSpellMap() : nullptr;
            const int gammaPct = std::clamp(static_cast<int>(std::lround(
                ((spellMap ? spellMap->GetGamma() : 1.3) - 0.5) * (100.0 / 1.5))), 0, 100);
            if (sliderHit(kOptGammaTrack, gammaPct, [&](int p) {
                if (spellMap) spellMap->SetGamma(0.5 + p * 0.015);
            })) return;

            const int musicPct = (m_spellData && m_spellData->midi)
                ? std::clamp(static_cast<int>(std::lround(m_spellData->midi->GetVolume() * 100.0)), 0, 100) : 0;
            if (sliderHit(kOptMusicTrack, musicPct, [&](int p) {
                if (m_spellData && m_spellData->midi) m_spellData->midi->SetVolume(p / 100.0);
            })) return;

            const int soundPct = (m_spellData && m_spellData->sounds && m_spellData->sounds->channels)
                ? std::clamp(static_cast<int>(std::lround(m_spellData->sounds->channels->GetVolume() * 100.0)), 0, 100) : 0;
            if (sliderHit(kOptSoundTrack, soundPct, [&](int p) {
                if (m_spellData && m_spellData->sounds && m_spellData->sounds->channels)
                    m_spellData->sounds->channels->SetVolume(p / 100.0);
            })) return;

            // Difficulty selector occupies the original, otherwise-unused
            // tactical-resolution panel.  English data expose the original two
            // engine modes (Normal/Hard); Czech data expose all three.
            if (wxRect(kOptResolution.x, kOptResolution.y, kOptResolution.w, kOptResolution.h).Contains(lx, ly))
            {
                if (!m_main)
                    return;
                const bool englishDifficulty = m_spellData && m_spellData->units && m_spellData->units->IsEnglish();
                SpellMap::GameDifficulty chosen = m_main->GetGameDifficulty();
                bool changed = false;
                if (!englishDifficulty && wxRect(kOptDifficultyEasy.x, kOptDifficultyEasy.y,
                    kOptDifficultyEasy.w, kOptDifficultyEasy.h).Contains(lx, ly))
                {
                    chosen = SpellMap::GameDifficulty::EASY;
                    changed = true;
                }
                else if ((!englishDifficulty && wxRect(kOptDifficultyNormal.x, kOptDifficultyNormal.y,
                             kOptDifficultyNormal.w, kOptDifficultyNormal.h).Contains(lx, ly)) ||
                         ( englishDifficulty && wxRect(kOptDifficultyNormalEn.x, kOptDifficultyNormalEn.y,
                             kOptDifficultyNormalEn.w, kOptDifficultyNormalEn.h).Contains(lx, ly)))
                {
                    chosen = SpellMap::GameDifficulty::NORMAL;
                    changed = true;
                }
                else if ((!englishDifficulty && wxRect(kOptDifficultyHard.x, kOptDifficultyHard.y,
                             kOptDifficultyHard.w, kOptDifficultyHard.h).Contains(lx, ly)) ||
                         ( englishDifficulty && wxRect(kOptDifficultyHardEn.x, kOptDifficultyHardEn.y,
                             kOptDifficultyHardEn.w, kOptDifficultyHardEn.h).Contains(lx, ly)))
                {
                    chosen = SpellMap::GameDifficulty::HARD;
                    changed = true;
                }

                if (changed)
                {
                    m_main->SetGameDifficulty(chosen);
                    SyncDifficultyMenu();
                    SaveStrategicState();
                    refreshRestored();
                }
                return;
            }

            if (wxRect(kOptQuickHelp.x, kOptQuickHelp.y, kOptQuickHelp.w, kOptQuickHelp.h).Contains(lx, ly))
            {
                if (wxRect(kOptQuickOn.x, kOptQuickOn.y, kOptQuickOn.w, kOptQuickOn.h).Contains(lx, ly))
                    m_originalQuickHelp = true;
                else if (wxRect(kOptQuickOff.x, kOptQuickOff.y, kOptQuickOff.w, kOptQuickOff.h).Contains(lx, ly))
                    m_originalQuickHelp = false;
                else
                    return;
                refreshRestored();
                return;
            }

            // STROPT.QH #3: Exit saves the active campaign for Continue.
            if (wxRect(kOptExit.x, kOptExit.y, kOptExit.w, kOptExit.h).Contains(lx, ly))
            {
                if (m_main)
                    m_main->RequestApplicationExit();
                else
                    Close(true);
            return;
            }
            return;
        }

        // Statistics is informational; toolbar and end-turn are its only controls.
        return;
    }

    // MAP list uses the same clickable scrollbar as every other strategic list.
    {
        const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, 429};
        const int delta = OriginalScrollbarArrowDelta(g, lx, ly);
        if (delta != 0)
        {
            const int totalRows = static_cast<int>(m_rosterRowUids.size());
            const int unitRowsY = kOriginalUnitRowsY +
                static_cast<int>(GetActiveFormationCommanderUids().size()) * kOriginalUnitRowH;
            const int visibleRows = std::max(1, (432 - unitRowsY) / kOriginalUnitRowH);
            const int maxScroll = std::max(0, totalRows - visibleRows);
            if (maxScroll > 0)
            {
                m_originalUnitScroll = std::clamp(m_originalUnitScroll + delta, 0, maxScroll);
                refreshRestored();
            }
            return;
        }
    }

    // Mission-unit controls in the original centre list.
    if (lx >= 420 && lx <= 553 && ly >= 23 && ly < 39)
    {
        m_selectedUnitsForMission.clear();
        for (uint32_t uid : m_rosterRowUids)
            if (uid != 0 && !IsRosterUidOnCooldown(uid))
                m_selectedUnitsForMission.insert(uid);
        RefreshUI();
        refreshRestored();
        return;
    }
    if (lx >= 420 && lx <= 553 && ly >= 39 && ly < 56)
    {
        m_selectedUnitsForMission.clear();
        m_selectedCommandersForMission.clear();
        RefreshUI();
        refreshRestored();
        return;
    }

    const std::vector<uint32_t> activeFormationCommanders = GetActiveFormationCommanderUids();

    // Original "Special" shortcuts: each active commander selects/deselects
    // the complete functional formation under that commander.
    const int specialStartY = 57;
    const int specialEndY = specialStartY + static_cast<int>(activeFormationCommanders.size()) * kOriginalUnitRowH;
    if (lx >= 420 && lx <= 553 && ly >= specialStartY && ly < specialEndY)
    {
        const int row = (ly - specialStartY) / kOriginalUnitRowH;
        if (row >= 0 && row < static_cast<int>(activeFormationCommanders.size()))
        {
            ToggleCommanderFormationForMission(activeFormationCommanders[(size_t)row]);
            refreshRestored();
        }
        return;
    }

    const int unitRowsY = kOriginalUnitRowsY + static_cast<int>(activeFormationCommanders.size()) * kOriginalUnitRowH;
    const int visibleUnitRows = std::max(1, (432 - unitRowsY) / kOriginalUnitRowH);

    // Click a visible unit row to toggle it for the next attack.
    if (lx >= 420 && lx <= 553 && ly >= unitRowsY &&
        ly < unitRowsY + visibleUnitRows * kOriginalUnitRowH)
    {
        const int visibleRow = (ly - unitRowsY) / kOriginalUnitRowH;
        const int flatRow = m_originalUnitScroll + visibleRow;
        if (flatRow >= 0 && flatRow < static_cast<int>(m_rosterRowUids.size()))
        {
            const uint32_t uid = m_rosterRowUids[static_cast<size_t>(flatRow)];
            if (uid && !IsRosterUidOnCooldown(uid))
            {
                if (m_selectedUnitsForMission.count(uid))
                    m_selectedUnitsForMission.erase(uid);
                else
                    m_selectedUnitsForMission.insert(uid);

                // A manual per-company change means any commander shortcut that
                // no longer has its whole formation selected must stop showing
                // as selected in the Special section.
                for (auto it = m_selectedCommandersForMission.begin(); it != m_selectedCommandersForMission.end(); )
                {
                    bool complete = true;
                    for (uint32_t member : GetUnitsUnderCommander(*it))
                    {
                        if (!IsRosterUidOnCooldown(member) && m_selectedUnitsForMission.count(member) == 0)
                        {
                            complete = false;
                            break;
                        }
                    }
                    if (!complete) it = m_selectedCommandersForMission.erase(it);
                    else ++it;
                }
                RefreshUI();
                refreshRestored();
            }
        }
        return;
    }

    // Attack / cancel.
    if (ly >= kOriginalAttackY && ly < kOriginalAttackY + kOriginalButtonH)
    {
        if (lx >= kOriginalAttackX && lx < kOriginalAttackX + kOriginalButtonW)
        {
            wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_LAUNCH);
            OnLaunch(dummy);
            return;
        }
        if (lx >= kOriginalCancelX && lx < kOriginalCancelX + kOriginalButtonW)
        {
            m_selectedUnitsForMission.clear();
            m_selectedCommandersForMission.clear();
            RefreshUI();
            refreshRestored();
            return;
        }
    }

    // End turn panel in the lower-right corner.
    if (lx >= 578 && ly >= 420)
    {
        wxCommandEvent dummy(wxEVT_BUTTON, ID_BTN_ENDTURN);
        OnEndTurn(dummy);
        refreshRestored();
        return;
    }

    // Right-hand original toolbar. Map, hierarchy and unit management are now
    // restored; later pages deliberately fall back to the current UI.
    if (lx >= kOriginalToolbarX0 && lx < kOriginalToolbarX1 &&
            ly >= kOriginalToolbarY0 && ly < kOriginalToolbarY0 + kOriginalToolbarCount * kOriginalToolbarPitch)
    {
        const int slot = (ly - kOriginalToolbarY0) / kOriginalToolbarPitch;
        if (slot >= 0 && slot < 9)
        {
            wxCommandEvent dummy(wxEVT_BUTTON, wxID_ANY);
            switch (slot)
            {
            case 0: // strategic map - already here
                return;
            case 1:
                m_originalStrategicScreen = OriginalStrategicScreen::Hierarchy;
                refreshRestored();
                return;
            case 2:
                m_originalStrategicScreen = OriginalStrategicScreen::Units;
                if (m_unitsSelectedUnit < 0 && !m_playerUnits.empty())
                    m_unitsSelectedUnit = 0;
                if (m_unitsCurrentTab == UNITS_TAB_RECRUIT &&
                    (m_unitsSelectedUpgrade < 0 || m_unitsSelectedUpgrade >= RECRUIT_QUALITY_COUNT))
                    m_unitsSelectedUpgrade = 1;
                refreshRestored();
                return;
            case 3:
                m_originalStrategicScreen = OriginalStrategicScreen::Buy;
                refreshRestored();
                return;
            case 4:
                m_originalStrategicScreen = OriginalStrategicScreen::Research;
                EnsureResearchLoaded();
                refreshRestored();
                return;
            case 5:
                m_originalStrategicScreen = OriginalStrategicScreen::Info;
                EnsureResearchLoaded();
                refreshRestored();
                return;
            case 6:
                m_originalStrategicScreen = OriginalStrategicScreen::Resources;
                refreshRestored();
                return;
            case 7:
                m_originalStrategicScreen = OriginalStrategicScreen::Stats;
                refreshRestored();
                return;
            case 8:
                m_originalStrategicScreen = OriginalStrategicScreen::Options;
                refreshRestored();
                return;
            default:
                break;
            }
        }
    }

    // Map territory hit-test via the original LEVEL_XX.CLK mask.
    if (!m_hasClk || m_clkValues.empty())
        return;

    const int mx = lx - StrategicOriginalRenderer::kMapX;
    const int my = ly - StrategicOriginalRenderer::kMapY;
    if (mx < 0 || my < 0 || mx >= StrategicOriginalRenderer::kMapW || my >= StrategicOriginalRenderer::kMapH)
        return;
    if (m_clkW != StrategicOriginalRenderer::kMapW || m_clkH != StrategicOriginalRenderer::kMapH ||
        static_cast<std::size_t>(m_clkW) * m_clkH != m_clkValues.size())
        return;

    const std::uint8_t raw = m_clkValues[static_cast<std::size_t>(my) * m_clkW + mx];
    if (!raw)
        return;
    const int decoded = raw >= 129 ? static_cast<int>(raw) - 128 : static_cast<int>(raw);

    int chosen = decoded;
    bool direct = false;
    for (const auto& t : m_level.territories)
        if (t.id == chosen) { direct = true; break; }
    if (!direct)
    {
        const std::size_t idx = decoded > 0 ? static_cast<std::size_t>(decoded - 1) : m_level.territories.size();
        if (idx >= m_level.territories.size())
            return;
        chosen = m_level.territories[idx].id;
    }

    if (m_gameModeEnabled &&
        (chosen <= 0 || chosen >= static_cast<int>(m_visibleTerritory.size()) || !m_visibleTerritory[chosen]))
        return;

    SelectTerritoryById(chosen);
    refreshRestored();
}

void StrategicLevelFrame::OnOriginalStrategicRightDown(wxMouseEvent& ev)
{
    // Hierarchy uses RMB to remove the clicked assignment. Resources uses it
    // for 10x allocation steps; other strategic screens retain their handlers.
    if ((m_originalStrategicScreen != OriginalStrategicScreen::Resources &&
         m_originalStrategicScreen != OriginalStrategicScreen::Hierarchy) ||
        !m_originalStrategicPanel || m_originalStrategicDrawRect.width <= 0 ||
        m_originalStrategicDrawRect.height <= 0)
    {
        ev.Skip();
        return;
    }

    const wxPoint p = ev.GetPosition();
    if (!m_originalStrategicDrawRect.Contains(p))
    {
        ev.Skip();
        return;
    }

    const int lx = static_cast<int>(
        (static_cast<long long>(p.x - m_originalStrategicDrawRect.x) * StrategicOriginalRenderer::kScreenW) /
        m_originalStrategicDrawRect.width);
    const int ly = static_cast<int>(
        (static_cast<long long>(p.y - m_originalStrategicDrawRect.y) * StrategicOriginalRenderer::kScreenH) /
        m_originalStrategicDrawRect.height);

    if (m_originalStrategicScreen == OriginalStrategicScreen::Hierarchy)
    {
        for (const auto& hs : OriginalHierarchySlotsForPage(m_originalHierarchyPage))
        {
            if (!hs.rect.Contains(lx, ly))
                continue;
            ClearHierarchySlot(hs.id);
            ClearOriginalHierarchyPoolSelection();
            SaveStrategicState();
            m_originalStrategicDirty = true;
            m_originalStrategicPanel->Refresh();
            return;
        }
        ClearOriginalHierarchyPoolSelection();
        m_originalStrategicDirty = true;
        m_originalStrategicPanel->Refresh();
        return;
    }

    int delta = 0;
    if (wxRect(225, 419, 34, 28).Contains(lx, ly)) delta = -10;
    if (wxRect(319, 419, 34, 28).Contains(lx, ly)) delta = +10;
    if (delta == 0)
    {
        ev.Skip();
        return;
    }

    SetGlobalResearchAllocation(m_resourcesGlobalResearch + delta);
    SaveStrategicState();
    RefreshResourcesPage();
    m_originalStrategicDirty = true;
    m_originalStrategicPanel->Refresh();
}

void StrategicLevelFrame::OnOriginalStrategicMouseWheel(wxMouseEvent& ev)
{
    if (!m_originalStrategicPanel || m_originalStrategicDrawRect.width <= 0 ||
        m_originalStrategicDrawRect.height <= 0)
    {
        ev.Skip();
        return;
    }

    const wxPoint p = ev.GetPosition();
    if (!m_originalStrategicDrawRect.Contains(p))
    {
        ev.Skip();
        return;
    }

    const int lx = static_cast<int>(
        (static_cast<long long>(p.x - m_originalStrategicDrawRect.x) * StrategicOriginalRenderer::kScreenW) /
        m_originalStrategicDrawRect.width);
    const int ly = static_cast<int>(
        (static_cast<long long>(p.y - m_originalStrategicDrawRect.y) * StrategicOriginalRenderer::kScreenH) /
        m_originalStrategicDrawRect.height);
    const int rotation = ev.GetWheelRotation();
    const int delta = ev.GetWheelDelta() ? ev.GetWheelDelta() : 120;
    int steps = rotation / delta;
    if (steps == 0)
        steps = rotation > 0 ? 1 : -1;

    if (m_originalStrategicScreen == OriginalStrategicScreen::Hierarchy)
    {
        if (lx < 418 || lx >= 575 || ly < 6 || ly >= 474)
        {
            ev.Skip();
            return;
        }
        int totalRows = 0;
        for (size_t i = 0; i < m_playerUnits.size(); ++i)
            if (!IsTemporaryUnitIndex(i))
                ++totalRows;
        const int maxScroll = spellcross_strategy::HierarchyPoolMaxScroll(
            totalRows, static_cast<int>(m_playerCommanders.size()),
            kOriginalHierarchyVisibleRows);
        if (maxScroll <= 0)
            return;
        m_originalHierarchyUnitScroll = std::clamp(
            m_originalHierarchyUnitScroll - steps * 3, 0, maxScroll);
        m_originalStrategicDirty = true;
        m_originalStrategicPanel->Refresh();
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Units)
    {
        // Upper-right upgrade/re-arm list has its own original scrollbar.
        if (lx >= 418 && lx < 575 && ly >= 6 && ly < 287 &&
            m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < static_cast<int>(m_playerUnits.size()))
        {
            EnsureUpgradeDefsLoaded();
            EnsureResearchLoaded();
            const auto& u = m_playerUnits[static_cast<size_t>(m_unitsSelectedUnit)];
            const auto upgrades = GetAvailableUpgradesForUnit(u.unit_id);
            int rows = 3; // Motory, Zbrane, Obrana headings
            for (int id : upgrades)
            {
                const auto it = m_upgradeDefs.find(id);
                if (it != m_upgradeDefs.end() && it->second.kind != UpgradeDefRec::Unknown)
                    ++rows;
            }
            if (m_unitsCurrentTab == UNITS_TAB_UPGRADE)
            {
                const auto rearm = GetAvailableUnitTypesForUpgrade(u.unit_id);
                if (!rearm.empty()) rows += 1 + static_cast<int>(rearm.size());
            }
            const wxRect unitsOptionContent(418, 6, 135, 253);
            const int visible = std::max(1, OriginalStrategicListVisibleRows(
                m_spellData ? m_spellData->font : nullptr, unitsOptionContent, 8, 14));
            const int maxScroll = std::max(0, rows - visible);
            if (maxScroll > 0)
            {
                m_originalUnitsOptionScroll = std::clamp(m_originalUnitsOptionScroll - steps * 3, 0, maxScroll);
                m_originalStrategicDirty = true;
                m_originalStrategicPanel->Refresh();
            }
            return;
        }

        // Both permanent (2x16) and support (2x8) company pools are fixed
        // native grids with no roster scrollbar. Only the upper-right upgrade
        // list scrolls on this screen.
        ev.Skip();
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Buy)
    {
        if (lx < 418 || lx >= 575 || ly < 6 || ly >= 287)
        {
            ev.Skip();
            return;
        }
        const auto rows = BuildOriginalBuyRows();
        const wxRect buyListViewport(418, 6, 135, 281);
        const int visibleRows = OriginalStrategicListVisibleRows(
            m_spellData ? m_spellData->font : nullptr, buyListViewport, 10, 14);
        const int maxScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
        if (maxScroll <= 0)
            return;
        m_originalBuyListScroll = std::clamp(
            m_originalBuyListScroll - steps * 3, 0, maxScroll);
        m_originalStrategicDirty = true;
        m_originalStrategicPanel->Refresh();
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Research)
    {
        EnsureResearchLoaded();

        // Right-hand research browser list.
        if (lx >= 418 && lx < 575 && ly >= 6 && ly < 426)
        {
            int rows = 0;
            wxString lastGroup;
            for (const auto& it : m_researchDb)
            {
                if (!IsResearchAvailable(it)) continue;
                if (it.group != lastGroup) { lastGroup = it.group; if (!lastGroup.empty()) ++rows; }
                ++rows;
            }
            const wxRect researchListViewport(417, 12, 136, 464);
            const int visibleRows = OriginalStrategicListVisibleRows(
                m_spellData ? m_spellData->font : nullptr, researchListViewport, 12, 14);
            const int maxScroll = std::max(0, rows - visibleRows);
            if (maxScroll > 0)
            {
                m_originalResearchListScroll = std::clamp(
                    m_originalResearchListScroll - steps * 3, 0, maxScroll);
                m_originalStrategicDirty = true;
                m_originalStrategicPanel->Refresh();
            }
            return;
        }

        // Upper active-project description window.
        if (lx >= 19 && lx < 376 && ly >= 73 && ly < 203 && m_spellData && m_spellData->font)
        {
            wxString body;
            if (m_researchActiveIndex >= 0 && m_researchActiveIndex < static_cast<int>(m_researchDb.size()))
            {
                const auto& cur = m_researchDb[static_cast<size_t>(m_researchActiveIndex)];
                body = cur.brief.empty() ? cur.info : cur.brief;
            }
            const auto lines = OriginalWrapText(m_spellData->font, body, 356, 200);
            const int maxScroll = std::max(0, static_cast<int>(lines.size()) - 9);
            if (maxScroll > 0)
            {
                m_originalResearchActiveTextScroll = std::clamp(
                    m_originalResearchActiveTextScroll - steps * 3, 0, maxScroll);
                m_originalStrategicDirty = true;
                m_originalStrategicPanel->Refresh();
            }
            return;
        }

        // Lower browsed-item description window.
        if (lx >= 19 && lx < 378 && ly >= 286 && ly < 416 && m_spellData && m_spellData->font)
        {
            wxString body;
            if (m_researchBrowseIndex >= 0 && m_researchBrowseIndex < static_cast<int>(m_researchDb.size()))
            {
                const auto& cur = m_researchDb[static_cast<size_t>(m_researchBrowseIndex)];
                body = cur.info.empty() ? cur.brief : cur.info;
            }
            const auto lines = OriginalWrapText(m_spellData->font, body, 356, 200);
            const int maxScroll = std::max(0, static_cast<int>(lines.size()) - 9);
            if (maxScroll > 0)
            {
                m_originalResearchBrowseTextScroll = std::clamp(
                    m_originalResearchBrowseTextScroll - steps * 3, 0, maxScroll);
                m_originalStrategicDirty = true;
                m_originalStrategicPanel->Refresh();
            }
            return;
        }

        ev.Skip();
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Info)
    {
        EnsureResearchLoaded();
        if (lx >= 418 && lx < 575 && ly >= 6 && ly < 446)
        {
            int rows = 0;
            wxString lastGroup;
            for (const auto& it : m_researchDb)
            {
                if (!IsInfoItemVisible(it)) continue;
                if (it.group != lastGroup) { lastGroup = it.group; if (!lastGroup.empty()) ++rows; }
                ++rows;
            }
            const wxRect infoListViewport(417, 7, 136, 467);
            const int visibleRows = OriginalStrategicListVisibleRows(
                m_spellData ? m_spellData->font : nullptr, infoListViewport, 12, 14);
            const int maxScroll = std::max(0, rows - visibleRows);
            if (maxScroll > 0)
            {
                m_originalInfoListScroll = std::clamp(m_originalInfoListScroll - steps * 3, 0, maxScroll);
                m_originalStrategicDirty = true;
                m_originalStrategicPanel->Refresh();
            }
            return;
        }
        if (lx >= 6 && lx < 412 && ly >= 8 && ly < 438 && m_spellData && m_spellData->font)
        {
            wxString body;
            if (m_infoBrowseIndex >= 0 && m_infoBrowseIndex < static_cast<int>(m_researchDb.size()))
            {
                const auto& cur = m_researchDb[static_cast<size_t>(m_infoBrowseIndex)];
                body = cur.info.empty() ? cur.brief : cur.info;
            }
            const auto lines = OriginalWrapText(m_spellData->font, body, 374, 200);
            const int maxScroll = std::max(0, static_cast<int>(lines.size()) - 29);
            if (maxScroll > 0)
            {
                m_originalInfoTextScroll = std::clamp(m_originalInfoTextScroll - steps * 3, 0, maxScroll);
                m_originalStrategicDirty = true;
                m_originalStrategicPanel->Refresh();
            }
            return;
        }
        ev.Skip();
        return;
    }

    if (m_originalStrategicScreen == OriginalStrategicScreen::Resources ||
        m_originalStrategicScreen == OriginalStrategicScreen::Stats ||
        m_originalStrategicScreen == OriginalStrategicScreen::Options)
    {
        ev.Skip();
        return;
    }

    // The native lower-left briefing frame scrolls independently of the roster.
    if (m_originalStrategicScreen == OriginalStrategicScreen::Map &&
        lx >= 22 && lx < 396 && ly >= 326 && ly < 456 &&
        m_spellData && m_spellData->font)
    {
        const wxString briefing = OriginalCleanBriefing(m_originalBriefingText);
        const auto lines = OriginalWrapText(m_spellData->font, briefing, 356, 4096);
        const int maxScroll = std::max(0, static_cast<int>(lines.size()) - 9);
        m_originalBriefingScroll = std::clamp(m_originalBriefingScroll - steps * 3, 0, maxScroll);
        m_originalStrategicDirty = true;
        m_originalStrategicPanel->Refresh();
        return;
    }

    if (m_originalStrategicScreen != OriginalStrategicScreen::Map ||
        lx < 416 || lx > 574 || ly < 55 || ly > 432)
    {
        ev.Skip();
        return;
    }

    const int totalRows = static_cast<int>(m_rosterRowUids.size());
    const int unitRowsY = kOriginalUnitRowsY +
        static_cast<int>(GetActiveFormationCommanderUids().size()) * kOriginalUnitRowH;
    const int visibleUnitRows = std::max(1, (432 - unitRowsY) / kOriginalUnitRowH);
    const int maxScroll = std::max(0, totalRows - visibleUnitRows);
    if (maxScroll <= 0)
        return;

    m_originalUnitScroll = std::clamp(m_originalUnitScroll - steps * 3, 0, maxScroll);
    m_originalStrategicDirty = true;
    m_originalStrategicPanel->Refresh();
}

void StrategicLevelFrame::OnOriginalStrategicMouseMove(wxMouseEvent& ev)
{
    if (!m_originalStrategicPanel || m_originalStrategicDrawRect.width <= 0 ||
        m_originalStrategicDrawRect.height <= 0)
    {
        ev.Skip();
        return;
    }

    const wxPoint p = ev.GetPosition();
    if (m_originalScrollbarDragging && m_originalScrollbarValue)
    {
        const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, m_originalScrollbarHeight};
        const wxRect thumb = OriginalScrollbarThumb(g, *m_originalScrollbarValue,
            m_originalScrollbarMax, m_originalScrollbarVisible);
        const int usableTravel = std::max(1, g.trackH() - thumb.height);
        const int nativeY = static_cast<int>(
            (static_cast<long long>(p.y - m_originalStrategicDrawRect.y) *
                StrategicOriginalRenderer::kScreenH) / m_originalStrategicDrawRect.height);
        const int offset = std::clamp(nativeY - m_originalScrollbarDragOffset -
            g.trackY(), 0, usableTravel);
        const int newScroll = std::clamp(static_cast<int>(
            std::lround(static_cast<double>(offset) * m_originalScrollbarMax / usableTravel)),
            0, m_originalScrollbarMax);
        if (*m_originalScrollbarValue != newScroll)
        {
            *m_originalScrollbarValue = newScroll;
            m_originalStrategicDirty = true;
            m_originalStrategicPanel->Refresh(false);
        }
        return;
    }
    int newToolbar = -1;
    int newAction = -1;
    bool newEndTurn = false;
    int newTerritory = 0;

    if (m_originalStrategicDrawRect.Contains(p))
    {
        const int lx = static_cast<int>(
            (static_cast<long long>(p.x - m_originalStrategicDrawRect.x) * StrategicOriginalRenderer::kScreenW) /
            m_originalStrategicDrawRect.width);
        const int ly = static_cast<int>(
            (static_cast<long long>(p.y - m_originalStrategicDrawRect.y) * StrategicOriginalRenderer::kScreenH) /
            m_originalStrategicDrawRect.height);

        // STRBAR.QH uses 37x24 plates with a 31 px vertical pitch.  Keep the
        // seven-pixel gaps inert just like the original UI.
        if (lx >= 590 && lx < 627 && ly >= 131)
        {
            const int slot = (ly - 131) / kOriginalToolbarPitch;
            const int inSlotY = (ly - 131) % kOriginalToolbarPitch;
            if (slot >= 0 && slot < kOriginalToolbarCount && inSlotY < 24)
                newToolbar = slot;
        }

        newEndTurn = wxRect(587, 431, 47, 44).Contains(lx, ly);

        if (m_originalStrategicScreen == OriginalStrategicScreen::Map)
        {
            if (wxRect(kOriginalAttackX, kOriginalAttackY, kOriginalButtonW, kOriginalButtonH).Contains(lx, ly))
                newAction = 0;
            else if (wxRect(kOriginalCancelX, kOriginalAttackY, kOriginalButtonW, kOriginalButtonH).Contains(lx, ly))
                newAction = 1;

            const int mx = lx - StrategicOriginalRenderer::kMapX;
            const int my = ly - StrategicOriginalRenderer::kMapY;
            if (m_hasClk && mx >= 0 && my >= 0 && mx < m_clkW && my < m_clkH &&
                m_clkValues.size() >= static_cast<size_t>(m_clkW) * m_clkH)
            {
                const std::uint8_t raw = m_clkValues[static_cast<size_t>(my) * m_clkW + mx];
                int tid = raw >= 128 ? static_cast<int>(raw) - 128 : static_cast<int>(raw);
                if (tid > 0)
                {
                    const bool visible = !m_gameModeEnabled ||
                        (tid < static_cast<int>(m_visibleTerritory.size()) && m_visibleTerritory[tid] != 0);
                    const bool owned = std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid)
                        != m_ownedTerritories.end();
                    // The native animated hatch belongs only to revealed enemy
                    // territory; owned and fogged regions stay still.
                    if (visible && !owned)
                        newTerritory = tid;
                }
            }
        }
    }

    if (newToolbar != m_originalToolbarHoverSlot ||
        newAction != m_originalActionHover ||
        newEndTurn != m_originalEndTurnHover ||
        newTerritory != m_hoverTerritory)
    {
        m_originalToolbarHoverSlot = newToolbar;
        m_originalActionHover = newAction;
        m_originalEndTurnHover = newEndTurn;
        m_hoverTerritory = newTerritory;
        m_originalStrategicDirty = true;
        m_originalStrategicPanel->Refresh(false);
    }

    ev.Skip();
}

void StrategicLevelFrame::OnOriginalStrategicMouseLeave(wxMouseEvent& ev)
{
    const bool changed = m_originalToolbarHoverSlot != -1 || m_originalActionHover != -1 ||
        m_originalEndTurnHover || m_hoverTerritory != 0;
    m_originalToolbarHoverSlot = -1;
    m_originalActionHover = -1;
    m_originalEndTurnHover = false;
    m_hoverTerritory = 0;
    if (changed && m_originalStrategicPanel)
    {
        m_originalStrategicDirty = true;
        m_originalStrategicPanel->Refresh(false);
    }
    ev.Skip();
}

void StrategicLevelFrame::OnOriginalStrategicAnimTimer(wxTimerEvent&)
{
    if (!m_originalStrategicUi || !m_originalStrategicPanel)
        return;

    bool repaint = false;

    // Original DOS end-turn hover is a horizontal wipe, not an alternating
    // two-frame blink.  At 60 ms and 4 px/tick the 41 px sprite takes about
    // 0.66 s to open/close, matching the supplied original-game video.
    const int endTurnTarget = m_originalEndTurnHover ? 41 : 0;
    if (m_originalEndTurnReveal != endTurnTarget)
    {
        if (m_originalEndTurnReveal < endTurnTarget)
            m_originalEndTurnReveal = std::min(endTurnTarget, m_originalEndTurnReveal + 4);
        else
            m_originalEndTurnReveal = std::max(endTurnTarget, m_originalEndTurnReveal - 4);
        repaint = true;
    }

    // Keep the already-approved territory hatch at its Stage 6.8 ~120 ms
    // cadence even though the common animation timer now runs at 60 ms.
    if (++m_originalStrategicAnimSubTick >= 2)
    {
        m_originalStrategicAnimSubTick = 0;
        if (m_originalStrategicScreen == OriginalStrategicScreen::Map && m_hoverTerritory > 0)
        {
            m_originalStrategicAnimPhase = (m_originalStrategicAnimPhase + 1) % 14;
            repaint = true;
        }
    }

    if (!repaint)
        return;

    m_originalStrategicDirty = true;
    m_originalStrategicPanel->Refresh(false);
}

