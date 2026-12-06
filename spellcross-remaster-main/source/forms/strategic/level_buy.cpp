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
#include "../../strategic_commander_experience_rules.h"
#include "../../strategic_buy_variant_rules.h"

#include <wx/spinctrl.h>
#include <wx/choicdlg.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>

using spellcross_level_detail::BundledDataDir;
using spellcross_level_detail::ParseJsonStringField;
using spellcross_level_detail::trim;
using spellcross_level_detail::to_upper;
using spellcross_level_detail::LocalizedOriginalRankAbbrev;
using spellcross_level_detail::ParseJsonIntField;
using spellcross_level_detail::GetStableBaseDir;
using spellcross_level_detail::kStrategicScreenH;
using spellcross_level_detail::kStrategicScreenW;
using spellcross_level_detail::kCleanButtonHeight;
using spellcross_level_detail::kCleanUiGap;
using spellcross_level_detail::kCleanUiMargin;
using spellcross_level_detail::kCleanSidebarWidth;
using spellcross_level_detail::BindStrategicScreenSlice;
using spellcross_level_detail::CreateStrategicButton;
using spellcross_level_detail::RetailOriginalText;
using spellcross_level_detail::BindListGridOverlay;

static std::filesystem::path GetUnitsJsonPath()
{
    return BundledDataDir() / "units.json";
}


static bool LoadUnitCostsFromJson(const std::filesystem::path& path,
    std::unordered_map<int, int>& outCosts,
    std::unordered_map<int, std::string>* outCategories = nullptr,
    std::unordered_map<int, int>* outUpgradeCosts = nullptr,
    std::unordered_map<int, int>* outReplaceCosts = nullptr)
{
    std::ifstream file(path);
    if (!file.is_open())
        return false;

    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string content = buffer.str();
    if (content.empty())
        return false;

    int depth = 0;
    bool inString = false;
    bool escaped = false;
    size_t objStart = std::string::npos;

    for (size_t i = 0; i < content.size(); ++i)
    {
        char c = content[i];
        if (inString)
        {
            if (escaped)
            {
                escaped = false;
            }
            else if (c == '\\')
            {
                escaped = true;
            }
            else if (c == '"')
            {
                inString = false;
            }
            continue;
        }

        if (c == '"')
        {
            inString = true;
            continue;
        }

        if (c == '{')
        {
            if (depth == 0)
                objStart = i;
            ++depth;
        }
        else if (c == '}')
        {
            if (depth > 0)
            {
                --depth;
                if (depth == 0 && objStart != std::string::npos)
                {
                    const std::string obj = content.substr(objStart, i - objStart + 1);
                    int index = -1;
                    int cost = -1;
                    if (ParseJsonIntField(obj, "index", index) && ParseJsonIntField(obj, "cost_buy", cost))
                    {
                        outCosts[index] = cost;
                        if (outCategories)
                        {
                            std::string cat;
                            if (ParseJsonStringField(obj, "category", cat) && !cat.empty())
                                (*outCategories)[index] = cat;
                        }
                        if (outUpgradeCosts)
                        {
                            int upgCost = 0;
                            if (ParseJsonIntField(obj, "cost_upgrade", upgCost))
                                (*outUpgradeCosts)[index] = upgCost;
                        }
                        if (outReplaceCosts)
                        {
                            int replaceCost = 0;
                            if (ParseJsonIntField(obj, "cost_replace", replaceCost))
                                (*outReplaceCosts)[index] = replaceCost;
                        }
                    }
                    objStart = std::string::npos;
                }
            }
        }
    }

    return !outCosts.empty();
}


bool StrategicLevelFrame::EnsureUnitCostsLoaded()
{
    if (m_unitCostsLoaded)
        return true;

    m_unitCosts.clear();
    m_unitUpgradeCosts.clear();
    m_unitReplaceCosts.clear();
    const auto path = GetUnitsJsonPath();
    if (!LoadUnitCostsFromJson(path, m_unitCosts, &m_unitCategories, &m_unitUpgradeCosts, &m_unitReplaceCosts))
    {
        spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Units pricing file not found or invalid.\nExpected: %s", path.string().c_str()),
            "Units pricing", wxOK | wxICON_WARNING, this);
        return false;
    }

    m_unitCostsLoaded = true;
    return true;
}

int StrategicLevelFrame::GetUnitBuyCost(int unit_id) const
{
    auto it = m_unitCosts.find(unit_id);
    if (it == m_unitCosts.end())
        return -1;
    return it->second;
}

void StrategicLevelFrame::GetOriginalBuyLimits(int& maxUnits, int& maxCommanders)
{
    LoadRanksTable();

    // Rank is derived from the two authoritative progress counters.  Older
    // autosaves (and saves made by the pre-restoration wx buy page) can carry
    // a stale rank field, which made the restored BUY page believe that every
    // free slot was locked even though the campaign had already progressed.
    RecomputePlayerRank();

    maxUnits = 32;
    maxCommanders = 14;
    if (const CommanderRankRec* rank = FindRankRec(m_player.rank))
    {
        maxUnits = std::clamp(rank->max_units, 0, 32);
        maxCommanders = std::clamp(rank->max_commanders, 0, 14);
    }

    // Compatibility for saves produced before the Original UI enforced the
    // rank limits: never render already-owned permanent units/commanders as
    // being outside the available roster.  Advance only to the smallest
    // original rank capacity that can contain the existing roster; this does
    // not grant a free extra slot when the roster is exactly at its valid cap.
    int ownedUnits = 0;
    for (size_t i = 0; i < m_playerUnits.size(); ++i)
        if (!IsTemporaryUnitIndex(i))
            ++ownedUnits;
    if (ownedUnits > maxUnits)
    {
        int compatible = 32;
        for (const auto& r : m_ranks)
        {
            const int cap = std::clamp(r.max_units, 0, 32);
            if (cap >= ownedUnits)
                compatible = std::min(compatible, cap);
        }
        maxUnits = std::max(maxUnits, compatible);
    }

    const int ownedCommanders = static_cast<int>(m_playerCommanders.size());
    if (ownedCommanders > maxCommanders)
    {
        int compatible = 14;
        for (const auto& r : m_ranks)
        {
            const int cap = std::clamp(r.max_commanders, 0, 14);
            if (cap >= ownedCommanders)
                compatible = std::min(compatible, cap);
        }
        maxCommanders = std::max(maxCommanders, compatible);
    }
}

std::vector<StrategicLevelFrame::OriginalBuyRow> StrategicLevelFrame::BuildOriginalBuyRows()
{
    EnsureResearchLoaded();
    EnsureUnitCostsLoaded();

    int maxUnits = 32;
    int maxCommanders = 14;
    GetOriginalBuyLimits(maxUnits, maxCommanders);

    int ownedUnits = 0;
    for (size_t i = 0; i < m_playerUnits.size(); ++i)
        if (!IsTemporaryUnitIndex(i))
            ++ownedUnits;
    const bool unitSlotAvailable = ownedUnits < maxUnits;
    const bool commanderSlotAvailable = static_cast<int>(m_playerCommanders.size()) < maxCommanders;

    struct Group
    {
        wxString title;
        std::vector<OriginalBuyRow> rows;
    };
    std::array<Group, 7> groups = {{
        { RetailOriginalText(m_spellData, "BIG_MAP", 15, spellcross_ui_locale::Tr("buy.category.infantry", "Infantry")), {} },
        { RetailOriginalText(m_spellData, "BIG_MAP", 16, spellcross_ui_locale::Tr("buy.category.tanks", "Tanks")), {} },
        { RetailOriginalText(m_spellData, "BIG_MAP", 17, spellcross_ui_locale::Tr("buy.category.artillery", "Artillery")), {} },
        { RetailOriginalText(m_spellData, "BIG_MAP", 20, spellcross_ui_locale::Tr("buy.category.transporters", "Transporters")), {} },
        { RetailOriginalText(m_spellData, "BIG_MAP", 18, spellcross_ui_locale::Tr("buy.category.radars", "Radars")), {} },
        { RetailOriginalText(m_spellData, "BIG_MAP", 19, spellcross_ui_locale::Tr("buy.category.air_defense", "Air defense")), {} },
        { RetailOriginalText(m_spellData, "BIG_MAP", 21, spellcross_ui_locale::Tr("buy.category.other", "Other")), {} }
    }};

    if (m_spellData && m_spellData->units)
    {
        for (const auto* unit : m_spellData->units->GetUnits())
        {
            if (!unit)
                continue;
            const int tid = unit->type_id;
            // UDES type 35 is the folded-turret tactical state; the player
            // buys type 36 and can fold it in battle using the original action.
            if (!spellcross_strategy::IsStrategicPurchasableUnitType(tid))
                continue;
            const int cost = GetUnitBuyCost(tid);
            if (cost <= 0)
                continue;

            // The original buy list only exposes technology which has become
            // available on this strategic level.
            if (m_gameModeEnabled && !IsCampaignUnitUnlocked(tid))
                continue;

            std::string category;
            if (auto it = m_unitCategories.find(tid); it != m_unitCategories.end())
                category = it->second;

            int group = -1;
            if (tid == 30 || tid == 31)
                group = 4; // the two Universal/Radar variants are a native group
            else if (category == "Infantry")
                group = 0;
            else if (category == "Tanks")
                group = 1;
            else if (category == "Artillery")
                group = 2;
            else if (category == "Transporters")
                group = 3;
            else if (category == "AA units" || category == "Aerial guns")
                group = 5;
            else if (category == "Other")
                group = 6;
            else
                continue; // Other Side and scenario-only units are not purchasable here.

            OriginalBuyRow row;
            row.kind = OriginalBuyRowKind::Unit;
            row.label = GetUnitDisplayName(tid);
            row.id = tid;
            row.enabled = unitSlotAvailable && m_money >= cost;
            groups[static_cast<size_t>(group)].rows.push_back(std::move(row));
        }
    }

    std::vector<OriginalBuyRow> result;
    for (const auto& group : groups)
    {
        if (group.rows.empty())
            continue;
        result.push_back({ OriginalBuyRowKind::Heading, group.title, -1, true });
        result.insert(result.end(), group.rows.begin(), group.rows.end());
        result.push_back({ OriginalBuyRowKind::Spacer, wxString(), -1, false });
    }

    if (!m_availableCommanders.empty())
    {
        result.push_back({ OriginalBuyRowKind::Heading, RetailOriginalText(m_spellData, "OTHER", 27, spellcross_ui_locale::Tr("strategic.commanders", "Commanders")), -1, true });
        for (int i = 0; i < static_cast<int>(m_availableCommanders.size()); ++i)
        {
            const auto& commander = m_availableCommanders[static_cast<size_t>(i)];
            OriginalBuyRow row;
            row.kind = OriginalBuyRowKind::Commander;
            row.label = LocalizedOriginalRankAbbrev(m_spellData, commander.rank) + L" " + wxString::FromUTF8(commander.name);
            row.id = i;
            row.enabled = commanderSlotAvailable;
            result.push_back(std::move(row));
        }
    }

    while (!result.empty() && result.back().kind == OriginalBuyRowKind::Spacer)
        result.pop_back();
    return result;
}


// ============================================================
//  Buy / Sell page
// ============================================================

static constexpr long kBuyHdrSentinel = -1L;
static constexpr wxUIntPtr kBuyCmdBase = static_cast<wxUIntPtr>(0x40000000);

void StrategicLevelFrame::BuildBuyPage()
{
    if (!m_buyMainPanel) return;

    // Original 640 px layout: 332 + 243 px content and a 65 px control rail.
    auto* mainSizer = new wxBoxSizer(wxHORIZONTAL);

    // ---------------------------------------------------------------------
    // LEFT: Rosters
    // ---------------------------------------------------------------------
    auto* leftPanel = new spellcross_strategic_ui::Panel(m_buyMainPanel);
    BindStrategicScreenSlice(leftPanel, m_spellData, "VMB_FULL.LZ",
        wxRect(0, 0, 332, kStrategicScreenH));
    auto* leftSizer = new wxBoxSizer(wxVERTICAL);

    // Unit roster (top)
    {
        auto* unitLabel = new wxStaticText(leftPanel, wxID_ANY, "Player units:");
        unitLabel->SetFont(m_fontText);
        leftSizer->Add(unitLabel, 0, wxALL, 4);

        auto* unitRoster = new spellcross_strategic_ui::List(leftPanel, wxID_ANY,
            wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL);
        unitRoster->SetFont(m_fontText);

        // Exactly the needed columns (no empty columns).
        unitRoster->InsertColumn(0, spellcross_ui_locale::Tr("strategic.unit", "Unit"));
        unitRoster->InsertColumn(1, "HP");

        BindListGridOverlay(unitRoster);
        leftSizer->Add(unitRoster, 3, wxALL | wxEXPAND, 4);
        m_buyUnitRoster = unitRoster;
    }

    // Commander roster (bottom)
    {
        auto* cmdLabel = new wxStaticText(leftPanel, wxID_ANY, "Commanders:");
        cmdLabel->SetFont(m_fontText);
        leftSizer->Add(cmdLabel, 0, wxALL, 4);

        auto* cmdRoster = new spellcross_strategic_ui::List(leftPanel, wxID_ANY,
            wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL);
        cmdRoster->SetFont(m_fontText);

        // Exactly the needed columns (no empty columns).
        cmdRoster->InsertColumn(0, spellcross_ui_locale::Tr("strategic.commander", "Commander"));
        cmdRoster->InsertColumn(1, RetailOriginalText(m_spellData, "OTHER", 54, spellcross_ui_locale::Tr("strategic.rank", "Rank")));

        BindListGridOverlay(cmdRoster);
        leftSizer->Add(cmdRoster, 1, wxALL | wxEXPAND, 4);
        m_buyCmdRoster = cmdRoster;
    }

    leftPanel->SetSizer(leftSizer);
    // Original VMB layout splits at x=332 inside the 575 px strategic surface.
    mainSizer->Add(leftPanel, 332, wxEXPAND);

    // ---------------------------------------------------------------------
    // MIDDLE: Shop + info + buy/sell action
    // ---------------------------------------------------------------------
    auto* midPanel = new spellcross_strategic_ui::Panel(m_buyMainPanel);
    BindStrategicScreenSlice(midPanel, m_spellData, "VMB_FULL.LZ",
        wxRect(332, 0, kStrategicScreenW - 332, kStrategicScreenH));
    auto* midSizer = new wxBoxSizer(wxVERTICAL);

    // Tab toggles (Buy / Sell)
    {
        auto* tabRow = new wxBoxSizer(wxHORIZONTAL);

        auto* btnTabBuy = new spellcross_strategic_ui::Button(midPanel, wxID_ANY, "Buy");
        btnTabBuy->SetMinSize(wxSize(-1, kCleanButtonHeight));
        btnTabBuy->SetFont(m_fontText);
        btnTabBuy->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            m_buyTabSell = false;
            RefreshBuyShopList();
            });

        auto* btnTabSell = new spellcross_strategic_ui::Button(midPanel, wxID_ANY, "Sell");
        btnTabSell->SetMinSize(wxSize(-1, kCleanButtonHeight));
        btnTabSell->SetFont(m_fontText);
        btnTabSell->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            m_buyTabSell = true;
            RefreshBuyShopList();
            });

        tabRow->Add(btnTabBuy, 1, wxEXPAND | wxRIGHT, 4);
        tabRow->Add(btnTabSell, 1, wxEXPAND);
        midSizer->Add(tabRow, 0, wxALL | wxEXPAND, 8);
    }

    // Shop list (single column; width auto-resized)
    m_buyShopList = new spellcross_strategic_ui::List(midPanel, wxID_ANY,
        wxDefaultPosition, wxDefaultSize,
        wxLC_REPORT | wxLC_NO_HEADER | wxLC_SINGLE_SEL | wxLC_NO_SORT_HEADER);
    m_buyShopList->SetFont(m_fontText);
    m_buyShopList->InsertColumn(0, "", wxLIST_FORMAT_LEFT, -1);

    m_buyShopList->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& ev) {
        const long row = ev.GetIndex();
        if (!m_buyShopList || row < 0) return;
        const wxUIntPtr data = m_buyShopList->GetItemData(row);
        if (data == static_cast<wxUIntPtr>(kBuyHdrSentinel)) {
            m_buyShopList->SetItemState(row, 0, wxLIST_STATE_SELECTED);
            return;
        }
        RefreshBuyInfo(static_cast<long>(data));
        });

    m_buyShopList->Bind(wxEVT_SIZE, [this](wxSizeEvent& ev) {
        ev.Skip();
        if (!m_buyShopList) return;
        const int w = m_buyShopList->GetClientSize().GetWidth();
        if (w > 0) m_buyShopList->SetColumnWidth(0, w);
        });

    BindListGridOverlay(m_buyShopList);
    midSizer->Add(m_buyShopList, 1, wxLEFT | wxRIGHT | wxEXPAND, 8);

    // Time + Cost row
    {
        auto* priceRow = new wxBoxSizer(wxHORIZONTAL);

        m_buyTimeLabel = new wxStaticText(midPanel, wxID_ANY, "Time: -");
        m_buyTimeLabel->SetFont(m_fontText);

        m_buyCostLabel = new wxStaticText(midPanel, wxID_ANY, "Cost: -");
        m_buyCostLabel->SetFont(m_fontText);

        priceRow->Add(m_buyTimeLabel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 20);
        priceRow->Add(m_buyCostLabel, 0, wxALIGN_CENTER_VERTICAL);

        midSizer->Add(priceRow, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);
    }

    // Buy/Sell action button
    m_btnBuyAction = new spellcross_strategic_ui::Button(midPanel, ID_BTN_BUY_ACTION, "Buy");
    m_btnBuyAction->SetMinSize(wxSize(-1, kCleanButtonHeight));
    m_btnBuyAction->SetFont(m_fontText);
    m_btnBuyAction->Enable(false);
    midSizer->Add(m_btnBuyAction, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 8);

    midPanel->SetSizer(midSizer);
    mainSizer->Add(midPanel, kStrategicScreenW - 332, wxEXPAND);

    // ---------------------------------------------------------------------
    // RIGHT: Sidebar (status + all buttons) – no duplicates
    // ---------------------------------------------------------------------
    auto* sidePanel = new spellcross_strategic_ui::Panel(m_buyMainPanel);
    sidePanel->SetMinSize(wxSize(1, 1));
    auto* sideSizer = new wxBoxSizer(wxVERTICAL);

    // Status box (same two-column form layout as the main page).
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
        makeStatusRow(spellcross_ui_locale::Tr("strategic.money_caption", "Money:"), m_buyLblMoneyCaption, m_buyLblMoneyValue);
        makeStatusRow(spellcross_ui_locale::Tr("strategic.research_caption", "Research:"), m_buyLblResearchCaption, m_buyLblResearchValue);
        makeStatusRow(spellcross_ui_locale::Tr("strategic.turn_caption", "Turn:"), m_buyLblTurnCaption, m_buyLblTurnValue);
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
    btnStrategicMap->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnShowStrategicMap(ev); });

    auto* btnHierarchy = makeBtn(spellcross_ui_locale::Tr("strategic.hierarchy", "Hierarchy"), "hierarchy");
    btnHierarchy->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnShowHierarchy(ev); });

    auto* btnUnits = makeBtn(RetailOriginalText(m_spellData, "OTHER", 26, spellcross_ui_locale::Tr("strategic.units", "Units")), "units");
    btnUnits->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); EnterUnitsMode(); });

    auto* btnBuySell = makeBtn(spellcross_ui_locale::Tr("strategic.buy_sell", "Buy / Sell"), "buy_sell");
    btnBuySell->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { LeaveBuyMode(); });

    auto* btnResearch = makeBtn(spellcross_ui_locale::Tr("strategic.research", "Research"), "research");
    btnResearch->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnResearch(ev); });

    auto* btnInfo = makeBtn("Info", "info");
    btnInfo->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnShowInfo(ev); });

    auto* btnResources = makeBtn(spellcross_ui_locale::Tr("strategic.resources", "Resources"), "resources");
    btnResources->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnShowResources(ev); });

    auto* btnStats = makeBtn(spellcross_ui_locale::Tr("strategic.statistics", "Statistics"), "statistics");
    btnStats->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnShowStats(ev); });

    auto* btnLaunch = makeBtn(RetailOriginalText(m_spellData, "BUTTONS", 36, spellcross_ui_locale::Tr("strategic.launch_mission", "Launch mission")));
    btnLaunch->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnLaunch(ev); });
    // Launch mission must only be enabled on the Strategic map page.
    btnLaunch->Enable(false);

    auto* btnEndTurn = CreateStrategicButton(sidePanel, wxID_ANY,
        "End turn", m_fontText, m_palette.buttonText, m_palette.buttonBackground,
        wxSize(kCleanSidebarWidth - 2 * kCleanUiMargin, kCleanButtonHeight));
    btnEndTurn->Bind(wxEVT_BUTTON, [this](wxCommandEvent& ev) { LeaveBuyMode(); OnEndTurn(ev); });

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

    m_buyMainPanel->SetSizer(mainSizer);
}

void StrategicLevelFrame::RefreshBuyInfo(long data)
{
    if (!m_buyTimeLabel || !m_buyCostLabel || !m_btnBuyAction) return;
    m_btnBuyAction->Enable(false);

    if (data < 0 || data == (long)kBuyHdrSentinel) {
        m_buyTimeLabel->SetLabel("Time: -");
        m_buyCostLabel->SetLabel("Cost: -");
        return;
    }

    if (!m_buyTabSell)
    {
        // Buy mode
        if ((wxUIntPtr)data >= kBuyCmdBase) {
            // Commander
            m_buyTimeLabel->SetLabel("Time: 1");
            m_buyCostLabel->SetLabel("Cost: 0");
            m_btnBuyAction->SetLabel("Buy");
            m_btnBuyAction->Enable((int)m_playerCommanders.size() < 14);
        }
        else {
            // Unit
            const int tid = (int)data;
            const int cost = GetUnitBuyCost(tid);
            m_buyTimeLabel->SetLabel("Time: 1");
            m_buyCostLabel->SetLabel(cost > 0 ? wxString::Format("Cost: %d", cost) : wxString("Cost: ?"));
            m_btnBuyAction->SetLabel("Buy");
            m_btnBuyAction->Enable(cost > 0 && m_money >= cost);
        }
    }
    else
    {
        // Sell mode
        const int idx = (int)data;
        if (idx >= 0 && idx < (int)m_playerUnits.size()) {
            const auto& u = m_playerUnits[idx];
            const int cost = GetUnitBuyCost(u.unit_id);
            const int refund = cost > 0 ? cost / 2 : 0;
            m_buyTimeLabel->SetLabel("Time: 1");
            m_buyCostLabel->SetLabel(refund > 0 ? wxString::Format("Cost: %d", refund) : wxString("Cost: ?"));
            m_btnBuyAction->SetLabel("Sell");
            m_btnBuyAction->Enable(refund > 0);
        }
    }
}

void StrategicLevelFrame::RefreshBuyRosters()
{
    if (!m_buyUnitRoster || !m_buyCmdRoster) return;

    // Refresh unit roster
    m_buyUnitRoster->DeleteAllItems();
    for (const auto& u : m_playerUnits) {
        const long idx = m_buyUnitRoster->GetItemCount();
        m_buyUnitRoster->InsertItem(idx, GetUnitDisplayName(u.unit_id));
        m_buyUnitRoster->SetItem(idx, 1, wxString::Format("%d%%", u.health));
        if (u.health < 100)
            m_buyUnitRoster->SetItemTextColour(idx, spellcross_strategic_ui::Inactive());
    }

    // Refresh commander roster
    m_buyCmdRoster->DeleteAllItems();
    for (const auto& c : m_playerCommanders) {
        const long idx = m_buyCmdRoster->GetItemCount();
        m_buyCmdRoster->InsertItem(idx, wxString::FromUTF8(c.name));
        m_buyCmdRoster->SetItem(idx, 1, GetRankAbbrev(c.rank));
    }

    // Column widths (avoid empty space / extra columns)
    {
        int w = 0, h = 0;
        if (m_buyUnitRoster)
        {
            m_buyUnitRoster->GetClientSize(&w, &h);
            const int hpW = 55;
            m_buyUnitRoster->SetColumnWidth(1, hpW);
            m_buyUnitRoster->SetColumnWidth(0, std::max(80, w - hpW - 6));
        }
        if (m_buyCmdRoster)
        {
            m_buyCmdRoster->GetClientSize(&w, &h);
            const int rankW = 70;
            m_buyCmdRoster->SetColumnWidth(1, rankW);
            m_buyCmdRoster->SetColumnWidth(0, std::max(90, w - rankW - 6));
        }
    }

}

void StrategicLevelFrame::RefreshBuyShopList()
{
    EnsureResearchLoaded();
    EnsureUnitCostsLoaded();
    if (!m_buyShopList) return;

    m_buyShopList->Freeze();
    m_buyShopList->DeleteAllItems();

    const wxColour clrHdr = m_palette.heading;
    const wxColour clrNorm = m_palette.text;
    const wxColour clrGrey(0x60, 0x60, 0x60);
    long row = 0;

    auto addHdr = [&](const wxString& lbl) {
        m_buyShopList->InsertItem(row, lbl);
        m_buyShopList->SetItemData(row, kBuyHdrSentinel);
        m_buyShopList->SetItemTextColour(row, clrHdr);
        ++row;
        };

    if (!m_buyTabSell)
    {
        // Buy mode - categorized shop list
        if (m_spellData && m_spellData->units)
        {
            struct UE { int type_id; wxString name; int cost; };
            const std::vector<std::string> catOrder = { "Infantry","Artillery","Transporters","Aerial guns","Other" };
            std::map<std::string, std::vector<UE>> byCat;

            for (const auto* unit : m_spellData->units->GetUnits())
            {
                if (!unit) continue;
                if (!spellcross_strategy::IsStrategicPurchasableUnitType(unit->type_id))
                    continue;
                const int cost = GetUnitBuyCost(unit->type_id);
                if (cost <= 0) continue;

                // Game mode filter
                if (m_gameModeEnabled && !IsCampaignUnitUnlocked(unit->type_id))
                    continue;

                std::string cat = "Other";
                auto it = m_unitCategories.find(unit->type_id);
                if (it != m_unitCategories.end() && !it->second.empty())
                    cat = it->second;
                byCat[cat].push_back({ unit->type_id, wxString(char2wstringCP895(unit->name)), cost });
            }

            for (const auto& catName : catOrder) {
                auto it = byCat.find(catName);
                if (it == byCat.end() || it->second.empty()) continue;
                addHdr(wxString::FromUTF8(catName));
                for (const auto& ue : it->second) {
                    m_buyShopList->InsertItem(row, wxString("  ") + ue.name);
                    m_buyShopList->SetItemData(row, static_cast<wxUIntPtr>(ue.type_id));
                    m_buyShopList->SetItemTextColour(row, m_money >= ue.cost ? clrNorm : clrGrey);
                    ++row;
                }
            }
        }

        // Commanders
        if (!m_availableCommanders.empty()) {
            addHdr("Commanders");
            for (int ci = 0; ci < (int)m_availableCommanders.size(); ++ci) {
                const auto& c = m_availableCommanders[ci];
                m_buyShopList->InsertItem(row,
                    wxString("  ") + wxString::FromUTF8(c.name)
                    + " (" + GetRankAbbrev(c.rank) + ")");
                m_buyShopList->SetItemData(row, kBuyCmdBase + (wxUIntPtr)ci);
                m_buyShopList->SetItemTextColour(row,
                    (int)m_playerCommanders.size() < 14 ? clrNorm : clrGrey);
                ++row;
            }
        }
    }
    else
    {
        // Sell mode - owned units list
        if (!m_playerUnits.empty()) {
            struct SE { int idx; wxString name; int refund; };
            const std::vector<std::string> catOrder = { "Infantry","Artillery","Transporters","Aerial guns","Other" };
            std::map<std::string, std::vector<SE>> byCat;

            for (int i = 0; i < (int)m_playerUnits.size(); ++i) {
                const auto& u = m_playerUnits[i];
                const int cost = GetUnitBuyCost(u.unit_id);
                std::string cat = "Other";
                auto it = m_unitCategories.find(u.unit_id);
                if (it != m_unitCategories.end() && !it->second.empty())
                    cat = it->second;
                byCat[cat].push_back({ i, GetUnitDisplayName(u.unit_id), cost > 0 ? cost / 2 : 0 });
            }

            for (const auto& catName : catOrder) {
                auto it = byCat.find(catName);
                if (it == byCat.end() || it->second.empty()) continue;
                addHdr(wxString::FromUTF8(catName));
                for (const auto& se : it->second) {
                    wxString lbl = wxString("  ") + se.name;
                    if (se.refund > 0) lbl += wxString::Format(" (%d)", se.refund);
                    m_buyShopList->InsertItem(row, lbl);
                    m_buyShopList->SetItemData(row, static_cast<wxUIntPtr>(se.idx));
                    m_buyShopList->SetItemTextColour(row, clrNorm);
                    ++row;
                }
            }
        }
        else {
            m_buyShopList->InsertItem(row, "  No units to sell.");
            m_buyShopList->SetItemData(row, kBuyHdrSentinel);
            m_buyShopList->SetItemTextColour(row, clrGrey);
        }
    }

    const int lw = m_buyShopList->GetClientSize().GetWidth();
    m_buyShopList->SetColumnWidth(0, lw > 0 ? lw : wxLIST_AUTOSIZE);
    m_buyShopList->Thaw();

    RefreshBuyInfo(-1);
}


void StrategicLevelFrame::ShowBuyPanel(bool show)
{
    // IMPORTANT: hide/show via the ROOT sizer, otherwise the hidden panel can still reserve space
    // and the visible one ends up with 0 height (symptom: Buy/Sell looks like it did not load).
    wxWindow* root = nullptr;
    if (m_normalLayoutPanel)
        root = m_normalLayoutPanel->GetParent();
    else if (m_buyMainPanel)
        root = m_buyMainPanel->GetParent();

    if (root && root->GetSizer())
    {
        wxSizer* sz = root->GetSizer();
        if (m_normalLayoutPanel) sz->Show(m_normalLayoutPanel, !show, true);
        if (m_buyMainPanel)     sz->Show(m_buyMainPanel, show, true);
        if (m_unitsMainPanel)   sz->Show(m_unitsMainPanel, false, true);
        root->Layout();
    }
    else
    {
        // Fallback: plain Show/Hide (works, but can leave stale layout on some platforms).
        if (m_normalLayoutPanel) m_normalLayoutPanel->Show(!show);
        if (m_buyMainPanel)      m_buyMainPanel->Show(show);
        if (m_unitsMainPanel)    m_unitsMainPanel->Show(false);
        Layout();
    }
}

void StrategicLevelFrame::PostFixBuyLayout()
{
    if (!m_buyModeActive || !m_buyMainPanel)
        return;

    // Now that the panel is truly visible and has a real size, rebuild lists + enforce column widths.
    m_buyMainPanel->Layout();
    Layout();

    RefreshBuyRosters();
    RefreshBuyShopList();

    if (m_buyShopList)
    {
        const int w = m_buyShopList->GetClientSize().GetWidth();
        if (w > 0)
            m_buyShopList->SetColumnWidth(0, w);
    }

    if (m_buyUnitRoster)
    {
        int cw = 0, ch = 0;
        m_buyUnitRoster->GetClientSize(&cw, &ch);
        const int hpW = 70;
        const int unitW = std::max(100, cw - hpW - 4);
        if (m_buyUnitRoster->GetColumnCount() >= 2)
        {
            m_buyUnitRoster->SetColumnWidth(1, hpW);
            m_buyUnitRoster->SetColumnWidth(0, unitW);
        }
    }

    if (m_buyCmdRoster)
    {
        int cw = 0, ch = 0;
        m_buyCmdRoster->GetClientSize(&cw, &ch);
        const int rankW = 70;
        const int nameW = std::max(90, cw - rankW - 4);
        if (m_buyCmdRoster->GetColumnCount() >= 2)
        {
            m_buyCmdRoster->SetColumnWidth(1, rankW);
            m_buyCmdRoster->SetColumnWidth(0, nameW);
        }
    }

    Refresh();
}

void StrategicLevelFrame::EnterBuyMode()
{
    m_buyModeActive = true;

    ShowBuyPanel(true);

    // Defer the expensive refresh until after wx has assigned a real size to the shown panel.
    // (Without this, list controls often report 0 width on first open.)
    CallAfter(&StrategicLevelFrame::PostFixBuyLayout);

    // Update status labels immediately
    if (m_buyLblMoneyValue) m_buyLblMoneyValue->SetLabel(wxString::Format("%d", m_money));
    if (m_buyLblResearchValue) m_buyLblResearchValue->SetLabel(wxString::Format("%d", m_research));
    if (m_buyLblTurnValue) m_buyLblTurnValue->SetLabel(wxString::Format("%d", m_turn));
}

void StrategicLevelFrame::LeaveBuyMode()
{
    m_buyModeActive = false;

    ShowBuyPanel(false);

    RefreshUI();
    Refresh();
}

void StrategicLevelFrame::OnBuyShop(wxCommandEvent&)
{
    if (m_buyModeActive)
        LeaveBuyMode();
    else {
        if (m_researchMode) LeaveResearchMode();
        if (m_unitsModeActive) LeaveUnitsMode();
        EnterBuyMode();
    }
}

void StrategicLevelFrame::OnBuyAction(wxCommandEvent&)
{
    if (!m_buyShopList) return;
    const long sel = m_buyShopList->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0) return;
    const wxUIntPtr data = m_buyShopList->GetItemData(sel);
    if (data == static_cast<wxUIntPtr>(kBuyHdrSentinel)) return;

    EnsureUnitCostsLoaded();

    if (!m_buyTabSell)
    {
        // BUY
        if (data >= kBuyCmdBase) {
            // Commander
            const int ci = (int)(data - kBuyCmdBase);
            if (ci >= (int)m_availableCommanders.size()) return;
            if ((int)m_playerCommanders.size() >= 14) {
                spellcross_dialog_ui::ShowThemedMessage("Commander limit reached (14).", "Buy", wxOK | wxICON_INFORMATION, this);
                return;
            }
            m_playerCommanders.push_back(m_availableCommanders[(size_t)ci]);
            m_availableCommanders.clear();
        }
        else {
            // Unit
            const int tid = (int)data;
            if (!spellcross_strategy::IsStrategicPurchasableUnitType(tid))
                return;
            const int cost = GetUnitBuyCost(tid);
            if (cost <= 0) { spellcross_dialog_ui::ShowThemedMessage("No price defined.", "Buy", wxOK | wxICON_WARNING, this); return; }
            if (m_money < cost) {
                spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Not enough money. Need %d, have %d.", cost, m_money),
                    "Buy", wxOK | wxICON_WARNING, this);
                return;
            }
            // Keep a concrete state for every purchased company, including
            // purchases made through the older (non-native) BUY screen.
            while (m_unitStates.size() < m_playerUnits.size())
            {
                UnitInstanceState existing;
                existing.uid = m_nextRosterUid++;
                m_unitStates.push_back(existing);
            }
            LevelData::PlayerUnitAdd add;
            add.unit_id = tid; add.count = 1; add.health = 100; add.extra = "-";
            m_playerUnits.push_back(add);
            UnitInstanceState state;
            state.uid = m_nextRosterUid++;
            state.cooldown_turns = 2;
                state.cooldown_reason = 4;
            m_unitStates.push_back(state);
            RebuildRosterRowUidsFromUnitStates();
            m_money -= cost;
        }
    }
    else
    {
        // SELL
        const int idx = (int)data;
        if (idx < 0 || idx >= (int)m_playerUnits.size()) return;
        const auto& u = m_playerUnits[idx];
        const int cost = GetUnitBuyCost(u.unit_id);
        if (cost <= 0) { spellcross_dialog_ui::ShowThemedMessage("No price defined.", "Sell", wxOK | wxICON_WARNING, this); return; }
        if (static_cast<size_t>(idx) < m_unitStates.size() &&
            m_unitStates[idx].cooldown_turns > 0)
            return;

        uint32_t uid = static_cast<size_t>(idx) < m_unitStates.size()
            ? m_unitStates[idx].uid : 0;
        if (uid != 0)
        {
            std::vector<std::string> slotsToClear;
            for (const auto& hs : m_hierarchySlots)
                if (hs.type == "unit" && hs.unit_uid == uid)
                    slotsToClear.push_back(hs.id);
            for (const auto& slot : slotsToClear)
                ClearHierarchySlot(slot);
            m_selectedUnitsForMission.erase(uid);
        }
        m_money += cost / 2;
        m_playerUnits.erase(m_playerUnits.begin() + idx);
        if (static_cast<size_t>(idx) < m_unitStates.size())
            m_unitStates.erase(m_unitStates.begin() + idx);
        RebuildRosterRowUidsFromUnitStates();
    }

    SaveStrategicState();
    RefreshUI();
    RefreshBuyRosters();
    RefreshBuyShopList();
}

static std::filesystem::path FindCommanderNamesDefPath()
{
    namespace fs = std::filesystem;
    std::error_code ec;

    const fs::path base = GetStableBaseDir();
    const std::vector<fs::path> candidates = {
        BundledDataDir() / "C_NAMES.DEF",
        base / "data" / "C_NAMES.DEF",
        base / "C_NAMES.DEF",
        fs::current_path(ec) / "data" / "C_NAMES.DEF",
        fs::current_path(ec) / "C_NAMES.DEF",
        fs::path("C_NAMES.DEF"),
    };

    for (const auto& p : candidates)
    {
        if (!p.empty() && fs::exists(p, ec))
            return p;
    }
    return {};
}

bool StrategicLevelFrame::EnsureCommanderNamesLoaded()
{
    if (m_commanderNamesLoaded)
        return true;

    m_commanderNames.clear();
    const auto p = FindCommanderNamesDefPath();
    if (p.empty())
    {
        m_commanderNamesLoaded = true; // avoid spamming warnings
        return false;
    }

    std::ifstream f(p);
    if (!f)
        return false;

    std::string line;
    while (std::getline(f, line))
    {
        line = trim(line);
        if (line.empty())
            continue;
        m_commanderNames.push_back(line);
    }

    m_commanderNamesLoaded = true;
    return !m_commanderNames.empty();
}

wxString StrategicLevelFrame::GetRankAbbrev(int rank) const
{
    // HODNOSTI.CZ/ENG stores nine (full rank, abbreviated rank) pairs.
    return LocalizedOriginalRankAbbrev(m_spellData, rank);
}

void StrategicLevelFrame::MaybeGenerateCommanderOffer()
{
    // Enforce windowed limit: max 2 per 25 turns.
    if (m_turn >= m_cmdGenWindowStartTurn + 25)
    {
        m_cmdGenWindowStartTurn = m_turn;
        m_cmdGenCountInWindow = 0;
    }
    if (m_cmdGenCountInWindow >= 2)
        return;

    if (!EnsureCommanderNamesLoaded())
        return;

    // Already have an offer in this turn (shouldn't happen if we clear on end-turn).
    if (!m_availableCommanders.empty())
        return;

    // Chance: tweak here if you want different pacing.
    const int chancePercent = 20; // 20% per turn => many "rolls" but capped to 2 per 25 turns.
    if ((std::rand() % 100) >= chancePercent)
        return;

    // Pick random unique name (avoid duplicates among owned + current offer).
    auto nameTaken = [&](const std::string& n) -> bool
        {
            for (const auto& c : m_playerCommanders) if (to_upper(c.name) == to_upper(n)) return true;
            for (const auto& c : m_availableCommanders) if (to_upper(c.name) == to_upper(n)) return true;
            return false;
        };

    std::string name;
    for (int tries = 0; tries < 32; ++tries)
    {
        const std::string& cand = m_commanderNames[(size_t)(std::rand() % (int)m_commanderNames.size())];
        if (!cand.empty() && !nameTaken(cand))
        {
            name = cand;
            break;
        }
    }
    if (name.empty())
        name = m_commanderNames[(size_t)(std::rand() % (int)m_commanderNames.size())];

    // A retail recruit is already a First Lieutenant (rank 1) and carries
    // that rank's starting battle count: 6 with unmodified HODNOSTI.DEF.
    // The HODNOSTI thresholds are cumulative; starting at zero would make
    // the first promotion take longer than in retail.
    LoadRanksTable();
    CommanderRec rec;
    rec.name = name;
    rec.rank = 1;
    rec.battles_fought = spellcross_strategy::InitialCommanderBattles(rec.rank, m_ranks);

    m_availableCommanders.push_back(rec);
    m_cmdGenCountInWindow += 1;
}

void StrategicLevelFrame::OnBuyCommander(wxCommandEvent&)
{
    LoadRanksTable();
    RecomputePlayerRank();
    int maxCommanders = 0;
    if (const CommanderRankRec* rank = FindRankRec(m_player.rank))
        maxCommanders = std::clamp(rank->max_commanders, 0, 14);

    if ((int)m_playerCommanders.size() >= maxCommanders)
    {
        spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Commander limit reached (%d).", maxCommanders),
            "Buy commander", wxOK | wxICON_INFORMATION, this);
        return;
    }

    if (m_availableCommanders.empty())
    {
        spellcross_dialog_ui::ShowThemedMessage("No commanders available this turn.", "Buy commander", wxOK | wxICON_INFORMATION, this);
        return;
    }

    wxDialog dlg(this, wxID_ANY, "Buy commander", wxDefaultPosition, wxSize(420, 360));
    dlg.SetFont(m_fontText);
    auto* rootSizer = new wxBoxSizer(wxVERTICAL);

    auto* lbl = new wxStaticText(&dlg, wxID_ANY, "Available commanders:");
    lbl->SetFont(m_fontText);
    rootSizer->Add(lbl, 0, wxLEFT | wxRIGHT | wxTOP, 10);

    auto* list = new wxListBox(&dlg, wxID_ANY);
    list->SetFont(m_fontText);

    for (const auto& c : m_availableCommanders)
        list->Append(wxString::FromUTF8(c.name) + " (" + GetRankAbbrev(c.rank) + ")");

    if (list->GetCount() > 0)
        list->SetSelection(0);

    rootSizer->Add(list, 1, wxALL | wxEXPAND, 10);

    auto* btnSizer = new wxBoxSizer(wxHORIZONTAL);
    auto* btnBuy = new spellcross_strategic_ui::Button(&dlg, wxID_OK, "Buy");
    auto* btnCancel = new spellcross_strategic_ui::Button(&dlg, wxID_CANCEL, "Cancel");
    btnBuy->SetFont(m_fontText);
    btnCancel->SetFont(m_fontText);
    btnSizer->AddStretchSpacer(1);
    btnSizer->Add(btnBuy, 0, wxRIGHT, 8);
    btnSizer->Add(btnCancel, 0);
    rootSizer->Add(btnSizer, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 10);

    dlg.SetSizerAndFit(rootSizer);

    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return;

    int sel = list->GetSelection();
    if (sel == wxNOT_FOUND || sel >= (int)m_availableCommanders.size())
        return;

    // Buy: move from offers to owned. (No selling.)
    m_playerCommanders.push_back(m_availableCommanders[(size_t)sel]);
    m_availableCommanders.clear();

    SaveStrategicState();
    RefreshUI();
}

void StrategicLevelFrame::OnBuyUnits(wxCommandEvent&)
{
    if (!m_spellData || !m_spellData->units)
    {
        spellcross_dialog_ui::ShowThemedMessage("Units data not loaded.", "Buy units", wxOK | wxICON_WARNING, this);
        return;
    }
    if (!EnsureUnitCostsLoaded())
        return;

    wxDialog dlg(this, wxID_ANY, "Buy units", wxDefaultPosition, wxSize(420, 480));
    dlg.SetFont(m_fontText);
    auto* rootSizer = new wxBoxSizer(wxVERTICAL);

    auto* lbl = new wxStaticText(&dlg, wxID_ANY, "Select unit:");
    lbl->SetFont(m_fontText);
    rootSizer->Add(lbl, 0, wxLEFT | wxRIGHT | wxTOP, 10);

    auto* list = new wxListBox(&dlg, wxID_ANY);
    list->SetFont(m_fontText);
    std::vector<int> unit_ids;
    std::vector<int> unit_costs;
    unit_ids.reserve(m_spellData->units->GetUnits().size());
    unit_costs.reserve(m_spellData->units->GetUnits().size());
    for (const auto* unit : m_spellData->units->GetUnits())
    {
        if (!unit)
            continue;
        unit_ids.push_back(unit->type_id);
        int cost = GetUnitBuyCost(unit->type_id);
        unit_costs.push_back(cost);
        wxString label = wxString::Format("#%02d: %s", unit->type_id, wxString(char2wstringCP895(unit->name)));
        if (cost > 0)
            label += wxString::Format(" (%d)", cost);
        list->Append(label);
    }
    if (!unit_ids.empty())
        list->SetSelection(0);
    rootSizer->Add(list, 1, wxALL | wxEXPAND, 10);

    auto* countSizer = new wxBoxSizer(wxHORIZONTAL);
    auto* countLabel = new wxStaticText(&dlg, wxID_ANY, "Count:");
    countLabel->SetFont(m_fontText);
    countSizer->Add(countLabel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    auto* spinCount = new wxSpinCtrl(&dlg, wxID_ANY, "1", wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 1, 99, 1);
    spinCount->SetFont(m_fontText);
    countSizer->Add(spinCount, 0);
    rootSizer->Add(countSizer, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);

    auto* btnSizer = new wxBoxSizer(wxHORIZONTAL);
    auto* btnBuy = new spellcross_strategic_ui::Button(&dlg, wxID_OK, "Buy");
    auto* btnCancel = new spellcross_strategic_ui::Button(&dlg, wxID_CANCEL, "Cancel");
    btnBuy->SetFont(m_fontText);
    btnCancel->SetFont(m_fontText);
    btnSizer->AddStretchSpacer(1);
    btnSizer->Add(btnBuy, 0, wxRIGHT, 8);
    btnSizer->Add(btnCancel, 0);
    rootSizer->Add(btnSizer, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 10);

    dlg.SetSizerAndFit(rootSizer);

    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return;

    int sel = list->GetSelection();
    if (sel == wxNOT_FOUND || sel >= (int)unit_ids.size())
    {
        spellcross_dialog_ui::ShowThemedMessage("No unit selected.", "Buy units", wxOK | wxICON_WARNING, this);
        return;
    }
    if (sel >= (int)unit_costs.size() || unit_costs[sel] <= 0)
    {
        spellcross_dialog_ui::ShowThemedMessage("Selected unit has no price defined.", "Buy units", wxOK | wxICON_WARNING, this);
        return;
    }

    const int count = spinCount->GetValue();
    const int unitCost = unit_costs[sel];
    const int totalCost = unitCost * count;
    if (m_money < totalCost)
    {
        spellcross_dialog_ui::ShowThemedMessage(wxString::Format("Not enough money. Need %d, you have %d.", totalCost, m_money),
            "Buy units", wxOK | wxICON_WARNING, this);
        return;
    }

    //LevelData::PlayerUnitAdd add;
    //add.unit_id = unit_ids[sel];
    //add.count = count;
    //add.health = 100;
    //add.extra = "-";

    //auto it = std::find_if(m_playerUnits.begin(), m_playerUnits.end(),
    //    [&](const LevelData::PlayerUnitAdd& u)
    //    {
    //        return u.unit_id == add.unit_id && u.health == add.health;
    //    });
    //if(it != m_playerUnits.end())
    //    it->count += add.count;
    //else
    //    m_playerUnits.push_back(add);

    // v OnBuyUnits(): místo agregace přidej 'count' kusů jako samostatné položky
    LevelData::PlayerUnitAdd addProto;
    addProto.unit_id = unit_ids[sel];
    addProto.health = 100;
    addProto.extra = "-";

    while (m_unitStates.size() < m_playerUnits.size())
    {
        UnitInstanceState existing;
        existing.uid = m_nextRosterUid++;
        m_unitStates.push_back(existing);
    }
    for (int i = 0; i < count; ++i)
    {
        LevelData::PlayerUnitAdd add = addProto;
        add.count = 1; // per-instance
        m_playerUnits.push_back(add);
        UnitInstanceState state;
        state.uid = m_nextRosterUid++;
        state.cooldown_turns = 2;
                state.cooldown_reason = 4;
        m_unitStates.push_back(state);
    }
    RebuildRosterRowUidsFromUnitStates();

    m_money -= totalCost;
    SaveStrategicState();
    RefreshUI();
}

void StrategicLevelFrame::OnSellUnits(wxCommandEvent&)
{
    if (m_playerUnits.empty())
    {
        spellcross_dialog_ui::ShowThemedMessage("No units to sell.", "Sell units", wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!EnsureUnitCostsLoaded())
        return;

    struct SellEntry
    {
        int index = -1;
        int unit_id = -1;
        int count = 0;
        int health = 0;
        int cost = -1;
    };

    std::vector<SellEntry> entries;
    entries.reserve(m_playerUnits.size());

    wxDialog dlg(this, wxID_ANY, "Sell units", wxDefaultPosition, wxSize(420, 480));
    dlg.SetFont(m_fontText);
    auto* rootSizer = new wxBoxSizer(wxVERTICAL);

    auto* lbl = new wxStaticText(&dlg, wxID_ANY, "Select unit:");
    lbl->SetFont(m_fontText);
    rootSizer->Add(lbl, 0, wxLEFT | wxRIGHT | wxTOP, 10);

    auto* list = new wxListBox(&dlg, wxID_ANY);
    list->SetFont(m_fontText);
    for (size_t i = 0; i < m_playerUnits.size(); ++i)
    {
        const auto& u = m_playerUnits[i];
        SellEntry entry;
        entry.index = static_cast<int>(i);
        entry.unit_id = u.unit_id;
        entry.count = u.count;
        entry.health = u.health;
        entry.cost = GetUnitBuyCost(u.unit_id);
        entries.push_back(entry);

        wxString label = wxString::Format("%s x%d", GetUnitDisplayName(u.unit_id), u.count);
        if (entry.cost > 0)
            label += wxString::Format(" (sell %d)", entry.cost / 2);
        else
            label += " (no price)";
        list->Append(label);
    }
    if (!entries.empty())
        list->SetSelection(0);
    rootSizer->Add(list, 1, wxALL | wxEXPAND, 10);

    auto* countSizer = new wxBoxSizer(wxHORIZONTAL);
    auto* countLabel = new wxStaticText(&dlg, wxID_ANY, "Count:");
    countLabel->SetFont(m_fontText);
    countSizer->Add(countLabel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    auto* spinCount = new wxSpinCtrl(&dlg, wxID_ANY, "1", wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 1, 99, 1);
    spinCount->SetFont(m_fontText);
    countSizer->Add(spinCount, 0);
    rootSizer->Add(countSizer, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);

    auto updateSpinRange = [&]()
        {
            int sel = list->GetSelection();
            if (sel == wxNOT_FOUND || sel >= (int)entries.size())
                return;
            int maxCount = std::max(1, entries[sel].count);
            spinCount->SetRange(1, maxCount);
            if (spinCount->GetValue() > maxCount)
                spinCount->SetValue(maxCount);
        };
    updateSpinRange();
    list->Bind(wxEVT_LISTBOX, [&](wxCommandEvent&) { updateSpinRange(); });

    auto* btnSizer = new wxBoxSizer(wxHORIZONTAL);
    auto* btnSell = new spellcross_strategic_ui::Button(&dlg, wxID_OK, "Sell");
    auto* btnCancel = new spellcross_strategic_ui::Button(&dlg, wxID_CANCEL, "Cancel");
    btnSell->SetFont(m_fontText);
    btnCancel->SetFont(m_fontText);
    btnSizer->AddStretchSpacer(1);
    btnSizer->Add(btnSell, 0, wxRIGHT, 8);
    btnSizer->Add(btnCancel, 0);
    rootSizer->Add(btnSizer, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 10);

    dlg.SetSizerAndFit(rootSizer);

    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return;

    int sel = list->GetSelection();
    if (sel == wxNOT_FOUND || sel >= (int)entries.size())
    {
        spellcross_dialog_ui::ShowThemedMessage("No unit selected.", "Sell units", wxOK | wxICON_WARNING, this);
        return;
    }

    const auto& entry = entries[sel];
    if (entry.cost <= 0)
    {
        spellcross_dialog_ui::ShowThemedMessage("Selected unit has no price defined.", "Sell units", wxOK | wxICON_WARNING, this);
        return;
    }

    int sellCount = spinCount->GetValue();
    if (sellCount <= 0)
        return;
    if (sellCount > entry.count)
        sellCount = entry.count;

    if (entry.index < 0 || entry.index >= (int)m_playerUnits.size())
        return;
    if (static_cast<size_t>(entry.index) < m_unitStates.size() &&
        m_unitStates[entry.index].cooldown_turns > 0)
        return;

    const int refund = (entry.cost * sellCount) / 2;
    m_money += refund;

    auto& unit = m_playerUnits[entry.index];
    unit.count -= sellCount;
    if (unit.count <= 0)
    {
        const uint32_t uid = static_cast<size_t>(entry.index) < m_unitStates.size()
            ? m_unitStates[entry.index].uid : 0;
        if (uid != 0)
        {
            std::vector<std::string> slotsToClear;
            for (const auto& hs : m_hierarchySlots)
                if (hs.type == "unit" && hs.unit_uid == uid)
                    slotsToClear.push_back(hs.id);
            for (const auto& slot : slotsToClear)
                ClearHierarchySlot(slot);
            m_selectedUnitsForMission.erase(uid);
        }
        m_playerUnits.erase(m_playerUnits.begin() + entry.index);
        if (static_cast<size_t>(entry.index) < m_unitStates.size())
            m_unitStates.erase(m_unitStates.begin() + entry.index);
        RebuildRosterRowUidsFromUnitStates();
    }

    SaveStrategicState();
    RefreshUI();
}

