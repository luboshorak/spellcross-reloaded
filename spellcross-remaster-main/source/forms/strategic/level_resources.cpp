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
#include "../../strategic_ui_theme.h"
#include "../../spell_ui_locale.h"

#include <algorithm>

using spellcross_level_detail::BindListGridOverlay;
using spellcross_level_detail::kResourcesMetaTerritoryId;

// Grid overlay for list controls - draws subtle grid lines on the background
// Note: On Windows, native ListView ignores EVT_ERASE_BACKGROUND, so we use
// a post-paint approach with wxClientDC + CallAfter for the overlay effect.
void spellcross_level_detail::BindListGridOverlay(wxListCtrl* list, const wxColour& gridColor)
{
    // Clean form UI: keep the native wxListCtrl renderer untouched.
    (void)list;
    (void)gridColor;
}

// ============================================================
// Resources page + mechanics
// ============================================================

int StrategicLevelFrame::GetCurrentStrategicPointIncome() const
{
    int totalIncome = 0;
    for (int tid : m_ownedTerritories)
    {
        if (tid <= 0) continue;
        auto it = m_territoryResources.find(tid);
        if (it == m_territoryResources.end()) continue;
        const TerritoryResourceState& st = it->second;
        totalIncome += std::min(std::max(0, st.incomePerTurn), std::max(0, st.remaining));
    }
    return totalIncome;
}

void StrategicLevelFrame::SetGlobalResearchAllocation(int value)
{
    const int maxResearch = GetCurrentStrategicPointIncome() / 3;
    m_resourcesGlobalResearch = std::clamp(value, 0, maxResearch);
    // The status-panel "Výzkum" value in the original UI is the current
    // per-turn research allocation, not a banked currency.
    m_research = m_resourcesGlobalResearch;
    m_territoryResources[kResourcesMetaTerritoryId].researchCarry = m_resourcesGlobalResearch;
    if (m_resourcesSlider)
    {
        m_resourcesSlider->SetRange(0, std::max(1, maxResearch));
        m_resourcesSlider->Enable(maxResearch > 0);
        m_resourcesSlider->SetValue(std::clamp(m_resourcesGlobalResearch, 0, std::max(1, maxResearch)));
    }
}

void StrategicLevelFrame::BuildResourcesPage()
{
    if (!m_resourcesPanel)
        return;

    m_resourcesPanel->SetMinSize(wxSize(1, 1));
    auto* s = new wxBoxSizer(wxVERTICAL);

    // ── Map canvas (same paint handler as strategic map) ──
    m_resourcesCanvas = new spellcross_strategic_ui::Panel(m_resourcesPanel);
    m_resourcesCanvas->SetBackgroundStyle(wxBG_STYLE_PAINT);
    m_resourcesCanvas->SetMinSize(wxSize(1, 1));
    m_resourcesCanvas->Bind(wxEVT_PAINT, &StrategicLevelFrame::OnMapPaint, this);
    m_resourcesCanvas->Bind(wxEVT_LEFT_DOWN, &StrategicLevelFrame::OnMapLeftDown, this);
    m_resourcesCanvas->Bind(wxEVT_MOTION, &StrategicLevelFrame::OnMapMouseMove, this);
    // When canvas first gets a real size, mark overlay dirty and repaint
    m_resourcesCanvas->Bind(wxEVT_SIZE, [this](wxSizeEvent& ev)
        {
            ev.Skip();
            m_overlayDirty = true;
            if (m_resourcesCanvas) m_resourcesCanvas->Refresh();
        });
    s->Add(m_resourcesCanvas, 3, wxALL | wxEXPAND, 8);

    // ── Bottom controls ──
    auto* under = new spellcross_strategic_ui::Panel(m_resourcesPanel);
    auto* us = new wxBoxSizer(wxVERTICAL);

    // Header label (shows selected territory or global summary)
    m_resourcesSelectedLabel = new wxStaticText(under, wxID_ANY,
        spellcross_ui_locale::Tr("strategic.resources", "Resources"));
    m_resourcesSelectedLabel->SetFont(m_fontHeading);
    us->Add(m_resourcesSelectedLabel, 0, wxLEFT | wxRIGHT | wxTOP, 8);

    // Global allocation row
    auto* allocRow = new wxBoxSizer(wxHORIZONTAL);

    auto* allocCaption = new wxStaticText(under, wxID_ANY,
        spellcross_ui_locale::Tr("strategic.research_allocation_caption", "Research allocation:"));
    allocCaption->SetFont(m_fontText);
    allocRow->Add(allocCaption, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);

    m_resourcesSlider = new wxSlider(under, wxID_ANY, 0, 0, 100,
        wxDefaultPosition, wxDefaultSize, wxSL_HORIZONTAL);
    m_resourcesSlider->SetMinSize(wxSize(-1, 40));
    allocRow->Add(m_resourcesSlider, 1, wxALIGN_CENTER_VERTICAL | wxEXPAND);

    m_resourcesRatioLabel = new wxStaticText(under, wxID_ANY,
        wxString::Format(spellcross_ui_locale::Tr("strategic.resource_ratio",
            "Money: %d  Research: %d"), 20, 0));
    m_resourcesRatioLabel->SetFont(m_fontText);
    allocRow->Add(m_resourcesRatioLabel, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 12);
    us->Add(allocRow, 0, wxALL | wxEXPAND, 8);

    // ── Per-territory resource table ──
    m_resourcesTable = new spellcross_strategic_ui::List(under, wxID_ANY, wxDefaultPosition, wxDefaultSize,
        wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_HRULES | wxLC_NO_SORT_HEADER);
    m_resourcesTable->SetFont(m_fontText);
    m_resourcesTable->SetMinSize(wxSize(1, 1));
    m_resourcesTable->InsertColumn(0,
        spellcross_ui_locale::Tr("strategic.territory", "Territory"), wxLIST_FORMAT_LEFT, -1);
    m_resourcesTable->InsertColumn(1,
        spellcross_ui_locale::Tr("strategic.strategic_points", "Strategic points"), wxLIST_FORMAT_CENTER, -1);
    m_resourcesTable->InsertColumn(2,
        spellcross_ui_locale::Tr("strategic.sb_per_turn", "SB / turn"), wxLIST_FORMAT_CENTER, -1);
    m_resourcesTable->InsertColumn(3,
        spellcross_ui_locale::Tr("strategic.turns_left", "Turns left"), wxLIST_FORMAT_CENTER, -1);
    // Stretch columns after first layout
    m_resourcesTable->Bind(wxEVT_SIZE, [this](wxSizeEvent& ev)
        {
            ev.Skip();
            if (!m_resourcesTable) return;
            const int w = m_resourcesTable->GetClientSize().GetWidth();
            if (w <= 0) return;
            m_resourcesTable->SetColumnWidth(0, w * 25 / 100);
            m_resourcesTable->SetColumnWidth(1, w * 30 / 100);
            m_resourcesTable->SetColumnWidth(2, w * 25 / 100);
            m_resourcesTable->SetColumnWidth(3, w * 20 / 100);
        });
    // Click in table also selects territory
    m_resourcesTable->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& ev)
        {
            const long row = ev.GetIndex();
            if (!m_resourcesTable || row < 0) return;
            const long tid = m_resourcesTable->GetItemData(row);
            if (tid <= 0) return;
            m_selectedTerritory = (int)tid;
            RefreshResourcesPage();
        });
    BindListGridOverlay(m_resourcesTable);
    us->Add(m_resourcesTable, 1, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    m_resourcesSlider->Bind(wxEVT_SLIDER, [this](wxCommandEvent&)
        {
            if (!m_resourcesSlider) return;
            SetGlobalResearchAllocation(m_resourcesSlider->GetValue());
            SaveStrategicState();
            RefreshResourcesPage();
        });

    under->SetSizer(us);
    s->Add(under, 2, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    m_resourcesPanel->SetSizer(s);
}


void StrategicLevelFrame::RefreshResourcesPage()
{
    // Ensure every territory mirrors its DefineStrategicPoints() definition.
    for (const auto& t : m_level.territories)
    {
        auto it = m_territoryResources.find(t.id);
        if (it == m_territoryResources.end())
        {
            TerritoryResourceState st;
            st.total = std::max(0, t.strategic_points_total);
            st.remaining = st.total;
            st.incomePerTurn = std::max(0, t.strategic_points_per_turn);
            m_territoryResources[t.id] = st;
        }
        else
        {
            // Old saves did not persist incomePerTurn; recover it from LEVEL_XX.DEF.
            if (it->second.total <= 0 && t.strategic_points_total > 0)
            {
                it->second.total = t.strategic_points_total;
                if (it->second.remaining <= 0) it->second.remaining = it->second.total;
            }
            if (it->second.incomePerTurn <= 0 && t.strategic_points_per_turn > 0)
                it->second.incomePerTurn = t.strategic_points_per_turn;
            it->second.remaining = std::clamp(it->second.remaining, 0, std::max(0, it->second.total));
        }
    }

    // Current strategic-point yield from owned, non-depleted territories.
    const int totalIncome = GetCurrentStrategicPointIncome();
    const int maxResearch = totalIncome / 3; // 3 SB -> 1 research point (manual/original UI)

    // Load/persist the global desired research output in the id=0 meta record.
    auto itMeta = m_territoryResources.find(kResourcesMetaTerritoryId);
    if (itMeta != m_territoryResources.end())
        m_resourcesGlobalResearch = std::clamp(itMeta->second.researchCarry, 0, maxResearch);
    else
    {
        m_resourcesGlobalResearch = std::clamp(m_resourcesGlobalResearch, 0, maxResearch);
        m_territoryResources[kResourcesMetaTerritoryId].researchCarry = m_resourcesGlobalResearch;
    }
    m_territoryResources[kResourcesMetaTerritoryId].researchCarry = m_resourcesGlobalResearch;

    const int R = m_resourcesGlobalResearch;
    const int M = std::max(0, totalIncome - 3 * R);

    if (m_resourcesSelectedLabel)
    {
        const bool ownedSel = (m_selectedTerritory > 0 &&
            std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(),
                m_selectedTerritory) != m_ownedTerritories.end());
        if (ownedSel)
        {
            const auto& st = m_territoryResources[m_selectedTerritory];
            const int rounds = st.incomePerTurn > 0
                ? (st.remaining + st.incomePerTurn - 1) / st.incomePerTurn : 0;
            m_resourcesSelectedLabel->SetLabel(
                wxString::Format(spellcross_ui_locale::Tr("strategic.territory_resource_summary",
                    "Territory T%02d - %d SB/turn, %d turns (%d/%d SB)"),
                    m_selectedTerritory, st.incomePerTurn, rounds, st.remaining, st.total));
        }
        else
        {
            m_resourcesSelectedLabel->SetLabel(
                wxString::Format(spellcross_ui_locale::Tr("strategic.owned_resource_summary",
                    "Owned territories: %d - %d SB/turn"),
                    (int)m_ownedTerritories.size(), totalIncome));
        }
    }

    if (m_resourcesSlider)
    {
        m_resourcesSlider->SetRange(0, std::max(1, maxResearch));
        m_resourcesSlider->Enable(maxResearch > 0);
        m_resourcesSlider->SetValue(std::clamp(R, 0, std::max(1, maxResearch)));
    }
    if (m_resourcesRatioLabel)
        m_resourcesRatioLabel->SetLabel(
            wxString::Format(spellcross_ui_locale::Tr("strategic.resource_ratio_summary",
                "Money: %d  Research: %d  (total SB: %d)"), M, R, totalIncome));

    if (m_resourcesTable)
    {
        m_resourcesTable->Freeze();
        m_resourcesTable->DeleteAllItems();

        const wxColour clrOwned = m_palette.text;
        const wxColour clrDepleted = spellcross_strategic_ui::Inactive();
        const wxColour clrSelected = spellcross_strategic_ui::Heading();

        for (int tid : m_ownedTerritories)
        {
            if (tid <= 0) continue;
            const auto& st = m_territoryResources.count(tid)
                ? m_territoryResources.at(tid) : TerritoryResourceState{};
            const int yield = std::min(std::max(0, st.incomePerTurn), std::max(0, st.remaining));
            const int rounds = st.incomePerTurn > 0
                ? (st.remaining + st.incomePerTurn - 1) / st.incomePerTurn : 0;

            const wxString resStr = wxString::Format("%d / %d", st.remaining, st.total);
            const wxString yieldStr = wxString::Format("%d", yield);
            const wxString turnsStr = st.incomePerTurn > 0 ? wxString::Format("%d", rounds) : wxString("-");

            long row = m_resourcesTable->InsertItem(
                m_resourcesTable->GetItemCount(), wxString::Format("T%02d", tid));
            m_resourcesTable->SetItem(row, 1, resStr);
            m_resourcesTable->SetItem(row, 2, yieldStr);
            m_resourcesTable->SetItem(row, 3, turnsStr);
            m_resourcesTable->SetItemData(row, (long)tid);

            const bool depleted = (st.remaining <= 0);
            const bool selected = (tid == m_selectedTerritory);
            m_resourcesTable->SetItemTextColour(row,
                selected ? clrSelected : (depleted ? clrDepleted : clrOwned));
        }
        m_resourcesTable->Thaw();
    }

    MarkOverlayDirty();
    if (m_resourcesCanvas)
        m_resourcesCanvas->Refresh();
}

void StrategicLevelFrame::ApplyResourceTickEndTurn()
{
    // Spellcross strategic points: each owned territory yields up to its
    // DefineStrategicPoints(..., total, perTurn) rate until the finite pool is empty.
    int generated = 0;
    for (int tid : m_ownedTerritories)
    {
        if (tid <= 0) continue;
        auto it = m_territoryResources.find(tid);
        if (it == m_territoryResources.end()) continue;
        auto& st = it->second;
        if (st.remaining <= 0 || st.incomePerTurn <= 0) continue;

        const int take = std::min(st.remaining, st.incomePerTurn);
        st.remaining -= take;
        generated += take;
    }

    // Original conversion ratios documented by the game:
    //   1 SB -> 1 money
    //   3 SB -> 1 research point
    // m_resourcesGlobalResearch stores the desired research points per turn.
    const int researchPoints = std::min(std::max(0, m_resourcesGlobalResearch), generated / 3);
    const int moneyPoints = std::max(0, generated - researchPoints * 3);
    m_money += moneyPoints;
    m_research = researchPoints;

    // Do not clamp the next-turn allocation here: ApplyResearchTickEndTurn()
    // still needs this turn's generated research value. The allocation is
    // clamped immediately afterwards in OnEndTurn(), once research progressed.
    m_territoryResources[kResourcesMetaTerritoryId].researchCarry = m_resourcesGlobalResearch;

    RefreshResourcesPage();
}
