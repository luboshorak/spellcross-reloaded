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
#include "../../spellcross.h"
#include "../../main.h"
#include "../../other.h"
#include "../../strategic_ui_theme.h"
#include "../../game_dialogs.h"
#include "../../strategic_original_renderer.h"
#include "../../spell_ui_locale.h"
#include "../../runtime_diagnostics.h"
#include "../../campaign_company_identity.h"
#include "../../strategic_commander_uid_rules.h"
#include "../../strategic_unit_timer_rules.h"
#include "../../strategic_buy_variant_rules.h"
#include "../../strategic_campaign_unlock_rules.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <unordered_set>
#include <utility>
#include <vector>

using spellcross_level_detail::kStrategicScreenW;
using spellcross_level_detail::kCleanUiGap;
using spellcross_level_detail::kCleanSidebarWidth;
using spellcross_level_detail::BindStrategicScreenSlice;
using spellcross_level_detail::CreateStrategicButton;
using spellcross_level_detail::RetailOriginalText;
using spellcross_level_detail::BindListGridOverlay;
using spellcross_level_detail::kCleanUiMargin;
using spellcross_level_detail::kStrategicScreenH;
using spellcross_level_detail::kCleanButtonHeight;

// ============================================================
//  Units Management Page (Recruit / Disband / Upgrade / Info)
// ============================================================

static constexpr wxUIntPtr kUnitsHdrSentinel = static_cast<wxUIntPtr>(-1);

void StrategicLevelFrame::BuildUnitsPage()
{
    if (!m_unitsMainPanel) return;

    auto* mainSizer = new wxBoxSizer(wxHORIZONTAL);

    // ---------------------------------------------------------------------
    // LEFT: Player units (permanent + temporary lists)
    // ---------------------------------------------------------------------
    auto* leftPanel = new spellcross_strategic_ui::Panel(m_unitsMainPanel);
    BindStrategicScreenSlice(leftPanel, m_spellData, "VMU_FULL.LZ",
        wxRect(0, 0, 332, kStrategicScreenH));
    auto* leftSizer = new wxBoxSizer(wxVERTICAL);

    m_unitsRoster = new spellcross_strategic_ui::List(leftPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize,
        wxLC_REPORT | wxLC_SINGLE_SEL);
    m_unitsRoster->SetFont(m_fontText);

    // Spellcross-like roster: Unit + Level + Status (NO HP column here; details are in the info panel).
    m_unitsRoster->InsertColumn(0, spellcross_ui_locale::Tr("strategic.unit", "Unit"));
    m_unitsRoster->InsertColumn(1, "Lvl");
    m_unitsRoster->InsertColumn(2, spellcross_ui_locale::Tr("strategic.status", "Status"));

    m_unitsRoster->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& ev) {
        // ItemData stores the original m_playerUnits index (not the expanded row index)
        m_unitsSelectedUnit = (int)m_unitsRoster->GetItemData(ev.GetIndex());
        if (m_unitsSelectedUnit >= 0 && static_cast<size_t>(m_unitsSelectedUnit) < m_unitStates.size())
            CancelPendingUnitOperation(static_cast<size_t>(m_unitsSelectedUnit), true);
        m_unitsSelectedRearmUnitId = -1;

        // Default selection for recruit quality.
        if (m_unitsCurrentTab == UNITS_TAB_RECRUIT) m_unitsSelectedUpgrade = 1;
        else m_unitsSelectedUpgrade = -1;

        RefreshUnitsShopList();
        RefreshUnitsInfo(m_unitsSelectedUnit);
        RefreshUnitsActionButton();
        });

    BindListGridOverlay(m_unitsRoster);
    leftSizer->Add(m_unitsRoster, 1, wxALL | wxEXPAND, 8);

    // Temporary units list (same width, slightly lower) - will be filled once temporary units exist in data.
    m_unitsTempRoster = new spellcross_strategic_ui::List(leftPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize,
        wxLC_REPORT | wxLC_SINGLE_SEL);
    m_unitsTempRoster->SetFont(m_fontText);

    m_unitsTempRoster->InsertColumn(0, spellcross_ui_locale::Tr("strategic.temporary", "Temporary"));
    m_unitsTempRoster->InsertColumn(1, "Lvl");
    m_unitsTempRoster->InsertColumn(2, spellcross_ui_locale::Tr("strategic.status", "Status"));

    m_unitsTempRoster->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& ev) {
        m_unitsSelectedUnit = static_cast<int>(m_unitsTempRoster->GetItemData(ev.GetIndex()));
        if (m_unitsSelectedUnit >= 0 && static_cast<size_t>(m_unitsSelectedUnit) < m_unitStates.size())
            CancelPendingUnitOperation(static_cast<size_t>(m_unitsSelectedUnit), true);
        m_unitsSelectedRearmUnitId = -1;
        m_unitsSelectedUpgrade = (m_unitsCurrentTab == UNITS_TAB_RECRUIT) ? 1 : -1;
        RefreshUnitsShopList();
        RefreshUnitsInfo(m_unitsSelectedUnit);
        RefreshUnitsActionButton();
        });

    BindListGridOverlay(m_unitsTempRoster);
    leftSizer->Add(m_unitsTempRoster, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    leftPanel->SetSizer(leftSizer);
    mainSizer->Add(leftPanel, 332, wxEXPAND);

    // ---------------------------------------------------------------------
    // MIDDLE: Mode selector (Upgrade / Recruit / Info)
    // ---------------------------------------------------------------------
    auto* modePanel = new spellcross_strategic_ui::Panel(m_unitsMainPanel);
    BindStrategicScreenSlice(modePanel, m_spellData, "VMU_FULL.LZ",
        wxRect(332, 0, 80, kStrategicScreenH));

    auto* modeSizer = new wxBoxSizer(wxVERTICAL);

    auto* modeTitle = new wxStaticText(modePanel, wxID_ANY, "Mode");
    modeTitle->SetFont(m_fontHeading);
    modeSizer->Add(modeTitle, 0, wxTOP | wxLEFT | wxRIGHT, 14);

    auto makeModeBtn = [&](const wxString& label, UnitsTab tab) -> wxButton*
        {
            auto* b = new spellcross_strategic_ui::Button(modePanel, wxID_ANY, label);
            b->SetMinSize(wxSize(-1, kCleanButtonHeight));
            b->Bind(wxEVT_BUTTON, [this, tab](wxCommandEvent&) { OnUnitsTabChange((int)tab); });
            return b;
        };

    m_btnUnitsTabUpgrade = makeModeBtn("Upgrade", UNITS_TAB_UPGRADE);
    m_btnUnitsTabRecruit = makeModeBtn("Recruit", UNITS_TAB_RECRUIT);
    m_btnUnitsTabInfo = makeModeBtn("Info", UNITS_TAB_INFO);
    m_btnUnitsTabDisband = nullptr; // Disband is a dedicated button in the bottom bar.

    modeSizer->Add(m_btnUnitsTabUpgrade, 0, wxALL | wxEXPAND, 10);
    modeSizer->Add(m_btnUnitsTabRecruit, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 10);
    modeSizer->Add(m_btnUnitsTabInfo, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 10);

    modeSizer->AddStretchSpacer(1);
    modePanel->SetSizer(modeSizer);
    mainSizer->Add(modePanel, 80, wxEXPAND);

    // ---------------------------------------------------------------------
    // CENTER: Upgrade panel (always visible) + Unit info panel + bottom controls
    // ---------------------------------------------------------------------
    auto* centerPanel = new spellcross_strategic_ui::Panel(m_unitsMainPanel);
    BindStrategicScreenSlice(centerPanel, m_spellData, "VMU_FULL.LZ",
        wxRect(412, 0, kStrategicScreenW - 412, kStrategicScreenH));
    auto* centerSizer = new wxBoxSizer(wxVERTICAL);

    // ── Upgrade panel (top) ───────────────────────────────────────────────
    auto* upgradePanel = new spellcross_strategic_ui::Panel(centerPanel);
    auto* upgradeSizer = new wxBoxSizer(wxVERTICAL);

    // Top: upgrade list with title/value (Armour/Weapon/Engine style)
    auto* upgTop = new wxBoxSizer(wxVERTICAL);
    m_unitsUpgradeTitle = new wxStaticText(upgradePanel, wxID_ANY, "Upgrade");
    m_unitsUpgradeTitle->SetFont(m_fontHeading);

    m_unitsUpgradeValue = new wxStaticText(upgradePanel, wxID_ANY, "--default--");
    m_unitsUpgradeValue->SetFont(m_fontText);

    upgTop->Add(m_unitsUpgradeTitle, 0, wxLEFT | wxRIGHT | wxTOP, 8);
    upgTop->Add(m_unitsUpgradeValue, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);

    m_unitsShopList = new spellcross_strategic_ui::List(upgradePanel, wxID_ANY, wxDefaultPosition, wxDefaultSize,
        wxLC_REPORT | wxLC_NO_HEADER | wxLC_SINGLE_SEL);
    m_unitsShopList->SetFont(m_fontText);
    m_unitsShopList->InsertColumn(0, "", wxLIST_FORMAT_LEFT, -1);

    m_unitsShopList->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& ev) {
        if (m_unitsCurrentTab == UNITS_TAB_RECRUIT)
        {
            m_unitsSelectedUpgrade = (int)ev.GetIndex(); // 0..2 quality
        }
        else if (m_unitsCurrentTab == UNITS_TAB_UPGRADE)
        {
            long idx = ev.GetIndex();
            m_unitsSelectedUpgrade = (int)m_unitsShopList->GetItemData(idx); // upgradeId
        }

        // Selecting an upgrade clears re-arm selection.
        m_unitsSelectedRearmUnitId = -1;
        if (m_unitsRearmList) m_unitsRearmList->DeselectAll();

        RefreshUnitsInfo(m_unitsSelectedUnit);
        RefreshUnitsActionButton();
        });

    m_unitsShopList->Bind(wxEVT_SIZE, [this](wxSizeEvent& ev) {
        ev.Skip();
        if (!m_unitsShopList) return;
        const int w = m_unitsShopList->GetClientSize().GetWidth();
        if (w > 0) m_unitsShopList->SetColumnWidth(0, w);
        });

    BindListGridOverlay(m_unitsShopList);
    upgTop->Add(m_unitsShopList, 1, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    // Bottom: unit types in same category (re-arm)
    auto* upgBottom = new wxBoxSizer(wxVERTICAL);
    m_unitsRearmTitle = new wxStaticText(upgradePanel, wxID_ANY, "Category");
    m_unitsRearmTitle->SetFont(m_fontHeading);
    upgBottom->Add(m_unitsRearmTitle, 0, wxLEFT | wxRIGHT | wxTOP, 8);

    m_unitsRearmList = new wxListBox(upgradePanel, wxID_ANY);
    m_unitsRearmList->SetFont(m_fontText);
    m_unitsRearmList->Bind(wxEVT_LISTBOX, [this](wxCommandEvent& ev) {
        int sel = ev.GetSelection();
        if (sel >= 0)
        {
            m_unitsSelectedRearmUnitId = (int)reinterpret_cast<intptr_t>(m_unitsRearmList->GetClientData(sel));
            // Selecting re-arm clears tech upgrade selection.
            m_unitsSelectedUpgrade = -1;
        }
        RefreshUnitsInfo(m_unitsSelectedUnit);
        RefreshUnitsActionButton();
        });
    upgBottom->Add(m_unitsRearmList, 1, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    upgradeSizer->Add(upgTop, 3, wxEXPAND);
    upgradeSizer->Add(upgBottom, 2, wxEXPAND);

    upgradePanel->SetSizer(upgradeSizer);
    centerSizer->Add(upgradePanel, 3, wxALL | wxEXPAND, 0);

    // ── Unit info panel (bottom) ─────────────────────────────────────────
    auto* infoPanel = new spellcross_strategic_ui::Panel(centerPanel);
    auto* infoSizer = new wxBoxSizer(wxHORIZONTAL);

    m_unitsInfoText = new wxTextCtrl(infoPanel, wxID_ANY, "",
        wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE | wxTE_READONLY | wxTE_WORDWRAP);
    m_unitsInfoText->SetFont(m_fontText);

    infoSizer->Add(m_unitsInfoText, 1, wxALL | wxEXPAND, 8);

    // Unit icon on the right (Spellcross-style)
    m_unitsIconCanvas = new spellcross_strategic_ui::Panel(infoPanel, wxID_ANY, wxDefaultPosition, wxSize(140, -1));
    m_unitsIconCanvas->SetBackgroundStyle(wxBG_STYLE_PAINT);
    m_unitsIconCanvas->Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(m_unitsIconCanvas);
        dc.SetBackground(wxBrush(m_palette.background));
        dc.Clear();

        if (m_unitsSelectedUnit < 0 || m_unitsSelectedUnit >= (int)m_playerUnits.size())
            return;
        if (!m_spellData || !m_spellData->units) return;

        const auto& u = m_playerUnits[m_unitsSelectedUnit];
        auto* unitRec = m_spellData->units->GetUnit(u.unit_id);
        if (!unitRec || !unitRec->icon_glyph) return;

        wxBitmap* bmp = unitRec->icon_glyph->Render(
            m_unitsIconCanvas->GetClientSize().GetWidth(),
            m_unitsIconCanvas->GetClientSize().GetHeight());
        if (bmp) {
            dc.DrawBitmap(*bmp, wxPoint(0, 0));
            delete bmp;
        }
        });

    infoSizer->Add(m_unitsIconCanvas, 0, wxTOP | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    infoPanel->SetSizer(infoSizer);
    centerSizer->Add(infoPanel, 1, wxEXPAND);

    // ── Bottom controls: Disband / Time+Cost / OK ────────────────────────
    auto* bottomRow = new wxBoxSizer(wxHORIZONTAL);

    m_btnUnitsDisband = new spellcross_strategic_ui::Button(centerPanel, wxID_ANY, "Disband");
    m_btnUnitsDisband->SetMinSize(wxSize(100, kCleanButtonHeight));
    m_btnUnitsDisband->SetFont(m_fontText);
    m_btnUnitsDisband->Bind(wxEVT_BUTTON, &StrategicLevelFrame::OnUnitsDisband, this);

    bottomRow->Add(m_btnUnitsDisband, 0, wxALL, 8);

    auto* timeCostCol = new wxBoxSizer(wxVERTICAL);
    m_unitsTimeLabel = new wxStaticText(centerPanel, wxID_ANY, "Time: -");
    m_unitsTimeLabel->SetFont(m_fontText);
    m_unitsCostLabel = new wxStaticText(centerPanel, wxID_ANY, "Cost: -");
    m_unitsCostLabel->SetFont(m_fontText);

    timeCostCol->Add(m_unitsTimeLabel, 0, wxBOTTOM, 2);
    timeCostCol->Add(m_unitsCostLabel, 0);

    bottomRow->Add(timeCostCol, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 8);

    m_btnUnitsAction = new spellcross_strategic_ui::Button(centerPanel, ID_BTN_UNITS_ACTION, "OK");
    m_btnUnitsAction->SetMinSize(wxSize(100, kCleanButtonHeight));
    m_btnUnitsAction->SetFont(m_fontText);
    m_btnUnitsAction->Enable(false);
    m_btnUnitsAction->Bind(wxEVT_BUTTON, &StrategicLevelFrame::OnUnitsAction, this);

    bottomRow->Add(m_btnUnitsAction, 0, wxALL, 8);

    centerSizer->Add(bottomRow, 0, wxEXPAND);

    centerPanel->SetSizer(centerSizer);
    mainSizer->Add(centerPanel, kStrategicScreenW - 412, wxEXPAND);

    // ---------------------------------------------------------------------
    // FAR RIGHT: Sidebar (status + navigation buttons)
    // ---------------------------------------------------------------------
    auto* sidePanel = new spellcross_strategic_ui::Panel(m_unitsMainPanel);
    sidePanel->SetMinSize(wxSize(1, 1));
    auto* sideSizer = new wxBoxSizer(wxVERTICAL);

    // Status box (same two-column form layout as the other pages).
    {
        auto* status = new spellcross_strategic_ui::Panel(sidePanel);
        auto* statusSizer = new wxFlexGridSizer(3, 2, kCleanUiGap, kCleanUiGap);
        statusSizer->AddGrowableCol(1, 1);
        auto makeStatusRow = [&](const wxString& caption, wxStaticText*& outCaption, wxStaticText*& outValue)
            {
                outCaption = new wxStaticText(status, wxID_ANY, caption);
                outValue = new wxStaticText(status, wxID_ANY, "0");
                outCaption->SetFont(m_fontText);
                outValue->SetFont(m_fontHeading);
                statusSizer->Add(outCaption, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
                statusSizer->Add(outValue, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_LEFT);
            };
        makeStatusRow(spellcross_ui_locale::Tr("strategic.money_caption", "Money:"), m_unitsLblMoneyCaption, m_unitsLblMoneyValue);
        makeStatusRow(spellcross_ui_locale::Tr("strategic.research_caption", "Research:"), m_unitsLblResearchCaption, m_unitsLblResearchValue);
        makeStatusRow(spellcross_ui_locale::Tr("strategic.turn_caption", "Turn:"), m_unitsLblTurnCaption, m_unitsLblTurnValue);
        status->SetSizer(statusSizer);
        sideSizer->Add(status, 0, wxALL | wxEXPAND, kCleanUiMargin);
    }

    auto makeBtn = [&](const wxString& label, const wxString& iconName = "") -> wxButton*
        {
            wxButton* btn = CreateStrategicButton(sidePanel, wxID_ANY, label,
                m_fontText,
                m_palette.buttonText,
                m_palette.buttonBackground,
                wxSize(kCleanSidebarWidth - 2 * kCleanUiMargin, kCleanButtonHeight));

            (void)iconName; // Themed wx UI uses text-only buttons

            return btn;
        };

    auto* btnSizer = new wxBoxSizer(wxVERTICAL);

    auto* btnStrategicMap = makeBtn(spellcross_ui_locale::Tr("strategic.map", "Strategic map"), "strategic_map");
    btnStrategicMap->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnShowStrategicMap(ev); });

    auto* btnHierarchy = makeBtn(spellcross_ui_locale::Tr("strategic.hierarchy", "Hierarchy"), "hierarchy");
    btnHierarchy->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnShowHierarchy(ev); });

    auto* btnUnits = makeBtn(RetailOriginalText(m_spellData, "OTHER", 26, spellcross_ui_locale::Tr("strategic.units", "Units")), "units");
    btnUnits->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { LeaveUnitsMode(); });

    auto* btnBuySell = makeBtn(spellcross_ui_locale::Tr("strategic.buy_sell", "Buy / Sell"), "buy_sell");
    btnBuySell->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { LeaveUnitsMode(); EnterBuyMode(); });

    auto* btnResearch = makeBtn(spellcross_ui_locale::Tr("strategic.research", "Research"), "research");
    btnResearch->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnResearch(ev); });

    auto* btnInfo = makeBtn("Info", "info");
    btnInfo->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnShowInfo(ev); });

    auto* btnResources = makeBtn(spellcross_ui_locale::Tr("strategic.resources", "Resources"), "resources");
    btnResources->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnShowResources(ev); });

    auto* btnStats = makeBtn(spellcross_ui_locale::Tr("strategic.statistics", "Statistics"), "statistics");
    btnStats->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnShowStats(ev); });

    auto* btnLaunch = makeBtn(RetailOriginalText(m_spellData, "BUTTONS", 36, spellcross_ui_locale::Tr("strategic.launch_mission", "Launch mission")));
    btnLaunch->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnLaunch(ev); });
    btnLaunch->Enable(false);

    auto* btnEndTurn = CreateStrategicButton(sidePanel, wxID_ANY,
        "End turn", m_fontText, m_palette.buttonText, m_palette.buttonBackground,
        wxSize(kCleanSidebarWidth - 2 * kCleanUiMargin, kCleanButtonHeight));
    btnEndTurn->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveUnitsMode(); OnEndTurn(ev); });

    btnSizer->Add(btnStrategicMap, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnHierarchy, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnUnits, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnBuySell, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnResearch, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnInfo, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnResources, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnStats, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnLaunch, 0, wxEXPAND | wxBOTTOM, kCleanUiGap);
    btnSizer->Add(btnEndTurn, 0, wxEXPAND);

    sideSizer->Add(btnSizer, 1, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    sidePanel->SetSizer(sideSizer);
    sidePanel->SetMinSize(wxSize(kCleanSidebarWidth, -1));
    mainSizer->Add(sidePanel, 0, wxEXPAND);

    m_unitsMainPanel->SetSizer(mainSizer);
}

void StrategicLevelFrame::ShowUnitsPanel(bool show)
{
    wxWindow* root = m_normalLayoutPanel ? m_normalLayoutPanel->GetParent() : nullptr;
    if (!root && m_unitsMainPanel)
        root = m_unitsMainPanel->GetParent();
    if (!root) return;

    wxSizer* sz = root->GetSizer();
    if (sz) {
        if (m_normalLayoutPanel) sz->Show(m_normalLayoutPanel, !show, true);
        if (m_buyMainPanel)      sz->Show(m_buyMainPanel, false, true);
        if (m_unitsMainPanel)    sz->Show(m_unitsMainPanel, show, true);
        root->Layout();
    }
    else {
        if (m_normalLayoutPanel) m_normalLayoutPanel->Show(!show);
        if (m_buyMainPanel)      m_buyMainPanel->Show(false);
        if (m_unitsMainPanel)    m_unitsMainPanel->Show(show);
    }
}

void StrategicLevelFrame::PostFixUnitsLayout()
{
    if (!m_unitsModeActive || !m_unitsMainPanel)
        return;

    m_unitsMainPanel->Layout();

    RefreshUnitsRoster();
    RefreshUnitsShopList();
    OnUnitsTabChange(m_unitsCurrentTab);
}

void StrategicLevelFrame::EnterUnitsMode()
{
    m_unitsModeActive = true;

    ShowUnitsPanel(true);

    CallAfter(&StrategicLevelFrame::PostFixUnitsLayout);

    // Update status labels
    if (m_unitsLblMoneyValue) m_unitsLblMoneyValue->SetLabel(wxString::Format("%d", m_money));
    if (m_unitsLblResearchValue) m_unitsLblResearchValue->SetLabel(wxString::Format("%d", m_research));
    if (m_unitsLblTurnValue) m_unitsLblTurnValue->SetLabel(wxString::Format("%d", m_turn));
}

void StrategicLevelFrame::LeaveUnitsMode()
{
    m_unitsModeActive = false;

    ShowUnitsPanel(false);

    RefreshUI();
    Refresh();
}

void StrategicLevelFrame::OnUnitsShop(wxCommandEvent&)
{
    if (m_unitsModeActive)
        LeaveUnitsMode();
    else {
        if (m_buyModeActive) LeaveBuyMode();
        if (m_researchMode) LeaveResearchMode();
        EnterUnitsMode();
    }
}

void StrategicLevelFrame::RefreshUnitsRoster()
{
    if (!m_unitsRoster) return;

    NormalizeStrategicUnitInstances();

    auto fillList = [&](wxListCtrl* list, bool temporary)
    {
        if (!list) return;
        list->Freeze();
        list->DeleteAllItems();
        long row = 0;
        for (size_t pIdx = 0; pIdx < m_playerUnits.size(); ++pIdx)
        {
            if (IsTemporaryUnitIndex(pIdx) != temporary)
                continue;
            const auto& u = m_playerUnits[pIdx];
            wxString name = GetUnitDisplayName(u.unit_id);
            if (pIdx < m_unitStates.size() && !m_unitStates[pIdx].custom_name.empty())
                name = wxString::FromUTF8(m_unitStates[pIdx].custom_name);

            long idx = list->InsertItem(row++, name);
            int lvl = (pIdx < m_unitStates.size()) ? m_unitStates[pIdx].level : 0;
            list->SetItem(idx, 1, wxString::Format("%d", lvl));

            const int cooldown = (pIdx < m_unitStates.size()) ? m_unitStates[pIdx].cooldown_turns : 0;
            wxString status = cooldown > 0 ? wxString::Format("-%dT", cooldown) : wxString("Ready");
            if (u.health < 100)
                status += wxString::Format(" %d%%", u.health);
            list->SetItem(idx, 2, status);
            list->SetItemData(idx, static_cast<long>(pIdx));

            if (u.health < 100)
                list->SetItemTextColour(idx, spellcross_strategic_ui::Inactive());
        }
        for (int c = 0; c < 3; ++c)
            list->SetColumnWidth(c, wxLIST_AUTOSIZE_USEHEADER);
        list->Thaw();
    };

    fillList(m_unitsRoster, false);
    fillList(m_unitsTempRoster, true);
}


void StrategicLevelFrame::RefreshUnitsShopList()
{
    if (!m_unitsShopList) return;

    // Ensure research database is loaded before checking for upgrades
    EnsureResearchLoaded();

    m_unitsShopList->Freeze();
    m_unitsShopList->DeleteAllItems();

    // Upgrade panel widgets are always present, but re-arm list is only used in Upgrade mode.
    if (m_unitsRearmList)
        m_unitsRearmList->Show(m_unitsCurrentTab == UNITS_TAB_UPGRADE);

    if (m_unitsRearmTitle)
        m_unitsRearmTitle->Show(m_unitsCurrentTab == UNITS_TAB_UPGRADE);

    // Default selection (used for Recruit mode).
    if (m_unitsCurrentTab == UNITS_TAB_RECRUIT && m_unitsSelectedUpgrade < 0)
        m_unitsSelectedUpgrade = 1;

    // Update right-side title (category) for Upgrade mode.
    if (m_unitsRearmTitle && m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < (int)m_playerUnits.size())
        m_unitsRearmTitle->SetLabel(GetUnitCategoryName(m_playerUnits[m_unitsSelectedUnit].unit_id));

    // Clear re-arm list by default.
    if (m_unitsRearmList)
    {
        m_unitsRearmList->Clear();
        m_unitsSelectedRearmUnitId = -1;
    }

    switch (m_unitsCurrentTab)
    {
    case UNITS_TAB_RECRUIT:
        if (m_unitsUpgradeTitle) m_unitsUpgradeTitle->SetLabel("Recruit");
        if (m_unitsUpgradeValue) m_unitsUpgradeValue->SetLabel("");

        for (int q = 0; q < RECRUIT_QUALITY_COUNT; q++)
        {
            long idx = m_unitsShopList->InsertItem(q, RECRUIT_QUALITY_NAMES[q]);
            m_unitsShopList->SetItemData(idx, q);
        }

        if (m_unitsSelectedUpgrade >= 0 && m_unitsSelectedUpgrade < RECRUIT_QUALITY_COUNT)
        {
            m_unitsShopList->SetItemState(m_unitsSelectedUpgrade,
                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
                wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
            m_unitsShopList->EnsureVisible(m_unitsSelectedUpgrade);
        }
        break;

    case UNITS_TAB_UPGRADE:
    {
        if (m_unitsUpgradeTitle) m_unitsUpgradeTitle->SetLabel("Upgrade");
        if (m_unitsUpgradeValue) m_unitsUpgradeValue->SetLabel("--default--");

        // Right list: re-arm targets
        if (m_unitsRearmList && m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < (int)m_playerUnits.size())
        {
            const auto& u = m_playerUnits[m_unitsSelectedUnit];
            auto targets = GetAvailableUnitTypesForUpgrade(u.unit_id);
            for (int toId : targets)
            {
                m_unitsRearmList->Append(GetUnitDisplayName(toId), reinterpret_cast<void*>(static_cast<intptr_t>(toId)));
            }
            if (m_unitsRearmList->GetCount() > 0)
                m_unitsRearmList->SetSelection(0);
            if (m_unitsRearmList->GetSelection() >= 0)
                m_unitsSelectedRearmUnitId = (int)reinterpret_cast<intptr_t>(m_unitsRearmList->GetClientData(m_unitsRearmList->GetSelection()));
        }

        // Left list: tech upgrades (research-based)
        if (m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < (int)m_playerUnits.size())
        {
            const auto& u = m_playerUnits[m_unitsSelectedUnit];
            auto itemUpgrades = GetAvailableUpgradesForUnit(u.unit_id);

            if (itemUpgrades.empty())
            {
                m_unitsShopList->InsertItem(0, "No researched upgrades available");
                m_unitsSelectedUpgrade = -1;
            }
            else
            {
                for (size_t i = 0; i < itemUpgrades.size(); i++)
                {
                    int upgId = itemUpgrades[i];
                    wxString upgName = wxString::Format("Upgrade #%d", upgId);
                    const auto defIt = m_upgradeDefs.find(upgId);
                    if (defIt != m_upgradeDefs.end() && !defIt->second.title.empty())
                        upgName = defIt->second.title;
                    else
                        for (const auto& r : m_researchDb)
                            if (r.data == upgId) { upgName = r.title; break; }
                    long idx = m_unitsShopList->InsertItem((long)i, upgName);
                    m_unitsShopList->SetItemData(idx, (long)upgId);
                }

                // If a tech upgrade is selected, reflect it in the header.
                if (m_unitsSelectedUpgrade >= 0 && m_unitsUpgradeValue)
                {
                    const auto defIt = m_upgradeDefs.find(m_unitsSelectedUpgrade);
                    if (defIt != m_upgradeDefs.end() && !defIt->second.title.empty())
                        m_unitsUpgradeValue->SetLabel(defIt->second.title);
                    else
                        for (const auto& r : m_researchDb)
                            if (r.data == m_unitsSelectedUpgrade) { m_unitsUpgradeValue->SetLabel(r.title); break; }
                }
            }
        }
    }
    break;

    case UNITS_TAB_INFO:
        if (m_unitsUpgradeTitle) m_unitsUpgradeTitle->SetLabel("Info");
        if (m_unitsUpgradeValue) m_unitsUpgradeValue->SetLabel("");

        if (m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < (int)m_playerUnits.size())
        {
            const auto& u = m_playerUnits[m_unitsSelectedUnit];
            if (m_spellData && m_spellData->units)
            {
                auto* unitRec = m_spellData->units->GetUnit(u.unit_id);
                if (unitRec)
                {
                    m_unitsShopList->InsertItem(0, wxString::Format("Strength: %d%%", u.health));
                    m_unitsShopList->InsertItem(1, wxString::Format("Sight: %d", unitRec->sdir));
                    m_unitsShopList->InsertItem(2, wxString::Format("To move: %d", unitRec->apw));
                    m_unitsShopList->InsertItem(3, wxString::Format("Defence: %d", unitRec->defence));
                    m_unitsShopList->InsertItem(4, wxString::Format("ATK light: %d", unitRec->attack_light));
                    m_unitsShopList->InsertItem(5, wxString::Format("ATK heavy: %d", unitRec->attack_armored));
                    m_unitsShopList->InsertItem(6, wxString::Format("ATK air: %d", unitRec->attack_air));
                }
            }
        }
        break;

    default:
        break;
    }

    m_unitsShopList->Thaw();

    if (m_unitsMainPanel)
        m_unitsMainPanel->Layout();
}



void StrategicLevelFrame::RefreshUnitsInfo(int unitIndex)
{
    if (!m_unitsInfoText) return;

    m_unitsInfoText->Clear();

    if (unitIndex < 0 || unitIndex >= (int)m_playerUnits.size())
        return;

    const auto& u = m_playerUnits[unitIndex];

    wxString info;

    // Unit name
    info += "Unit: " + GetUnitDisplayName(u.unit_id) + "\n";

    // Custom name if set
    if (unitIndex < (int)m_unitStates.size() && !m_unitStates[unitIndex].custom_name.empty())
        info += "Name: " + wxString::FromUTF8(m_unitStates[unitIndex].custom_name) + "\n";

    // Health
    info += wxString::Format("Health: %d%%\n", u.health);

    // Experience/Level
    if (unitIndex < (int)m_unitStates.size())
    {
        int xp = m_unitStates[unitIndex].experience;
        int lvl = m_unitStates[unitIndex].level;
        info += wxString::Format("Experience: %d (Level %d)\n", xp, lvl);
    }

    // Cooldown / pending modification
    if (unitIndex < (int)m_unitStates.size() && m_unitStates[unitIndex].cooldown_turns > 0)
    {
        const auto& st = m_unitStates[unitIndex];
        info += wxString::Format("Status: Unavailable for %d turns\n", st.cooldown_turns);
        if (st.pending_kind != 0)
        {
            const char* what = st.pending_kind == 1 ? "Recruitment" : st.pending_kind == 2 ? "Upgrade" : "Re-arm";
            info += "Pending: " + wxString::FromUTF8(what);
            if (st.pending_cancelable) info += " (click unit to cancel this turn)";
            info += "\n";
        }
        const char* pendingNames[3] = { "Engine", "Weapon", "Armour" };
        for (int slot = 0; slot < 3; ++slot)
        {
            if (st.pending_upgrade_id[slot] < 0) continue;
            info += wxString::Format("Pending %s: #%d (%d turns)",
                pendingNames[slot], st.pending_upgrade_id[slot], st.cooldown_turns);
            if (st.pending_upgrade_cancelable[slot]) info += " (cancelable this turn)";
            info += "\n";
        }
    }
    else
    {
        info += "Status: Ready for deployment\n";
    }

    // Category + permanence (support units disappear at the next strategic LEVEL).
    info += "Category: " + GetUnitCategoryName(u.unit_id) + "\n";
    info += IsTemporaryUnitIndex(static_cast<size_t>(unitIndex))
        ? "Type: Support unit (current strategic level only)\n"
        : "Type: Permanent unit\n";

    // Tab-specific info
    switch (m_unitsCurrentTab)
    {
    case UNITS_TAB_RECRUIT:
        if (u.health < 100)
        {
            int q = (m_unitsSelectedUpgrade >= 0 && m_unitsSelectedUpgrade < RECRUIT_QUALITY_COUNT) ? m_unitsSelectedUpgrade : 1;
            int cost = GetRecruitCost(unitIndex, q);
            int time = GetRecruitTime(q);
            info += wxString::Format("\n%s\nCost: %d\nTime: %d turns\n", RECRUIT_QUALITY_NAMES[q], cost, time);
        }
        else
        {
            info += "\nUnit is at full strength.\n";
        }
        break;

    case UNITS_TAB_UPGRADE:
        info += "\nUpgrade:\n";
        info += " - Select a researched upgrade in the list (Engine / Weapon / Armour style)\n";
        info += " - Or select a unit type in the category list to re-arm.\n";

        // Reflect current selections into the upgrade header.
        if (m_unitsUpgradeValue)
        {
            wxString upgLabel = "--default--";
            const bool restoredUnits = m_originalStrategicUi &&
                m_originalStrategicScreen == OriginalStrategicScreen::Units;
            if (m_unitsSelectedUpgrade >= 0 &&
                ((m_unitsShopList && m_unitsShopList->GetSelectedItemCount() > 0) || restoredUnits))
            {
                for (const auto& r : m_researchDb) {
                    if (r.data == m_unitsSelectedUpgrade) { upgLabel = r.title; break; }
                }
            }
            m_unitsUpgradeValue->SetLabel(upgLabel);
        }

        if (m_unitsSelectedRearmUnitId > 0)
        {
            int cost = GetUpgradeCost(u.unit_id, m_unitsSelectedRearmUnitId);
            int time = GetUpgradeTime(m_unitsSelectedRearmUnitId);
            info += wxString::Format("\nRe-arm to: %s\nCost: %d\nTime: %d turns\n",
                GetUnitDisplayName(m_unitsSelectedRearmUnitId), cost, time);
        }
        break;

    case UNITS_TAB_INFO:
        // Load unit description from INFO files (if available)
        if (m_spellData && m_spellData->units && m_spellData->info)
        {
            auto* unitRec = m_spellData->units->GetUnit(u.unit_id);
            if (unitRec)
            {
                auto artList = unitRec->GetArtList(m_spellData->info);
                if (!artList.empty())
                {
                    const std::vector<std::string> langs = { "CZ", "ENG" };
                    for (const auto& lang : langs)
                    {
                        std::string artInfoName = artList[0] + "." + lang;
                        uint8_t* txtBuf = nullptr;
                        int txtSize = 0;
                        if (!m_spellData->info->GetFile(artInfoName.c_str(), &txtBuf, &txtSize) && txtBuf && txtSize > 0)
                        {
                            std::string text(reinterpret_cast<char*>(txtBuf), txtSize);
                            info += "\n" + wxString::FromUTF8(text);
                            break;
                        }
                    }
                }
            }
        }
        break;

    default:
        break;
    }

    m_unitsInfoText->SetValue(info);

    // Refresh icon
    if (m_unitsIconCanvas)
        m_unitsIconCanvas->Refresh();
}

void StrategicLevelFrame::RefreshUnitsActionButton()
{
    if (!m_btnUnitsAction) return;

    // Ensure unit costs and upgrade defs are loaded before calculating prices
    EnsureUnitCostsLoaded();
    EnsureUpgradeDefsLoaded();

    m_btnUnitsAction->Enable(false);
    m_btnUnitsAction->SetLabel("OK");

    if (m_unitsSelectedUnit < 0 || m_unitsSelectedUnit >= (int)m_playerUnits.size())
    {
        if (m_unitsTimeLabel) m_unitsTimeLabel->SetLabel("Time: -");
        if (m_unitsCostLabel) m_unitsCostLabel->SetLabel("Cost: -");
        if (m_btnUnitsDisband) m_btnUnitsDisband->Enable(false);
        return;
    }

    const auto& u = m_playerUnits[m_unitsSelectedUnit];

    // All operations except an additional tech-upgrade category require a
    // completely ready unit. One shared rule guards the modern UI and handlers.
    const bool hasUnitState = m_unitsSelectedUnit < (int)m_unitStates.size();
    const bool canStartExclusive = hasUnitState &&
        spellcross_strategy::CanStartExclusiveUnitOperation(
            m_unitStates[m_unitsSelectedUnit].cooldown_turns,
            m_unitStates[m_unitsSelectedUnit].pending_kind,
            m_unitStates[m_unitsSelectedUnit].pending_upgrade_id);

    if (m_btnUnitsDisband)
        m_btnUnitsDisband->Enable(canStartExclusive);

    switch (m_unitsCurrentTab)
    {
    case UNITS_TAB_RECRUIT:
        if (u.health >= 100 || !canStartExclusive)
        {
            m_btnUnitsAction->Enable(false);
            if (m_unitsTimeLabel) m_unitsTimeLabel->SetLabel("Time: -");
            if (m_unitsCostLabel) m_unitsCostLabel->SetLabel("Cost: -");
        }
        else
        {
            int q = (m_unitsSelectedUpgrade >= 0 && m_unitsSelectedUpgrade < RECRUIT_QUALITY_COUNT) ? m_unitsSelectedUpgrade : 1;
            int cost = GetRecruitCost(m_unitsSelectedUnit, q);
            int time = GetRecruitTime(q);

            m_btnUnitsAction->Enable(cost > 0 && m_money >= cost);
            if (m_unitsTimeLabel) m_unitsTimeLabel->SetLabel(wxString::Format("Time: %d", time));
            if (m_unitsCostLabel) m_unitsCostLabel->SetLabel(wxString::Format("Cost: %d", cost));
        }
        break;

    case UNITS_TAB_UPGRADE:
    {
        bool can = false;
        int cost = -1;
        int time = -1;
        const auto& st = m_unitStates[m_unitsSelectedUnit];

        const bool restoredUnits = m_originalStrategicUi &&
            m_originalStrategicScreen == OriginalStrategicScreen::Units;
        if (m_unitsSelectedUpgrade >= 0 &&
            ((m_unitsShopList && m_unitsShopList->GetSelectedItemCount() > 0) || restoredUnits))
        {
            const int upgId = m_unitsSelectedUpgrade;
            cost = GetTechUpgradeCost(upgId);
            time = GetTechUpgradeTime(upgId);
            const bool installed = std::find(st.upgrades.begin(), st.upgrades.end(), upgId) != st.upgrades.end();
            bool categoryBusy = false;
            const auto defIt = m_upgradeDefs.find(upgId);
            if (defIt != m_upgradeDefs.end() && defIt->second.kind != UpgradeDefRec::Unknown)
            {
                const int slot = static_cast<int>(defIt->second.kind) - 1;
                if (slot >= 0 && slot < 3)
                    categoryBusy = st.pending_upgrade_id[slot] >= 0;
            }
            // Only recruit/re-arm blocks tech-upgrade ordering. Existing tech
            // work in another category may run in parallel.
            can = (st.pending_kind == 0 &&
                (st.cooldown_turns <= 0 ||
                    spellcross_strategy::HasPendingTechUpgrade(st.pending_upgrade_id)) &&
                cost >= 0 && time > 0 && !installed &&
                !categoryBusy && m_money >= cost);
        }
        else if (m_unitsSelectedRearmUnitId > 0)
        {
            const bool techBusy = st.pending_upgrade_id[0] >= 0 ||
                st.pending_upgrade_id[1] >= 0 || st.pending_upgrade_id[2] >= 0;
            cost = GetUpgradeCost(u.unit_id, m_unitsSelectedRearmUnitId);
            time = GetUpgradeTime(m_unitsSelectedRearmUnitId);
            can = (canStartExclusive && !techBusy && cost >= 0 && m_money >= cost);
        }

        m_btnUnitsAction->Enable(can);
        m_unitsTimeLabel->SetLabel(time > 0 ? wxString::Format(wxS("Time: %d"), time) : wxString(wxS("Time: -")));
        m_unitsCostLabel->SetLabel(cost >= 0 ? wxString::Format(wxS("Cost: %d"), cost) : wxString(wxS("Cost: -")));
        break;
    }

    case UNITS_TAB_INFO:
        // OK acts as "close"
        m_btnUnitsAction->Enable(true);
        if (m_unitsTimeLabel) m_unitsTimeLabel->SetLabel("Time: -");
        if (m_unitsCostLabel) m_unitsCostLabel->SetLabel("Cost: -");
        break;

    default:
        break;
    }
}


void StrategicLevelFrame::OnUnitsTabChange(int tab)
{
    m_unitsCurrentTab = static_cast<UnitsTab>(tab);
    m_unitsSelectedUpgrade = (m_unitsCurrentTab == UNITS_TAB_RECRUIT) ? 1 : -1;
    m_unitsSelectedRearmUnitId = -1;

    // Update tab button highlighting
    auto highlightTab = [this](wxButton* btn, bool active) {
        if (!btn) return;
        wxFont f = m_fontText;
        f.SetWeight(active ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
        btn->SetFont(f);
        btn->Refresh();
        };

    highlightTab(m_btnUnitsTabRecruit, tab == UNITS_TAB_RECRUIT);
    highlightTab(m_btnUnitsTabDisband, tab == UNITS_TAB_DISBAND);
    highlightTab(m_btnUnitsTabUpgrade, tab == UNITS_TAB_UPGRADE);
    highlightTab(m_btnUnitsTabInfo, tab == UNITS_TAB_INFO);

    RefreshUnitsShopList();
    RefreshUnitsInfo(m_unitsSelectedUnit);
    RefreshUnitsActionButton();
}

void StrategicLevelFrame::OnUnitsAction(wxCommandEvent&)
{
    if (m_unitsSelectedUnit < 0 || m_unitsSelectedUnit >= (int)m_playerUnits.size())
        return;

    auto& u = m_playerUnits[m_unitsSelectedUnit];

    // Ensure unit state exists
    while (m_unitStates.size() <= (size_t)m_unitsSelectedUnit)
    {
        UnitInstanceState state;
        state.uid = m_nextRosterUid++;
        m_unitStates.push_back(state);
    }

    // Only engine/weapon/armour upgrades can be added to an already-running
    // tech-upgrade order. A cooldown from battle or purchasing must still lock
    // the unit even though it has no pending_kind.
    const auto& activeState = m_unitStates[m_unitsSelectedUnit];
    if (activeState.cooldown_turns > 0 && m_unitsCurrentTab != UNITS_TAB_INFO)
    {
        if (m_unitsCurrentTab != UNITS_TAB_UPGRADE || activeState.pending_kind != 0 ||
            !spellcross_strategy::HasPendingTechUpgrade(activeState.pending_upgrade_id))
            return;
    }

    switch (m_unitsCurrentTab)
    {
    case UNITS_TAB_RECRUIT:
    {
        const auto& eligibilityState = m_unitStates[m_unitsSelectedUnit];
        if (u.health >= 100 ||
            !spellcross_strategy::CanStartExclusiveUnitOperation(
                eligibilityState.cooldown_turns, eligibilityState.pending_kind,
                eligibilityState.pending_upgrade_id))
            return;

        int q = (m_unitsSelectedUpgrade >= 0 && m_unitsSelectedUpgrade < RECRUIT_QUALITY_COUNT) ? m_unitsSelectedUpgrade : 1;

        const int cost = GetRecruitCost(m_unitsSelectedUnit, q);
        const int time = GetRecruitTime(q);

        if (m_money < cost)
        {
            spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Not enough money. Need %d, have %d.", cost, m_money),
                "Recruit", wxOK | wxICON_WARNING, this);
            return;
        }

        // The original keeps recruitment pending until its timer expires.
        // During the purchase turn it can still be cancelled from the roster.
        auto& st = m_unitStates[m_unitsSelectedUnit];
        st.pending_kind = 1;
        st.cooldown_reason = 2;
        st.pending_value = q;
        st.pending_cost = cost;
        st.pending_cancelable = true;
        st.cooldown_turns = time;
        m_money -= cost;
    }
    break;

    case UNITS_TAB_UPGRADE:
    {
        // Two options:
        // 1) Tech upgrade from the list (stored in m_unitsSelectedUpgrade when list item selected)
        // 2) Re-arm to another unit type from the drop-down

        // Option 1: tech upgrade selected
        const bool restoredUnits = m_originalStrategicUi &&
            m_originalStrategicScreen == OriginalStrategicScreen::Units;
        if (m_unitsSelectedUpgrade >= 0 &&
            ((m_unitsShopList && m_unitsShopList->GetSelectedItemCount() > 0) || restoredUnits))
        {
            const int upgId = m_unitsSelectedUpgrade;

            const auto legalUpgrades = GetAvailableUpgradesForUnit(u.unit_id);
            if (std::find(legalUpgrades.begin(), legalUpgrades.end(), upgId) == legalUpgrades.end())
                return;

            // Use price/time from UPGRADES.DEF
            const int cost = GetTechUpgradeCost(upgId);
            const int time = GetTechUpgradeTime(upgId);

            if (m_money < cost)
            {
                spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Not enough money. Need %d, have %d.", cost, m_money),
                    "Upgrade", wxOK | wxICON_WARNING, this);
                return;
            }

            // A unit may carry at most one improvement in each original
            // category (engine / weapon / armour). Installing a new one in the
            // same category replaces the previous module; installing the exact
            // same module again is a no-op.
            auto& ups = m_unitStates[m_unitsSelectedUnit].upgrades;
            if (std::find(ups.begin(), ups.end(), upgId) != ups.end())
            {
                spellcross_dialog_ui::ShowThemedMessage("This upgrade is already installed on this unit.", "Upgrade", wxOK | wxICON_INFORMATION, this);
                return;
            }
            const auto newDef = m_upgradeDefs.find(upgId);
            if (newDef == m_upgradeDefs.end() || newDef->second.kind == UpgradeDefRec::Unknown)
                return;

            // STRUPG.QH allows engine, weapon and armour to be queued together.
            // The category slots track orders/cancellation metadata; they do not
            // control completion. All upgrades share the longest unit cooldown.
            auto& st = m_unitStates[m_unitsSelectedUnit];
            const int slot = static_cast<int>(newDef->second.kind) - 1;
            if (slot < 0 || slot >= 3)
                return;
            if (!spellcross_strategy::CanQueueTechUpgrade(
                    st.cooldown_turns, st.pending_kind, st.pending_upgrade_id, slot))
            {
                spellcross_dialog_ui::ShowThemedMessage("Unit unavailable or upgrade category already in progress.",
                    "Upgrade", wxOK | wxICON_INFORMATION, this);
                return;
            }
            st.pending_upgrade_id[slot] = upgId;
            st.pending_upgrade_turns[slot] = time;
            st.pending_upgrade_cost[slot] = cost;
            st.pending_upgrade_cancelable[slot] = true;
            st.cooldown_turns = spellcross_strategy::ExtendUnitCooldown(st.cooldown_turns, time);
            st.cooldown_reason = 3;
            m_money -= cost;
            break;
        }

        // Option 2: re-arm to a different unit type in the same category
        if (m_unitsSelectedRearmUnitId <= 0)
            return;

        int toUnitId = m_unitsSelectedRearmUnitId;

        auto& rearmState = m_unitStates[m_unitsSelectedUnit];
        if (!spellcross_strategy::CanStartExclusiveUnitOperation(
                rearmState.cooldown_turns, rearmState.pending_kind, rearmState.pending_upgrade_id))
            return;

        const auto legalRearms = GetAvailableUnitTypesForUpgrade(u.unit_id);
        if (std::find(legalRearms.begin(), legalRearms.end(), toUnitId) == legalRearms.end())
            return;

        // Re-arm uses cost_upgrade from units.json
        int cost = GetUpgradeCost(u.unit_id, toUnitId);
        int time = GetUpgradeTime(toUnitId);

        if (m_money < cost)
        {
            spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Not enough money. Need %d, have %d.", cost, m_money),
                "Upgrade", wxOK | wxICON_WARNING, this);
            return;
        }

        wxString fromName = GetUnitDisplayName(u.unit_id);
        wxString toName = GetUnitDisplayName(toUnitId);

        int result = spellcross_dialog_ui::ShowThemedMessage(
            wxString::Format("Re-arm %s to %s for %d credits?\nAll tech upgrades will be lost.\nReady in %d turns.",
                fromName, toName, cost, time),
            "Re-arm", wxYES_NO | wxICON_QUESTION, this);

        if (result != wxYES)
            return;

        // Original BIG_MAP.SAV stores the current type and pending re-arm type
        // separately. Apply the type swap only when the timer completes.
        auto& st = m_unitStates[m_unitsSelectedUnit];
        st.pending_kind = 3;
        st.cooldown_reason = 3;
        st.pending_value = toUnitId;
        st.pending_cost = cost;
        st.pending_cancelable = true;
        st.cooldown_turns = time;
        m_money -= cost;
    }
    break;

    case UNITS_TAB_INFO:
        LeaveUnitsMode();
        return;

    default:
        break;
    }

    SaveStrategicState();
    RefreshUI();
    RefreshUnitsRoster();
    RefreshUnitsShopList();
    RefreshUnitsInfo(m_unitsSelectedUnit);
    RefreshUnitsActionButton();

    if (m_unitsLblMoneyValue)
        m_unitsLblMoneyValue->SetLabel(wxString::Format("%d", m_money));
}


void StrategicLevelFrame::OnUnitsDisband(wxCommandEvent&)
{
    if (m_unitsSelectedUnit < 0 || m_unitsSelectedUnit >= (int)m_playerUnits.size())
        return;

    if ((size_t)m_unitsSelectedUnit < m_unitStates.size())
    {
        const auto& st = m_unitStates[m_unitsSelectedUnit];
        if (!spellcross_strategy::CanStartExclusiveUnitOperation(
                st.cooldown_turns, st.pending_kind, st.pending_upgrade_id))
            return;
    }

    const auto& u = m_playerUnits[m_unitsSelectedUnit];

    int cost = GetUnitBuyCost(u.unit_id);
    int refund = cost > 0 ? cost / 2 : 0;

    int result = spellcross_dialog_ui::ShowThemedMessage(
        wxString::Format("Disband this unit for %d credits?", refund),
        "Disband", wxYES_NO | wxICON_QUESTION, this);

    if (result != wxYES)
        return;

    m_money += refund;

    // Remove every hierarchy reference to the concrete company before erasing
    // it from the strategic roster. Otherwise a discharged permanent unit can
    // remain as a ghost member/commander host in the formation tree.
    uint32_t disbandUid = 0;
    if (static_cast<size_t>(m_unitsSelectedUnit) < m_unitStates.size())
        disbandUid = m_unitStates[m_unitsSelectedUnit].uid;
    if (disbandUid != 0)
    {
        std::vector<std::string> slotsToClear;
        for (const auto& hs : m_hierarchySlots)
            if (hs.type == "unit" && hs.unit_uid == disbandUid)
                slotsToClear.push_back(hs.id);
        for (const auto& sid : slotsToClear)
            ClearHierarchySlot(sid);
        m_selectedUnitsForMission.erase(disbandUid);
    }

    m_playerUnits.erase(m_playerUnits.begin() + m_unitsSelectedUnit);
    if ((size_t)m_unitsSelectedUnit < m_unitStates.size())
        m_unitStates.erase(m_unitStates.begin() + m_unitsSelectedUnit);
    RebuildRosterRowUidsFromUnitStates();

    m_unitsSelectedUnit = -1;
    m_unitsSelectedUpgrade = (m_unitsCurrentTab == UNITS_TAB_RECRUIT) ? 1 : -1;
    m_unitsSelectedRearmUnitId = -1;

    SaveStrategicState();
    RefreshUI();
    RefreshUnitsRoster();
    RefreshUnitsShopList();
    RefreshUnitsInfo(m_unitsSelectedUnit);
    RefreshUnitsActionButton();

    if (m_unitsLblMoneyValue)
        m_unitsLblMoneyValue->SetLabel(wxString::Format("%d", m_money));
}

void StrategicLevelFrame::CompletePendingUnitOperation(size_t unitIndex)
{
    if (unitIndex >= m_unitStates.size() || unitIndex >= m_playerUnits.size())
        return;

    auto& st = m_unitStates[unitIndex];
    auto& u = m_playerUnits[unitIndex];
    if (st.pending_kind == 1)
    {
        const int q = std::clamp(st.pending_value, 0, RECRUIT_QUALITY_COUNT - 1);
        const int missing = 100 - std::clamp(u.health, 0, 100);
        const double kLossFactor[RECRUIT_QUALITY_COUNT] = { 1.0, 0.5, 0.0 };
        int xpLoss = (int)std::lround((double)st.experience * (double)missing / 100.0 * kLossFactor[q]);
        xpLoss = std::clamp(xpLoss, 0, st.experience);
        st.experience -= xpLoss;
        st.level = GetUnitExperienceLevel(u.unit_id, st.experience);
        u.health = 100;
    }
    else if (st.pending_kind == 2)
    {
        EnsureUpgradeDefsLoaded();
        const int upgId = st.pending_value;
        const auto newDef = m_upgradeDefs.find(upgId);
        if (newDef != m_upgradeDefs.end())
        {
            st.upgrades.erase(std::remove_if(st.upgrades.begin(), st.upgrades.end(), [&](int installedId) {
                const auto itInstalled = m_upgradeDefs.find(installedId);
                return itInstalled != m_upgradeDefs.end() &&
                    itInstalled->second.kind == newDef->second.kind;
                }), st.upgrades.end());
            if (std::find(st.upgrades.begin(), st.upgrades.end(), upgId) == st.upgrades.end())
                st.upgrades.push_back(upgId);
        }
    }
    else if (st.pending_kind == 3)
    {
        const int toUnitId = st.pending_value;
        if (toUnitId >= 0)
        {
            u.unit_id = toUnitId;
            st.upgrades.clear();
            st.experience = std::max(0, st.experience - st.experience / 5);
            st.level = GetUnitExperienceLevel(u.unit_id, st.experience);

            const uint32_t rearmedUid = st.uid;
            wxString display = GetUnitDisplayName(toUnitId);
            if (!st.custom_name.empty()) display = wxString::FromUTF8(st.custom_name);
            for (auto& hs : m_hierarchySlots)
            {
                if (hs.type == "unit" && hs.unit_uid == rearmedUid)
                {
                    hs.unit_display = display;
                    if (hs.label) hs.label->SetLabel(display);
                }
                if (hs.type == "commander" && hs.assigned_unit_uid == rearmedUid)
                {
                    hs.assigned_unit_display = display;
                    UpdateCommanderHierarchyLabel(hs.id);
                }
            }
        }
    }

    st.pending_kind = 0;
    st.pending_value = -1;
    st.pending_cost = 0;
    st.pending_cancelable = false;
}

bool StrategicLevelFrame::CancelPendingUnitOperation(size_t unitIndex, bool askConfirmation)
{
    if (unitIndex >= m_unitStates.size()) return false;
    auto& st = m_unitStates[unitIndex];

    bool canCancel = st.pending_kind != 0 && st.pending_cancelable;
    for (int slot = 0; slot < 3; ++slot)
        canCancel = canCancel || (st.pending_upgrade_id[slot] >= 0 && st.pending_upgrade_cancelable[slot]);
    if (!canCancel) return false;

    if (askConfirmation)
    {
        const int r = spellcross_dialog_ui::ShowThemedMessage(
            spellcross_ui_locale::Tr("strategic.unit_change_cancel.message",
                "Cancel the unit changes ordered this turn and refund the money?"),
            spellcross_ui_locale::Tr("strategic.unit_change_cancel.title", "Unit changes"),
            wxYES_NO | wxICON_QUESTION, this);
        if (r != wxYES) return false;
    }

    if (st.pending_kind != 0 && st.pending_cancelable)
    {
        m_money += std::max(0, st.pending_cost);
        st.pending_kind = 0;
        st.pending_value = -1;
        st.pending_cost = 0;
        st.pending_cancelable = false;
    }
    for (int slot = 0; slot < 3; ++slot)
    {
        if (st.pending_upgrade_id[slot] >= 0 && st.pending_upgrade_cancelable[slot])
        {
            m_money += std::max(0, st.pending_upgrade_cost[slot]);
            st.pending_upgrade_id[slot] = -1;
            st.pending_upgrade_turns[slot] = 0;
            st.pending_upgrade_cost[slot] = 0;
            st.pending_upgrade_cancelable[slot] = false;
        }
    }

    int remaining = (st.pending_kind != 0) ? st.cooldown_turns : 0;
    for (int slot = 0; slot < 3; ++slot)
        remaining = std::max(remaining, st.pending_upgrade_turns[slot]);
    st.cooldown_turns = remaining;
    if (remaining == 0) st.cooldown_reason = 0;

    SaveStrategicState();
    RefreshUI();
    return true;
}

void StrategicLevelFrame::ApplyUnitsCooldownTick()
{
    for (size_t i = 0; i < m_unitStates.size(); ++i)
    {
        auto& st = m_unitStates[i];

        // One strategic turn advances the ONE availability timer exactly once,
        // including battle return and newly bought units with no pending work.
        st.cooldown_turns = spellcross_strategy::AdvanceUnitCooldown(st.cooldown_turns);
        if (st.cooldown_turns == 0) st.cooldown_reason = 0;

        // Recruitment / re-arm (plus legacy single-upgrade saves) are
        // exclusive and complete only at the shared deadline.
        if (st.pending_kind != 0)
        {
            st.pending_cancelable = false;
            if (st.cooldown_turns == 0)
            {
                CompletePendingUnitOperation(i);
                // Older saves may contain an invalid overlap of exclusive
                // work and tech upgrades. Preserve the paid tech upgrades for
                // a subsequent lockout rather than silently discarding them.
                if (spellcross_strategy::HasPendingTechUpgrade(st.pending_upgrade_id))
                    for (int slot = 0; slot < 3; ++slot)
                        if (st.pending_upgrade_id[slot] >= 0)
                            st.cooldown_turns = spellcross_strategy::ExtendUnitCooldown(
                                st.cooldown_turns, st.pending_upgrade_turns[slot]);
            }
            continue;
        }

        // A standalone cooldown (new purchase or return from battle) must
        // retain its remaining turns; it must NOT be reset to zero here.
        if (!spellcross_strategy::HasPendingTechUpgrade(st.pending_upgrade_id))
            continue;

        // The per-category counts are retained only as cancellation metadata
        // for existing saves / orders. They do NOT independently finish work.
        for (int slot = 0; slot < 3; ++slot)
        {
            if (st.pending_upgrade_id[slot] < 0)
                continue;
            st.pending_upgrade_cancelable[slot] = false;
            st.pending_upgrade_turns[slot] =
                spellcross_strategy::AdvanceUnitCooldown(st.pending_upgrade_turns[slot]);
        }

        // Every ordered engine / weapon / armour upgrade finishes together,
        // after the longest required time has elapsed.
        if (st.cooldown_turns > 0)
            continue;

        EnsureUpgradeDefsLoaded();
        for (int slot = 0; slot < 3; ++slot)
        {
            if (st.pending_upgrade_id[slot] < 0)
                continue;
            const int upgId = st.pending_upgrade_id[slot];
            const auto newDef = m_upgradeDefs.find(upgId);
            if (newDef != m_upgradeDefs.end())
            {
                st.upgrades.erase(std::remove_if(st.upgrades.begin(), st.upgrades.end(), [&](int installedId) {
                    const auto itInstalled = m_upgradeDefs.find(installedId);
                    return itInstalled != m_upgradeDefs.end() &&
                        itInstalled->second.kind == newDef->second.kind;
                }), st.upgrades.end());
                if (std::find(st.upgrades.begin(), st.upgrades.end(), upgId) == st.upgrades.end())
                    st.upgrades.push_back(upgId);
            }
            st.pending_upgrade_id[slot] = -1;
            st.pending_upgrade_turns[slot] = 0;
            st.pending_upgrade_cost[slot] = 0;
            st.pending_upgrade_cancelable[slot] = false;
        }
    }
}

bool StrategicLevelFrame::IsTemporaryUnitIndex(size_t index) const
{
    return index < m_unitStates.size() && m_unitStates[index].temporary;
}

int StrategicLevelFrame::FindUnitIndexByUid(uint32_t uid) const
{
    if (uid == 0)
        return -1;
    for (size_t i = 0; i < m_unitStates.size() && i < m_playerUnits.size(); ++i)
        if (m_unitStates[i].uid == uid)
            return static_cast<int>(i);
    return -1;
}

void StrategicLevelFrame::RebuildRosterRowUidsFromUnitStates()
{
    uint32_t maxUid = 0;
    std::unordered_set<uint32_t> used;

    if (m_unitStates.size() > m_playerUnits.size())
        m_unitStates.resize(m_playerUnits.size());

    while (m_unitStates.size() < m_playerUnits.size())
    {
        UnitInstanceState st;
        st.uid = m_nextRosterUid++;
        m_unitStates.push_back(std::move(st));
    }

    for (auto& st : m_unitStates)
    {
        if (st.uid == 0 || used.count(st.uid) != 0)
        {
            while (m_nextRosterUid == 0 || used.count(m_nextRosterUid) != 0)
                ++m_nextRosterUid;
            st.uid = m_nextRosterUid++;
        }
        used.insert(st.uid);
        maxUid = std::max(maxUid, st.uid);
    }

    m_nextRosterUid = std::max<uint32_t>(m_nextRosterUid, maxUid + 1);
    m_rosterRowUids.clear();
    m_rosterRowUids.reserve(m_unitStates.size());
    for (const auto& st : m_unitStates)
        m_rosterRowUids.push_back(st.uid);
}

int StrategicLevelFrame::GetUnitExperienceLevel(int unitId, int experience) const
{
    const int xp = std::max(0, experience);
    if (m_spellData && m_spellData->units)
    {
        if (auto* rec = m_spellData->units->GetUnit(unitId))
        {
            int level = 1;
            while (rec->GetNextExperiencePts(1) != 0 && level < 12 &&
                xp >= rec->GetNextExperiencePts(level))
                ++level;
            return level;
        }
    }
    return std::clamp(xp / 100 + 1, 1, 12);
}

void StrategicLevelFrame::NormalizeCommanderIdentities()
{
    const size_t repaired = spellcross_strategy::EnsureUniqueCommanderUids(
        m_playerCommanders, m_availableCommanders, m_nextCommanderUid);
    if (repaired)
        spellcross_diag::Log(spellcross_diag::Level::Warning, "SAVE",
            "Repaired %llu missing/duplicate commander UIDs (kept first saved identity)",
            static_cast<unsigned long long>(repaired));
    m_commanderRankByUid.clear();
    for (const auto& commander : m_playerCommanders)
        m_commanderRankByUid[commander.uid] = commander.rank;
}

void StrategicLevelFrame::NormalizeStrategicUnitInstances()
{
    // Spellcross treats every company as a separate strategic object. Older
    // remake saves kept AddUnitToPlayer(count=N) as one stacked entry, which
    // made one click highlight/edit multiple companies at once. Split those
    // stacks once and keep one UnitInstanceState/UID per company from here on.
    std::vector<LevelData::PlayerUnitAdd> units;
    std::vector<UnitInstanceState> states;

    size_t reserveCount = 0;
    for (const auto& u : m_playerUnits)
        reserveCount += static_cast<size_t>(std::max(1, u.count));
    units.reserve(reserveCount);
    states.reserve(reserveCount);

    uint32_t maxUid = 0;
    for (const auto& st : m_unitStates)
        maxUid = std::max(maxUid, st.uid);
    m_nextRosterUid = std::max<uint32_t>(m_nextRosterUid, maxUid + 1);

    std::unordered_set<uint32_t> used;
    for (size_t i = 0; i < m_playerUnits.size(); ++i)
    {
        const auto& src = m_playerUnits[i];
        const int count = std::max(1, src.count);
        UnitInstanceState base;
        if (i < m_unitStates.size())
        {
            base = m_unitStates[i];
        }
        else
        {
            // LEVEL_xx.DEF AddUnitToPlayer(unit, level, health, name) stores
            // an experience LEVEL as its second argument. Seed the strategic
            // unit from that original value instead of treating it as a stack count.
            base.level = std::clamp(src.experience_level, 1, 12);
            // A mission-earned ArmyUnit carries its exact tactical XP in the
            // transient PlayerUnitAdd payload.  LEVEL_xx.DEF start units leave
            // this at zero and continue to derive XP from their declared level.
            base.experience = std::max(0, src.experience);
            if (base.experience <= 0 && m_spellData && m_spellData->units)
            {
                if (auto* rec = m_spellData->units->GetUnit(src.unit_id))
                    base.experience = std::max(0, rec->GetExperiencePts(base.level));
            }
            if (base.experience <= 0 && base.level > 1)
                base.experience = std::max(0, (base.level - 1) * 100);
            if (!src.extra.empty() && src.extra != "-")
                base.custom_name = spellcross_company::OriginalNameToUtf8(src.extra);
            base.temporary = src.temporary;
        }

        base.custom_name = spellcross_company::NormalizeStoredName(base.custom_name);

        for (int n = 0; n < count; ++n)
        {
            LevelData::PlayerUnitAdd one = src;
            one.count = 1;
            one.temporary = base.temporary;
            units.push_back(std::move(one));

            UnitInstanceState st = base;
            if (n != 0 || st.uid == 0 || used.count(st.uid) != 0)
            {
                while (m_nextRosterUid == 0 || used.count(m_nextRosterUid) != 0)
                    ++m_nextRosterUid;
                st.uid = m_nextRosterUid++;
            }
            used.insert(st.uid);
            st.experience = std::max(0, st.experience);
            // A legacy rescued Commando can carry XP above the reachable cap.
            // Restore the opening mission's authored rank only for that invalid
            // range, since a company can legitimately earn rank 12 in combat.
            if (src.unit_id == 3 && m_spellData && m_spellData->units)
            {
                if (auto* rec = m_spellData->units->GetUnit(src.unit_id))
                    if (rec->GetExperiencePts(12) > 0 && st.experience > rec->GetExperiencePts(12))
                        st.experience = rec->GetExperiencePts(6);
            }
            st.level = GetUnitExperienceLevel(src.unit_id, st.experience);
            states.push_back(std::move(st));
        }
    }

    m_playerUnits = std::move(units);
    m_unitStates = std::move(states);
    RebuildRosterRowUidsFromUnitStates();

    if (m_unitsSelectedUnit >= static_cast<int>(m_playerUnits.size()))
        m_unitsSelectedUnit = m_playerUnits.empty() ? -1 : static_cast<int>(m_playerUnits.size()) - 1;
}

void StrategicLevelFrame::RemoveTemporaryUnitsForCampaignTransition()
{
    for (size_t i = m_playerUnits.size(); i-- > 0; )
    {
        if (!IsTemporaryUnitIndex(i))
            continue;
        if (i < m_unitStates.size())
            m_selectedUnitsForMission.erase(m_unitStates[i].uid);
        m_playerUnits.erase(m_playerUnits.begin() + static_cast<std::ptrdiff_t>(i));
        if (i < m_unitStates.size())
            m_unitStates.erase(m_unitStates.begin() + static_cast<std::ptrdiff_t>(i));
    }
    RebuildRosterRowUidsFromUnitStates();
}

int StrategicLevelFrame::GetRecruitCost(int unitIndex, int quality) const
{
    if (unitIndex < 0 || unitIndex >= (int)m_playerUnits.size())
        return 0;

    if (quality < 0 || quality >= RECRUIT_QUALITY_COUNT)
        quality = 1;

    const auto& u = m_playerUnits[unitIndex];

    // JEDNOTKY.DEF has a dedicated replacement/reinforcement price field.
    // The extraction is exposed as cost_replace in data/units.json; use it
    // instead of deriving recruitment from the full purchase price.
    int baseReplaceCost = 0;
    auto itReplace = m_unitReplaceCosts.find(u.unit_id);
    if (itReplace != m_unitReplaceCosts.end())
        baseReplaceCost = itReplace->second;
    if (baseReplaceCost <= 0)
    {
        const int buyCost = GetUnitBuyCost(u.unit_id);
        baseReplaceCost = buyCost > 0 ? std::max(1, buyCost * 2 / 5) : 10;
    }

    const int damage = 100 - std::clamp(u.health, 0, 100);
    if (damage <= 0)
        return 0; // full strength, nothing to recruit

    // Quality multipliers are the reconstructed fixed game-wide policy; the
    // unit-specific base itself now comes from the original JEDNOTKY.DEF data.
    const int cost = (baseReplaceCost * damage * RECRUIT_QUALITY_COST_MULT[quality] + 9999) / 10000;
    return std::max(1, cost);
}

int StrategicLevelFrame::GetRecruitTime(int quality) const
{
    if (quality < 0 || quality >= RECRUIT_QUALITY_COUNT)
        return 1;
    return RECRUIT_QUALITY_TIME[quality];
}

int StrategicLevelFrame::GetUpgradeCost(int unitId, int toUnitId) const
{
    // Re-arm cost: use cost_upgrade from units.json for the TARGET unit type
    // This is the cost to change unit type within same category
    auto it = m_unitUpgradeCosts.find(toUnitId);
    if (it != m_unitUpgradeCosts.end() && it->second > 0)
        return it->second;

    // Fallback: if cost_upgrade not defined, use difference in buy costs
    int fromCost = GetUnitBuyCost(unitId);
    int toCost = GetUnitBuyCost(toUnitId);

    if (fromCost <= 0 || toCost <= 0)
        return 0;

    int diff = toCost - fromCost;
    if (diff < 0) diff = 0;
    return diff;
}

int StrategicLevelFrame::GetUpgradeTime(int toUnitId) const
{
    // Re-arm time: default is 1 turn for unit type change
    (void)toUnitId;
    return 1;
}

int StrategicLevelFrame::GetTechUpgradeCost(int upgradeId) const
{
    // Tech upgrade cost from UPGRADES.DEF (Engine/Weapon/Armour style)
    auto it = m_upgradeDefs.find(upgradeId);
    if (it != m_upgradeDefs.end())
        return it->second.price;

    // Unknown definition must not silently become a purchasable fake upgrade.
    return -1;
}

int StrategicLevelFrame::GetTechUpgradeTime(int upgradeId) const
{
    // Tech upgrade time from UPGRADES.DEF
    auto it = m_upgradeDefs.find(upgradeId);
    if (it != m_upgradeDefs.end())
        return std::max(1, it->second.time);

    return 0;
}

// Helper: get unit class category from JEDNOTKY.DEF (utype field)
// Returns: 0=air, 1=light, 2=armored, -1=unknown
// Uses the built-in SpellUnitRec methods for correct interpretation.
static int GetUnitTypeClassFromDef(SpellUnitRec* unitRec)
{
    if (!unitRec)
        return -1;
    // Use the canonical methods from SpellUnitRec which correctly interpret utype
    if (unitRec->isAir())
        return 0;
    if (unitRec->isLight())
        return 1;
    if (unitRec->isArmored())
        return 2;
    return -1;
}

wxString StrategicLevelFrame::GetUnitCategoryName(int unitId) const
{
    // PRIORITY 1: Use category from units.json (most accurate, user-defined)
    // This is the primary source for both Game mode and Editor mode.
    auto it = m_unitCategories.find(unitId);
    if (it != m_unitCategories.end() && !it->second.empty())
        return wxString::FromUTF8(it->second);

    // PRIORITY 2: Fallback to JEDNOTKY.DEF utype field
    if (m_spellData && m_spellData->units)
    {
        auto* unitRec = m_spellData->units->GetUnit(unitId);
        if (unitRec)
        {
            const int cls = GetUnitTypeClassFromDef(unitRec);
            switch (cls)
            {
            case 0: return "Aerial guns";  // Air units
            case 1: return "Infantry";     // Light units
            case 2: return "Artillery";    // Armored units
            default: break;
            }
        }
    }

    return "Other";
}

bool StrategicLevelFrame::CanUpgradeUnitTo(int fromUnitId, int toUnitId) const
{
    // Tactical-only transforms (including Fortress Destructor 73) must not
    // become persistent re-arm targets. Still allow a previously saved
    // transformed source unit to be rearmed back to a normal type.
    if (!spellcross_strategy::IsStrategicPurchasableUnitType(toUnitId))
        return false;

    // Check if units are in the same category
    wxString fromCat = GetUnitCategoryName(fromUnitId);
    wxString toCat = GetUnitCategoryName(toUnitId);

    if (fromCat != toCat)
        return false;

    // Check if upgrade is researched
    // For now, allow all same-category upgrades
    return true;
}

std::vector<int> StrategicLevelFrame::GetAvailableUpgradesForUnit(int unitId) const
{
    std::vector<int> result;
    EnsureUpgradeDefsLoaded();

    // RESEARCH.DEF UpgradeItem::Data() points at the real UPGRADES.DEF id.
    // Earlier restored builds accidentally used the research-item id itself,
    // which also made the original grouped upgrade list impossible to match.
    for (const auto& r : m_researchDb)
    {
        if (!r.flags.Contains("UpgradeItem"))
            continue;
        if (m_gameModeEnabled && !m_researchCompleted.count(r.id))
            continue;

        const int upgradeId = (r.data >= 0) ? r.data : r.id;
        const auto def = m_upgradeDefs.find(upgradeId);
        // UPGRADES.DEF is authoritative. Missing definition/suitability means
        // unavailable, never "compatible with everything".
        if (def == m_upgradeDefs.end() || def->second.suitableTypes.empty() ||
            !def->second.suitableTypes.count(unitId))
            continue;
        if (std::find(result.begin(), result.end(), upgradeId) == result.end())
            result.push_back(upgradeId);
    }

    std::sort(result.begin(), result.end());
    return result;
}

std::vector<int> StrategicLevelFrame::GetAvailableUnitTypesForUpgrade(int unitId) const
{
    std::vector<int> result;

    if (!m_spellData || !m_spellData->units)
        return result;

    // Canonical original weapon groups used by re-armament.  The catch-all
    // "Other" bucket in units.json is a BUY-screen convenience, not a weapon
    // class: Hummer, radar and Mi-24 must not become mutually convertible.
    auto rearmGroup = [](int id) -> int
    {
        if (id >= 0 && id <= 9) return 1;                         // Infantry
        if ((id >= 10 && id <= 14) || id == 17 ||
            id == 35 || id == 36 || id == 73) return 2;           // Tanks
        if (id == 15 || id == 16 || (id >= 18 && id <= 20) ||
            id == 33 || id == 34) return 3;                       // Transporters
        if (id >= 21 && id <= 23) return 4;                       // Anti-aircraft
        if (id >= 24 && id <= 28) return 5;                       // Artillery
        if (id == 30 || id == 31) return 6;                       // Radars
        return 0;                                                  // No re-arm group
    };

    const int group = rearmGroup(unitId);
    if (group == 0)
        return result;

    for (int i = 0; i < m_spellData->units->Count(); ++i)
    {
        if (i == unitId || rearmGroup(i) != group ||
            !spellcross_strategy::IsStrategicPurchasableUnitType(i))
            continue;

        // Target must still be a normal strategic Alliance unit and must be
        // available at this point in the campaign. This excludes Renegades,
        // commanders, convoys and every scenario-only actor even if their raw
        // JEDNOTKY.DEF combat class resembles the source unit.
        const auto cat = m_unitCategories.find(i);
        if (cat == m_unitCategories.end() || cat->second.empty() ||
            cat->second == "Other Side units")
            continue;
        if (GetUnitBuyCost(i) <= 0)
            continue;
        if (m_gameModeEnabled && !IsCampaignUnitUnlocked(i))
            continue;

        result.push_back(i);
    }

    return result;
}
