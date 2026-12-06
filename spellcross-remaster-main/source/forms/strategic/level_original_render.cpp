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

void StrategicLevelFrame::RefreshOriginalStrategicView()
{
    if (!m_originalStrategicPanel)
        return;
    if (!m_originalStrategicDirty && m_originalStrategicBitmap.IsOk())
        return;

    m_originalStrategicError.clear();
    m_originalScrollbarValue = nullptr;

    if (!m_spellData)
    {
        m_originalStrategicBitmap = wxBitmap();
        m_originalStrategicError = "Original UI: SpellData is not available.";
        m_originalStrategicDirty = false;
        m_originalStrategicPanel->Refresh();
        return;
    }

    const int levelNum = StrategicLevelNumberFromPath(m_level.source_path);
    if (levelNum < 0)
    {
        m_originalStrategicBitmap = wxBitmap();
        m_originalStrategicError = "Original UI: cannot determine LEVEL_XX from: " +
            wxString::FromUTF8(m_level.source_path.c_str());
        m_originalStrategicDirty = false;
        m_originalStrategicPanel->Refresh();
        return;
    }
    if (levelNum < 2)
    {
        m_originalStrategicBitmap = wxBitmap();
        m_originalStrategicError = wxString::Format(
            "Original UI: LEVEL_%02d is the intro/tactical level and has no original strategic map.",
            levelNum);
        m_originalStrategicDirty = false;
        m_originalStrategicPanel->Refresh();
        return;
    }

    if (m_visibleTerritory.empty())
        ApplyTerritoryVisibility();

    StrategicOriginalRenderer::MapState state;
    state.level = levelNum;
    state.hoverTerritory = (m_originalStrategicScreen == OriginalStrategicScreen::Map)
        ? m_hoverTerritory : 0;
    state.animationPhase = m_originalStrategicAnimPhase;
    int maxId = 0;
    for (const auto& t : m_level.territories)
        maxId = std::max(maxId, t.id);
    state.territories.assign(static_cast<std::size_t>(std::max(1, maxId + 1)),
        StrategicOriginalRenderer::TerritoryVisualState::Hidden);

    for (const auto& t : m_level.territories)
    {
        const int tid = t.id;
        if (tid <= 0 || tid >= static_cast<int>(state.territories.size()))
            continue;

        const bool owned = std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid)
            != m_ownedTerritories.end();
        const bool visible = !m_gameModeEnabled ||
            (tid < static_cast<int>(m_visibleTerritory.size()) && m_visibleTerritory[tid] != 0);

        state.territories[static_cast<std::size_t>(tid)] = owned
            ? StrategicOriginalRenderer::TerritoryVisualState::Revealed
            : (visible ? StrategicOriginalRenderer::TerritoryVisualState::EnemyHatched
                       : StrategicOriginalRenderer::TerritoryVisualState::Hidden);
    }

    // Asset loader is deliberately redundant. Normally COMMON.FS is opened with
    // DELZ_ALL and returns decoded LZ resources. In real user builds, however,
    // strategic DEF files may be opened from an extracted temp tree, COMMON.FS
    // may come from another installation, or an older cache may be in use.
    // Try the archive first, then the known decoded/exported folders.
    std::vector<std::filesystem::path> originalAssetDirs;
    auto addAssetDir = [&](const std::filesystem::path& d)
    {
        if (d.empty()) return;
        std::error_code ec;
        if (!std::filesystem::exists(d, ec) || !std::filesystem::is_directory(d, ec))
            return;
        for (const auto& e : originalAssetDirs)
            if (e == d) return;
        originalAssetDirs.push_back(d);
    };

    addAssetDir(std::filesystem::path(m_level.source_path).parent_path());
    addAssetDir(std::filesystem::current_path() / "temp" / "COMMON");
    addAssetDir(std::filesystem::current_path() / "temp" / "common");
    addAssetDir(std::filesystem::path(m_spellData->data_path));
    addAssetDir(std::filesystem::path(m_spellData->data_path) / "COMMON");
    addAssetDir(std::filesystem::path(m_spellData->data_path) / "common");
    addAssetDir(std::filesystem::path(m_spellData->cd_data_path));
    addAssetDir(std::filesystem::path(m_spellData->cd_data_path) / "COMMON");
    addAssetDir(std::filesystem::path(m_spellData->cd_data_path) / "common");

    auto loader = [this, originalAssetDirs](const std::string& name, std::vector<std::uint8_t>& out) -> bool
    {
        out.clear();

        // 1) Preferred source: live COMMON.FS archive.
        if (m_spellData && m_spellData->GetCommonFS())
        {
            std::uint8_t* data = nullptr;
            int size = 0;
            if (m_spellData->GetCommonFS()->GetFile(name.c_str(), &data, &size) == 0 && data && size > 0)
            {
                out.assign(data, data + size);
                return true;
            }
        }

        // 2) Fallback: decoded/exported files (notably Release/temp/COMMON).
        for (const auto& dir : originalAssetDirs)
        {
            const std::filesystem::path p = dir / std::filesystem::path(name);
            std::ifstream f(p, std::ios::binary);
            if (!f)
                continue;
            out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            if (!out.empty())
                return true;
        }
        return false;
    };

    StrategicOriginalRenderer renderer;
    StrategicOriginalRenderer::RgbImage rgb;
    std::string error;
    bool rendered = false;
    switch (m_originalStrategicScreen)
    {
    case OriginalStrategicScreen::Hierarchy:
        rendered = renderer.RenderHierarchy(loader, rgb, &error);
        break;
    case OriginalStrategicScreen::Units:
        rendered = renderer.RenderUnits(loader, rgb, &error);
        break;
    case OriginalStrategicScreen::Buy:
    {
        StrategicOriginalRenderer::BuyState buyState;
        GetOriginalBuyLimits(buyState.maxPermanentUnits, buyState.maxCommanders);
        rendered = renderer.RenderBuy(loader, buyState, rgb, &error);
        break;
    }
    case OriginalStrategicScreen::Research:
        EnsureResearchLoaded();
        rendered = renderer.RenderResearch(loader, rgb, &error);
        break;
    case OriginalStrategicScreen::Info:
        EnsureResearchLoaded();
        rendered = renderer.RenderInfo(loader, rgb, &error);
        break;
    case OriginalStrategicScreen::Resources:
        RefreshResourcesPage();
        rendered = renderer.RenderResources(loader, rgb, &error);
        break;
    case OriginalStrategicScreen::Stats:
        LoadRanksTable();
        RecomputePlayerRank();
        rendered = renderer.RenderStats(loader, rgb, &error);
        break;
    case OriginalStrategicScreen::Options:
    {
        StrategicOriginalRenderer::OptionsState optionsState;
        SpellMap* spellMap = m_main ? m_main->GetSpellMap() : nullptr;
        const double gamma = spellMap ? spellMap->GetGamma() : 1.3;
        optionsState.gammaPercent = std::clamp(
            static_cast<int>(std::lround((gamma - 0.5) * (100.0 / 1.5))), 0, 100);
        if (m_spellData && m_spellData->midi)
            optionsState.musicPercent = std::clamp(
                static_cast<int>(std::lround(m_spellData->midi->GetVolume() * 100.0)), 0, 100);
        if (m_spellData && m_spellData->sounds && m_spellData->sounds->channels)
            optionsState.soundPercent = std::clamp(
                static_cast<int>(std::lround(m_spellData->sounds->channels->GetVolume() * 100.0)), 0, 100);
        rendered = renderer.RenderOptions(loader, optionsState, rgb, &error);
        break;
    }
    case OriginalStrategicScreen::Map:
    default:
        rendered = renderer.RenderStrategicMap(loader, state, rgb, &error);
        break;
    }
    if (!rendered || rgb.rgb.empty())
    {
        m_originalStrategicBitmap = wxBitmap();
        m_originalStrategicError = "Original UI renderer: " + wxString::FromUTF8(error.c_str());
        m_originalStrategicDirty = false;
        m_originalStrategicPanel->SetToolTip(m_originalStrategicError);
        m_originalStrategicPanel->Refresh();
        return;
    }

    OriginalUiPalette nativeUiPal{};
    const bool haveNativeUiPal = OriginalBuildUiPalette(loader, nativeUiPal);

    wxImage image(rgb.width, rgb.height, true);
    if (image.IsOk() && image.GetData())
        std::memcpy(image.GetData(), rgb.rgb.data(), rgb.rgb.size());

    // --------------------------------------------------------------------
    // Dynamic original-map layer. Everything below is drawn into the same
    // logical 640x480 framebuffer; no legacy wx controls overlap this view.
    // --------------------------------------------------------------------
    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Map)
    {
        SpellFont* font = m_spellData->font;
        const wxColour listBg(24, 61, 26);
        const wxColour grid(31, 76, 32);
        const wxColour frame(135, 132, 120);
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& heading = colours.category;
        const wxColour& dim = colours.blocked;
        const wxColour cooldown(132, 72, 72);
        const wxRect mapListViewport(kOriginalListX, kOriginalListY, kOriginalListW, kOriginalListH);

        // Central mission-unit panel (original game builds this dynamically).

        // Ensure one UID per rendered unit instance, shared with the current UI.
        int totalRows = 0;
        for (const auto& u : m_playerUnits)
            totalRows += std::max(0, u.count);
        if (static_cast<int>(m_rosterRowUids.size()) != totalRows)
        {
            m_rosterRowUids.clear();
            m_rosterRowUids.reserve(static_cast<size_t>(totalRows));
            for (int i = 0; i < totalRows; ++i)
                m_rosterRowUids.push_back(m_nextRosterUid++);
        }
        const std::vector<uint32_t> activeFormationCommanders = GetActiveFormationCommanderUids();
        const int specialCommanderRows = static_cast<int>(activeFormationCommanders.size());
        const int unitHeadingY = 66 + specialCommanderRows * kOriginalUnitRowH;
        const int unitRowsY = kOriginalUnitRowsY + specialCommanderRows * kOriginalUnitRowH;
        const int visibleUnitRows = std::max(1, (432 - unitRowsY) / kOriginalUnitRowH);
        const int maxScroll = std::max(0, totalRows - visibleUnitRows);
        m_originalUnitScroll = std::clamp(m_originalUnitScroll, 0, maxScroll);
        m_originalScrollbarValue = &m_originalUnitScroll;
        m_originalScrollbarMax = maxScroll;
        m_originalScrollbarVisible = visibleUnitRows;
        m_originalScrollbarHeight = 429;

        const wxColour& selectedRed = colours.selected;
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 28, spellcross_ui_locale::Tr("strategic.special", "Special")), 420, 8, heading, 132, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 29, spellcross_ui_locale::Tr("strategic.select_all", "Select all")), 423, 27, text);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 30, spellcross_ui_locale::Tr("strategic.deselect_all", "Deselect all")), 423, 42, text);

        int specialY = 57;
        for (uint32_t commanderUid : activeFormationCommanders)
        {
            auto it = std::find_if(m_playerCommanders.begin(), m_playerCommanders.end(),
                [&](const CommanderRec& c) { return c.uid == commanderUid; });
            if (it == m_playerCommanders.end())
                continue;
            const wxString label = GetRankAbbrev(it->rank) + " " + wxString::FromUTF8(it->name);
            const bool selectedCommander = m_selectedCommandersForMission.count(commanderUid) != 0;
            OriginalDrawSpellTextClipped(image, font, label, 423, specialY,
                selectedCommander ? selectedRed : text, mapListViewport, 130);
            specialY += kOriginalUnitRowH;
        }

        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 26, spellcross_ui_locale::Tr("strategic.units", "Units")), 420, unitHeadingY, heading, 132, true);

        int flatRow = 0;
        int drawn = 0;
        for (size_t pIdx = 0; pIdx < m_playerUnits.size() && drawn < visibleUnitRows; ++pIdx)
        {
            const auto& unit = m_playerUnits[pIdx];
            const bool onCooldown = pIdx < m_unitStates.size() && m_unitStates[pIdx].cooldown_turns > 0;
            for (int inst = 0; inst < unit.count && drawn < visibleUnitRows; ++inst, ++flatRow)
            {
                if (flatRow < m_originalUnitScroll)
                    continue;
                const uint32_t uid = flatRow < static_cast<int>(m_rosterRowUids.size())
                    ? m_rosterRowUids[static_cast<size_t>(flatRow)] : 0;
                const bool selected = uid && m_selectedUnitsForMission.count(uid) > 0;
                wxString label = GetUnitDisplayName(unit.unit_id);
                if (selected)
                    label = "*" + label;
                if (onCooldown && pIdx < m_unitStates.size())
                    label += wxString::Format("  -%dT", m_unitStates[pIdx].cooldown_turns);
                OriginalDrawSpellTextClipped(image, font, label, 423,
                    unitRowsY + drawn * kOriginalUnitRowH,
                    onCooldown ? cooldown : (selected ? selectedRed : text), mapListViewport, 130);
                ++drawn;
            }
        }

        if (totalRows == 0)
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("strategic.no_units", "-- no units --"), 421, unitRowsY + 1, dim, 130, true);

        // Bottom action buttons use the actual BIGMB DOS button sprites.  The
        // previous hand-drawn rectangles were the source of the conspicuous
        // black boxes around Attack/Cancel in the reconstructed screen.
        auto drawActionButton = [&](int x, int hoverIndex, const wxString& caption, bool enabled)
        {
            if (!haveNativeUiPal)
                return;
            const char* asset = !enabled ? "BIGMB__D.BTN"
                : (m_originalActionHover == hoverIndex ? "BIGMB__A.BTN" : "BIGMB__N.BTN");
            const wxImage plate = OriginalLoadIcoLike(loader, asset, nativeUiPal);
            if (!plate.IsOk() || !OriginalBlitImage(image, plate, x, kOriginalAttackDrawY))
                return;
            OriginalDrawSpellText(image, font, caption, x, kOriginalAttackDrawY + 7,
                enabled ? text : dim, kOriginalButtonW, true);
        };
        const bool canAttack = CanLaunchTerritoryBattle(m_selectedTerritory) &&
            !m_selectedUnitsForMission.empty();
        drawActionButton(kOriginalAttackDrawX, 0, RetailOriginalText(m_spellData, "BUTTONS", 37, spellcross_ui_locale::Tr("native.attack", "Attack")), canAttack);
        drawActionButton(kOriginalCancelDrawX, 1, RetailOriginalText(m_spellData, "BUTTONS", 38, spellcross_ui_locale::Tr("native.cancel_button", "Cancel")),
            !m_selectedUnitsForMission.empty() || !m_selectedCommandersForMission.empty());

        // Original status panel values.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 28, spellcross_ui_locale::Tr("native.money", "Money")), 578, 17, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_money), 578, 31, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 29, spellcross_ui_locale::Tr("native.research", "Research")), 578, 47, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_research), 578, 61, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 578, 77, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_turn), 578, 91, text, 61, true);

        // Idle lower-right turn label.  The common post-pass below overlays
        // the native ET_BTN0 sprite as a left-to-right wipe on mouse hover.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 579, 436, text, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format("%02d", m_turn), 579, 452, text, 60, true);

        // Territory briefing text in the original lower frame.
        const wxString briefing = OriginalCleanBriefing(m_originalBriefingText);
        if (!briefing.empty())
        {
            // STRMAP.QH: briefing area = 23,326,370x130.  The DOS screen
            // top-aligns the paragraph instead of vertically centring it; at
            // the native 14 px line pitch this leaves room for nine lines.
            constexpr int briefingTextY = 329;
            constexpr int briefingLinePitch = 14;
            constexpr int briefingMaxLines = 9;
            // Retain the full briefing while drawing the original nine-line viewport.
            const auto lines = OriginalWrapText(font, briefing, 356, 4096);
            const int maxScroll = std::max(0, static_cast<int>(lines.size()) - briefingMaxLines);
            const int firstLine = std::clamp(m_originalBriefingScroll, 0, maxScroll);
            int y = briefingTextY;
            for (int row = 0; row < briefingMaxLines && firstLine + row < static_cast<int>(lines.size()); ++row)
            {
                OriginalDrawSpellText(image, font, lines[static_cast<size_t>(firstLine + row)], 22, y, text, 374, true);
                y += briefingLinePitch;
            }
        }
        else
        {
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("native.choose_territory", "Select a territory on the map."), 22, 366, dim, 374, true);
        }
    }

    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Hierarchy)
    {
        SpellFont* font = m_spellData->font;
        const wxColour listBg(24, 61, 26);
        const wxColour grid(31, 76, 32);
        const wxColour frame(135, 132, 120);
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& heading = colours.category;
        const wxColour& dim = colours.blocked;

        // STRHIER.QH defines the hierarchy roster as a 467 px tall area. The
        // map screen uses a shorter centre list, but hierarchy extends almost
        // to the bottom chrome; using the map height here caused the black gap.
        const wxRect hierarchyListViewport(416, 10, 137, 467); // STRHIER.QH

        // Native list scrollbar. The old branch had only the list contents; the
        // original game also has dedicated up/down buttons and a narrow track.
        struct HierarchyPoolUnitRow
        {
            int playerIndex = -1;
            uint32_t uid = 0;
        };
        RebuildRosterRowUidsFromUnitStates();
        std::vector<HierarchyPoolUnitRow> hierarchyFlatUnits;
        hierarchyFlatUnits.reserve(m_playerUnits.size());
        for (size_t pIdx = 0; pIdx < m_playerUnits.size(); ++pIdx)
        {
            // Support units are explicitly excluded from formations in the
            // original manual. They remain selectable for missions, but they
            // never appear in the hierarchy pool.
            if (IsTemporaryUnitIndex(pIdx))
                continue;
            HierarchyPoolUnitRow row;
            row.playerIndex = static_cast<int>(pIdx);
            if (pIdx < m_unitStates.size())
                row.uid = m_unitStates[pIdx].uid;
            hierarchyFlatUnits.push_back(row);
        }
        constexpr int maxUnitRows = kOriginalHierarchyVisibleRows;
        const int hierarchyMaxScroll = spellcross_strategy::HierarchyPoolMaxScroll(
            static_cast<int>(hierarchyFlatUnits.size()),
            static_cast<int>(m_playerCommanders.size()), maxUnitRows);
        m_originalHierarchyUnitScroll = std::clamp(m_originalHierarchyUnitScroll, 0, hierarchyMaxScroll);
        m_originalScrollbarValue = &m_originalHierarchyUnitScroll;
        m_originalScrollbarMax = hierarchyMaxScroll;
        m_originalScrollbarVisible = maxUnitRows;
        m_originalScrollbarHeight = 472;

        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 26, spellcross_ui_locale::Tr("strategic.units", "Units")), 420, 12, heading, 132, true);
        const int unitTextH = std::max(1, font->GetHeight());
        for (int flat = m_originalHierarchyUnitScroll;
             flat < static_cast<int>(hierarchyFlatUnits.size()) && flat < m_originalHierarchyUnitScroll + maxUnitRows; ++flat)
        {
            const auto& poolRow = hierarchyFlatUnits[static_cast<size_t>(flat)];
            const int pIdx = poolRow.playerIndex;
            if (pIdx < 0 || pIdx >= static_cast<int>(m_playerUnits.size()))
                continue;
            const int rowY = 27 + (flat - m_originalHierarchyUnitScroll) * 14;
            const bool selectedPoolUnit =
                m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Unit &&
                poolRow.uid != 0 && poolRow.uid == m_originalHierarchySelectedUnitUid;
            const bool assigned = std::any_of(m_hierarchySlots.begin(), m_hierarchySlots.end(),
                [&](const HierarchySlot& slot) { return slot.type == "unit" && slot.unit_uid == poolRow.uid; });
            OriginalDrawSpellTextClipped(image, font, GetUnitDisplayName(m_playerUnits[static_cast<size_t>(pIdx)].unit_id),
                424, rowY + std::max(0, (14 - unitTextH) / 2), selectedPoolUnit ? colours.selected : assigned ? dim : text,
                hierarchyListViewport, 126);
        }
        if (hierarchyFlatUnits.empty())
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("strategic.no_units", "-- no units --"), 421, 30, dim, 130, true);

        const int commanderHeadingRow = static_cast<int>(hierarchyFlatUnits.size()) + 1;
        const int commanderHeadingY = 27 + (commanderHeadingRow - m_originalHierarchyUnitScroll) * 14;
        if (commanderHeadingRow >= m_originalHierarchyUnitScroll &&
            commanderHeadingRow < m_originalHierarchyUnitScroll + maxUnitRows)
            OriginalDrawSpellTextClipped(image, font, RetailOriginalText(m_spellData, "OTHER", 27, spellcross_ui_locale::Tr("strategic.commanders", "Commanders")), 420, commanderHeadingY, heading, hierarchyListViewport, 132, true);
        int cmdRows = 0;
        for (const auto& commander : m_playerCommanders)
        {
            const int flat = commanderHeadingRow + 1 + cmdRows++;
            if (flat < m_originalHierarchyUnitScroll || flat >= m_originalHierarchyUnitScroll + maxUnitRows)
                continue;
            const int cy = 27 + (flat - m_originalHierarchyUnitScroll) * 14;
            const bool selectedPoolCommander =
                m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Commander &&
                commander.uid != 0 && commander.uid == m_originalHierarchySelectedCommanderUid;
            const bool assigned = std::any_of(m_hierarchySlots.begin(), m_hierarchySlots.end(),
                [&](const HierarchySlot& slot) { return slot.type == "commander" && slot.commander_uid == commander.uid; });
            const wxString label = GetRankAbbrev(commander.rank) + " " + wxString::FromUTF8(commander.name);
            OriginalDrawSpellTextClipped(image, font, label, 424, cy, selectedPoolCommander ? colours.selected : assigned ? dim : text,
                hierarchyListViewport, 126);
        }

        // Original active-formation overlays from COMMON.FS. These are not
        // hand-drawn approximations: UNT_ACT/PRP_ACT/PLK_ACT/BRG_ACT are the
        // exact green outlines used by DOS Spellcross.
        if (haveNativeUiPal)
        {
            OriginalUiPalette hierarchyPal{};
            if (OriginalBuildHierarchyPalette(loader, hierarchyPal))
            {
                const wxImage untAct = OriginalLoadRawIndexedTransparentZero(loader, "UNT_ACT.LZ0", 150, 22, hierarchyPal);
                const wxImage prpAct = OriginalLoadRawIndexedTransparentZero(loader, "PRP_ACT.LZ0", 142, 89, hierarchyPal);
                const wxImage plkAct = OriginalLoadRawIndexedTransparentZero(loader, "PLK_ACT.LZ0", 138, 67, hierarchyPal);
                const auto& brigadeOverlay = spellcross_strategy::kBrigadeActiveOverlay;
                const wxImage brgAct = OriginalLoadRawIndexedTransparentZero(loader, "BRG_ACT.LZ0",
                    brigadeOverlay.width, brigadeOverlay.height, hierarchyPal);

                auto commanderUidFor = [&](const std::string& id) -> uint32_t
                {
                    auto it = m_hierarchySlotIndex.find(id);
                    return it == m_hierarchySlotIndex.end() ? 0u : m_hierarchySlots[it->second].commander_uid;
                };
                auto occupiedUnit = [&](const std::string& id) -> bool
                {
                    auto it = m_hierarchySlotIndex.find(id);
                    return it != m_hierarchySlotIndex.end() && m_hierarchySlots[it->second].unit_uid != 0;
                };

                const auto page = spellcross_strategy::HierarchyPage(m_originalHierarchyPage);
                const int battalionBase = page.first_battalion - 1;
                for (int local = 0; local < 4; ++local)
                {
                    const int b = battalionBase + local + 1;
                    const uint32_t cmd = commanderUidFor("battalion_" + std::to_string(b) + "_commander");
                    if (cmd == 0 || !IsCommanderFormationActive(cmd))
                        continue;
                    const int y0 = 25 + (local / 2) * 208 + (local % 2) * 104;
                    for (int u = 1; u <= 4; ++u)
                    {
                        const std::string id = "battalion_" + std::to_string(b) + "_unit_" + std::to_string(u);
                        if (occupiedUnit(id))
                            OriginalBlitImage(image, untAct, 10, y0 - 1 + (u - 1) * 23);
                    }
                    OriginalBlitImage(image, prpAct, 158, y0 - 2);
                }

                for (int local = 0; local < 2; ++local)
                {
                    const int r = page.first_regiment + local;
                    const uint32_t cmd = commanderUidFor("regiment_" + std::to_string(r) + "_commander");
                    if (cmd != 0 && IsCommanderFormationActive(cmd))
                        OriginalBlitImage(image, plkAct, 214, 86 + local * 208);
                }

                const uint32_t brigadeCmd = commanderUidFor(
                    "brigade_" + std::to_string(page.brigade) + "_commander");
                if (brigadeCmd != 0 && IsCommanderFormationActive(brigadeCmd))
                    OriginalBlitImage(image, brgAct, brigadeOverlay.x, brigadeOverlay.y);
            }
        }

        // Live hierarchy contents. Coordinates exactly match the openings in
        // HIERARCH.LZ. Empty normal slots remain empty; commander's assignment
        // slot keeps the original green question mark until a unit is chosen.
        OriginalUiPalette hierarchyIndicatorPal{};
        const bool haveHierarchyIndicatorPal = OriginalBuildHierarchyPalette(loader, hierarchyIndicatorPal);
        const auto hitSlots = OriginalHierarchySlotsForPage(m_originalHierarchyPage);
        for (const auto& hs : hitSlots)
        {
            auto it = m_hierarchySlotIndex.find(hs.id);
            if (it == m_hierarchySlotIndex.end())
                continue;
            const HierarchySlot& slot = m_hierarchySlots[it->second];
            if (!hs.commander && hs.rect.x == 12 && slot.unit_uid != 0 && haveHierarchyIndicatorPal)
            {
                const int unitIndex = FindUnitIndexByUid(slot.unit_uid);
                if (unitIndex >= 0 && unitIndex < static_cast<int>(m_playerUnits.size()))
                    OriginalDrawUnitIndicators(image, loader, hierarchyIndicatorPal,
                        hs.rect.x, hs.rect.y, m_playerUnits[unitIndex].health,
                        GetUnitStatusIconAsset(unitIndex), true);
            }
            wxString label;
            wxColour colour = text;
            if (hs.commander)
            {
                if (slot.commander_uid != 0 || !slot.commander_name.empty())
                {
                    label = GetRankAbbrev(slot.rank);
                    if (!slot.commander_name.empty())
                        label += " " + wxString::FromUTF8(slot.commander_name);
                }
            }
            else if (slot.unit_uid != 0 && !slot.unit_display.empty())
            {
                label = slot.unit_display;
            }
            else
            {
                const bool assignmentSlot = hs.id.find("_commander_unit") != std::string::npos ||
                    (hs.id.rfind("regiment_", 0) == 0 && hs.id.size() >= 5 &&
                        hs.id.compare(hs.id.size() - 5, 5, "_unit") == 0) ||
                    (hs.id.rfind("brigade_", 0) == 0 && hs.id.size() >= 5 &&
                        hs.id.compare(hs.id.size() - 5, 5, "_unit") == 0);
                if (assignmentSlot)
                {
                    label = L"?";
                    colour = green;
                }
            }

            if (!label.empty())
            {
                const int textY = OriginalCenteredTextY(font, hs.rect.y, hs.rect.height);
                const bool centerPlaceholder = (label == L"?");
                // Exact original geometry: permanent-unit rows have a small
                // status cell at their left edge, while commander/assignment
                // boxes start text almost immediately after the frame.
                const int labelPad = (hs.rect.x == 12) ? 16 : 2;
                OriginalDrawSpellText(image, font, label,
                    centerPlaceholder ? hs.rect.x : hs.rect.x + labelPad, textY, colour,
                    std::max(1, centerPlaceholder ? hs.rect.width : hs.rect.width - labelPad - 1),
                    centerPlaceholder);
            }
        }

        // Native lower-right page selector: original BIGMB 70x28 sprite.
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 323, 439,
            wxString::Format(spellcross_ui_locale::Tr("native.part", "Part %d"), m_originalHierarchyPage), true);

        // Common original status panel values.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 28, spellcross_ui_locale::Tr("native.money", "Money")), 578, 17, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_money), 578, 31, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 29, spellcross_ui_locale::Tr("native.research", "Research")), 578, 47, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_research), 578, 61, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 578, 77, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_turn), 578, 91, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 579, 436, text, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format("%02d", m_turn), 579, 452, text, 60, true);
    }


    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Units)
    {
        SpellFont* font = m_spellData->font;
        // These are sampled directly from the original 640x480 unit-management
        // screenshot.  The previous pass used the brighter map-screen colours,
        // which made this page look much newer than the DOS original.
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& yellow = colours.category;
        const wxColour& selectedText = colours.selected;
        const wxColour& dim = colours.blocked;
        const wxColour warn(232, 150, 72);
        const wxColour listBg(32, 60, 20);
        const wxColour listGrid(40, 77, 32);
        const wxColour listFrame(77, 77, 77);
        const wxColour selectedBand(77, 109, 69);
        const wxColour buttonBg(13, 51, 10);
        const wxColour buttonOff(22, 34, 20);
        const wxColour edgeHi(38, 94, 33);
        const wxColour edgeLo(3, 17, 3);

        EnsureUnitCostsLoaded();
        EnsureUpgradeDefsLoaded();
        EnsureResearchLoaded();

        if (m_unitsSelectedUnit < 0 && !m_playerUnits.empty())
            m_unitsSelectedUnit = 0;
        if (m_unitsSelectedUnit >= static_cast<int>(m_playerUnits.size()))
            m_unitsSelectedUnit = m_playerUnits.empty() ? -1 : static_cast<int>(m_playerUnits.size()) - 1;

        // -----------------------------------------------------------------
        // LEFT ROSTER
        // UNITS.LZ contains two physical columns. They are NOT two views of
        // the same company: the upper 2x16 cells are the permanent/core army,
        // while the lower 2x7 cells are support units for this strategic map.
        // -----------------------------------------------------------------
        NormalizeStrategicUnitInstances();
        std::vector<int> coreUnits;
        std::vector<int> supportUnits;
        coreUnits.reserve(m_playerUnits.size());
        supportUnits.reserve(m_playerUnits.size());
        for (size_t i = 0; i < m_playerUnits.size(); ++i)
        {
            if (IsTemporaryUnitIndex(i)) supportUnits.push_back(static_cast<int>(i));
            else                         coreUnits.push_back(static_cast<int>(i));
        }

        // STRUPG.QH explicitly defines the separated lower block as the list
        // of support units and states that support units may be upgraded in the
        // same way as core units.  Do not hide them from the restored VMU
        // screen; the previous pass confused a text-clipping problem with a
        // roster-semantics problem.

        // STRUPG.QH gives the semantic roster regions, but NOT the physical
        // cell geometry.  The cell positions below are measured from the
        // original UNITS.LZ (406x464), which is composited at screen (6,8).
        // Both core and support rosters use the original 146x17 VMU_SLCT
        // cell with a 152 px column pitch and a 19 px row pitch.  The support
        // block contains 8 rows per column (16 support cells total).
        constexpr int rosterY = 11;            // UNITS.LZ y=3  + screen y=8
        constexpr int rosterRowH = 19;
        constexpr int coreRowsPerColumn = 16;
        constexpr int coreX0 = 16;              // retail local x=10 + screen x=6
        constexpr int coreColumnPitch = 152;
        constexpr int coreSlotWidth = 146;
        constexpr int supportY = 321;           // retail local y=313 + screen y=8
        constexpr int supportRowsPerColumn = 8;
        constexpr int supportX0 = 16;
        constexpr int supportColumnPitch = 152;
        constexpr int supportSlotWidth = 146;

        // Original selected-unit overlay. VMU_SLCT is 146x17 and, crucially,
        // contains a deliberate gap in its top edge where the HP bar lives.
        // Using the real asset avoids the reconstructed full rectangle hiding
        // the strength indicator. Index 0 is transparent.
        std::vector<std::uint8_t> vmuSelectPlate;
        OriginalUiPalette unitUiPalette{};
        const bool haveUnitUiPalette = OriginalBuildUnitsPalette(loader, unitUiPalette);
        const bool haveVmuSelectPlate = haveUnitUiPalette &&
            loader("VMU_SLCT.LZ", vmuSelectPlate) &&
            vmuSelectPlate.size() >= 146u * 17u;

        auto drawRosterUnit = [&](int pIdx, int col, int row, int xBase, int columnPitch, int slotWidth, int yBase)
        {
            if (pIdx < 0 || pIdx >= static_cast<int>(m_playerUnits.size()))
                return;
            const auto& u = m_playerUnits[static_cast<size_t>(pIdx)];
            wxString name = GetUnitDisplayName(u.unit_id);
            if (pIdx < static_cast<int>(m_unitStates.size()) && !m_unitStates[pIdx].custom_name.empty())
                name = wxString::FromUTF8(m_unitStates[pIdx].custom_name);

            const int xSlot = xBase + col * columnPitch;
            const int xText = xSlot + 15;
            const int y = yBase + row * rosterRowH;
            const int ty = OriginalCenteredTextY(font, y, 17) + 1;
            const bool selected = pIdx == m_unitsSelectedUnit;

            if (selected)
            {
                if (haveVmuSelectPlate)
                {
                    unsigned char* dst = image.GetData();
                    const int iw = image.GetWidth();
                    const int ih = image.GetHeight();
                    for (int sy = 0; sy < 17; ++sy)
                    {
                        for (int sx = 0; sx < 146; ++sx)
                        {
                            const std::uint8_t idx = vmuSelectPlate[static_cast<size_t>(sy) * 146u + static_cast<size_t>(sx)];
                            if (idx == 0 || sx >= slotWidth)
                                continue;
                            const int dx = xSlot + sx;
                            const int dy = y + sy;
                            if (dx < 0 || dx >= iw || dy < 0 || dy >= ih)
                                continue;
                            const size_t dp = (static_cast<size_t>(dy) * static_cast<size_t>(iw) + static_cast<size_t>(dx)) * 3u;
                            dst[dp + 0] = unitUiPalette[idx][0];
                            dst[dp + 1] = unitUiPalette[idx][1];
                            dst[dp + 2] = unitUiPalette[idx][2];
                        }
                    }
                }
            }

            if (haveUnitUiPalette)
                OriginalDrawUnitIndicators(image, loader, unitUiPalette, xSlot, y,
                    u.health, GetUnitStatusIconAsset(pIdx), false);

            // Keep roster labels strictly inside their physical VMU slot.
            // The font renderer adds a one-pixel shadow around glyphs, so merely
            // limiting the text width is not enough: long/custom support names
            // can otherwise paint over the slot frame above/below. Render to a
            // temporary copy and copy back only the slot interior.
            {
                wxImage clipped = image.Copy();
                OriginalDrawSpellText(clipped, font, name, xText, ty, text,
                    (xSlot + 144) - xText);

                const int clipLeft = xSlot + 2;
                const int clipRight = xSlot + 143;
                const int clipTop = y + 2;
                const int clipBottom = y + 15;
                unsigned char* dst = image.GetData();
                const unsigned char* src = clipped.GetData();
                if (dst && src)
                {
                    const int iw = image.GetWidth();
                    const int ih = image.GetHeight();
                    for (int yy = std::max(0, clipTop); yy <= std::min(ih - 1, clipBottom); ++yy)
                    {
                        const int x0 = std::max(0, clipLeft);
                        const int x1 = std::min(iw - 1, clipRight);
                        if (x1 < x0) continue;
                        const size_t off = (static_cast<size_t>(yy) * static_cast<size_t>(iw) +
                            static_cast<size_t>(x0)) * 3u;
                        const size_t bytes = static_cast<size_t>(x1 - x0 + 1) * 3u;
                        std::copy(src + off, src + off + bytes, dst + off);
                    }
                }
            }

            if (pIdx < static_cast<int>(m_unitStates.size()) && m_unitStates[pIdx].cooldown_turns > 0)
            {
                OriginalDrawSpellText(image, font,
                    wxString::Format(L"%d", m_unitStates[pIdx].cooldown_turns),
                    xSlot + 136, ty, green, 8, true);
            }
        };

        // Permanent/core companies: 16 rows in the first column, then 16 in
        // the second. Rank limits in the original cap this pool at 32.
        for (int slot = 0; slot < static_cast<int>(coreUnits.size()) && slot < 32; ++slot)
        {
            const int col = slot / coreRowsPerColumn;
            const int row = slot % coreRowsPerColumn;
            drawRosterUnit(coreUnits[static_cast<size_t>(slot)], col, row,
                coreX0, coreColumnPitch, coreSlotWidth, rosterY);
        }

        // Support companies: the original UNITS.LZ contains 2x8 physical
        // cells in the lower roster.  Keep the same clipping as the core cells
        // so long/custom names never bleed through the surrounding frame.
        for (int slot = 0; slot < static_cast<int>(supportUnits.size()) && slot < 16; ++slot)
        {
            const int col = slot / supportRowsPerColumn;
            const int row = slot % supportRowsPerColumn;
            drawRosterUnit(supportUnits[static_cast<size_t>(slot)], col, row,
                supportX0, supportColumnPitch, supportSlotWidth, supportY);
        }

        // -----------------------------------------------------------------
        // MODE PANEL
        // -----------------------------------------------------------------
        // STRUPG.QH defines the three mode hit zones at x=346..403. Keep the
        // labels centred in that exact strip and draw only corner brackets at
        // its edges; unlike the previous workaround they never cross the text.
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("native.mode", "Mode"), 346, 214, green, 58, true);
        const struct { UnitsTab tab; wxString label; int y; } modes[] = {
            { UNITS_TAB_UPGRADE, RetailOriginalText(m_spellData, "BIG_MAP", 9, spellcross_ui_locale::Tr("native.tab_upgrade", "Upgrades")), 232 },
            { UNITS_TAB_RECRUIT, RetailOriginalText(m_spellData, "BIG_MAP", 10, spellcross_ui_locale::Tr("native.tab_recruit", "Recruit")), 247 },
            { UNITS_TAB_INFO,    RetailOriginalText(m_spellData, "BIG_MAP", 11, spellcross_ui_locale::Tr("native.tab_info", "Info")), 262 }
        };
        for (const auto& m : modes)
        {
            const bool active = m_unitsCurrentTab == m.tab;
            OriginalDrawSpellText(image, font, m.label, 346, m.y,
                active ? yellow : green, 58, true);
            if (active)
            {
                const int top = m.y - 2;
                const int bottom = m.y + 13;
                OriginalVLine(image, 346, top, bottom, green);
                OriginalHLine(image, 346, 351, top, green);
                OriginalHLine(image, 346, 351, bottom, green);
                OriginalHLine(image, 398, 403, top, green);
                OriginalHLine(image, 398, 403, bottom, green);
                OriginalVLine(image, 403, top, bottom, green);
            }
        }

        int actionCost = -1;
        int actionTime = -1;
        bool actionEnabled = false;
        bool hasCooldown = false;

        // -----------------------------------------------------------------
        // UPPER-RIGHT ORIGINAL LIST WINDOW
        // This always shows researched/suitable unit improvements, grouped as
        // Motory / Zbraně / Obrana.  Recruitment choices belong in the large
        // lower info panel; putting them here was the largest visual mismatch
        // in Stage 4.x.
        // -----------------------------------------------------------------

        struct UnitOptionRow
        {
            wxString label;
            int upgradeId = -1;
            int rearmUnitId = -1;
            bool heading = false;
        };
        std::vector<UnitOptionRow> optionRows;

        auto addUpgradeGroup = [&](UpgradeDefRec::Kind kind, const wxString& heading,
            const std::vector<int>& upgrades)
        {
            std::vector<int> ids;
            for (int id : upgrades)
            {
                const auto it = m_upgradeDefs.find(id);
                if (it != m_upgradeDefs.end() && it->second.kind == kind)
                    ids.push_back(id);
            }
            // Keep the three original group headings visible even when the
            // player has not researched a member of that group yet.
            optionRows.push_back({ heading, -1, -1, true });
            for (int id : ids)
            {
                const auto it = m_upgradeDefs.find(id);
                wxString label = (it != m_upgradeDefs.end() && !it->second.title.empty())
                    ? it->second.title : wxString();
                if (label.empty())
                    for (const auto& r : m_researchDb)
                        if (r.data == id && !r.title.empty()) { label = r.title; break; }
                if (label.empty()) label = wxString::Format(L"#%d", id);
                optionRows.push_back({ label, id, -1, false });
            }
        };

        std::vector<int> availableUpgrades;
        std::vector<int> rearmChoices;
        if (m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < static_cast<int>(m_playerUnits.size()))
        {
            const auto& u = m_playerUnits[static_cast<size_t>(m_unitsSelectedUnit)];
            availableUpgrades = GetAvailableUpgradesForUnit(u.unit_id);
            rearmChoices = GetAvailableUnitTypesForUpgrade(u.unit_id);
            addUpgradeGroup(UpgradeDefRec::Engine, RetailOriginalText(m_spellData, "BIG_MAP", 12, spellcross_ui_locale::Tr("native.group_engines", "Engines")), availableUpgrades);
            addUpgradeGroup(UpgradeDefRec::Weapon, RetailOriginalText(m_spellData, "BIG_MAP", 13, spellcross_ui_locale::Tr("native.group_weapons", "Weapons")), availableUpgrades);
            addUpgradeGroup(UpgradeDefRec::Armor, spellcross_ui_locale::Tr("native.defense", "Defense"), availableUpgrades);
            if (m_unitsCurrentTab == UNITS_TAB_UPGRADE && !rearmChoices.empty())
            {
                optionRows.push_back({ RetailOriginalText(m_spellData, "BIG_MAP", 26, spellcross_ui_locale::Tr("native.new_type", "New type")), -1, -1, true });
                for (int id : rearmChoices)
                    optionRows.push_back({ GetUnitDisplayName(id), -1, id, false });
            }
        }

        constexpr int optionRowH = 14;
        constexpr int optionY = 8;
        // Reserve the native bottom-arrow band; only fully visible glyph rows
        // are eligible for content.
        const wxRect unitsOptionContent(418, 6, 135, 253);
        const int visibleOptionRows = std::max(1, OriginalStrategicListVisibleRows(font, unitsOptionContent, optionY, optionRowH));
        const int maxOptionScroll = std::max(0, static_cast<int>(optionRows.size()) - visibleOptionRows);
        m_originalUnitsOptionScroll = std::clamp(m_originalUnitsOptionScroll, 0, maxOptionScroll);
        m_originalScrollbarValue = &m_originalUnitsOptionScroll;
        m_originalScrollbarMax = maxOptionScroll;
        m_originalScrollbarVisible = visibleOptionRows;
        m_originalScrollbarHeight = 287;

        for (int vr = 0; vr < visibleOptionRows; ++vr)
        {
            const int idx = m_originalUnitsOptionScroll + vr;
            if (idx >= static_cast<int>(optionRows.size()))
                break;
            const auto& r = optionRows[static_cast<size_t>(idx)];
            const int y = optionY + vr * optionRowH;
            if (r.heading)
            {
                // DOS Spellcross uses the same yellow + black-shadow treatment
                // for list category headings here as on BUY/RESEARCH/INFO.
                OriginalDrawSpellTextClipped(image, font, r.label, 423, y + 1, yellow, unitsOptionContent, 129, true);
                continue;
            }

            bool installed = false;
            bool pending = false;
            bool usable = true;
            const UnitInstanceState* state = (m_unitsSelectedUnit >= 0 &&
                m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()))
                ? &m_unitStates[static_cast<size_t>(m_unitsSelectedUnit)] : nullptr;

            if (r.upgradeId >= 0)
            {
                const auto defIt = m_upgradeDefs.find(r.upgradeId);
                if (state)
                {
                    installed = std::find(state->upgrades.begin(), state->upgrades.end(), r.upgradeId) != state->upgrades.end();
                    for (int slot = 0; slot < 3; ++slot)
                        pending = pending || state->pending_upgrade_id[slot] == r.upgradeId;

                    bool categoryBusy = false;
                    if (defIt != m_upgradeDefs.end() && defIt->second.kind != UpgradeDefRec::Unknown)
                    {
                        const int slot = static_cast<int>(defIt->second.kind) - 1;
                        if (slot >= 0 && slot < 3)
                            categoryBusy = state->pending_upgrade_id[slot] >= 0 &&
                                state->pending_upgrade_id[slot] != r.upgradeId;
                    }
                    const int cost = GetTechUpgradeCost(r.upgradeId);
                    const int time = GetTechUpgradeTime(r.upgradeId);
                    usable = (state->cooldown_turns <= 0 ||
                        spellcross_strategy::HasPendingTechUpgrade(state->pending_upgrade_id)) &&
                        state->pending_kind == 0 && !installed && !pending && !categoryBusy &&
                        cost >= 0 && time > 0 && m_money >= cost;
                }
                else
                {
                    usable = false;
                }
            }
            else if (r.rearmUnitId >= 0)
            {
                if (state && m_unitsSelectedUnit < static_cast<int>(m_playerUnits.size()))
                {
                    const bool techBusy = state->pending_upgrade_id[0] >= 0 ||
                        state->pending_upgrade_id[1] >= 0 || state->pending_upgrade_id[2] >= 0;
                    const int cost = GetUpgradeCost(m_playerUnits[static_cast<size_t>(m_unitsSelectedUnit)].unit_id, r.rearmUnitId);
                    const int time = GetUpgradeTime(r.rearmUnitId);
                    usable = state->cooldown_turns <= 0 && state->pending_kind == 0 && !techBusy &&
                        cost >= 0 && time > 0 && m_money >= cost;
                }
                else
                {
                    usable = false;
                }
            }

            const bool chosen = (r.upgradeId >= 0 && m_unitsSelectedUpgrade == r.upgradeId &&
                m_unitsSelectedRearmUnitId <= 0) ||
                (r.rearmUnitId >= 0 && m_unitsSelectedRearmUnitId == r.rearmUnitId);

            const wxColour& rowColour = chosen ? selectedText
                : ((installed || pending) ? green : (usable ? text : dim));
            OriginalDrawSpellTextClipped(image, font, r.label, 426, y + 1,
                rowColour, unitsOptionContent, 123);
        }


        // -----------------------------------------------------------------
        // LARGE LOWER INFO/ACTION PANEL
        // -----------------------------------------------------------------
        if (m_unitsSelectedUnit >= 0 && m_unitsSelectedUnit < static_cast<int>(m_playerUnits.size()))
        {
            const auto& u = m_playerUnits[static_cast<size_t>(m_unitsSelectedUnit)];
            hasCooldown = m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()) &&
                m_unitStates[m_unitsSelectedUnit].cooldown_turns > 0;

            wxString unitName = GetUnitDisplayName(u.unit_id);
            if (m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()) &&
                !m_unitStates[m_unitsSelectedUnit].custom_name.empty())
                unitName = wxString::FromUTF8(m_unitStates[m_unitsSelectedUnit].custom_name);

            int maxHp = 100;
            if (m_spellData && m_spellData->units)
            {
                if (auto* rec = m_spellData->units->GetUnit(u.unit_id))
                    maxHp = std::max(1, rec->cnt);
            }
            const int curHp = std::clamp((maxHp * std::clamp(u.health, 0, 100) + 50) / 100, 0, maxHp);
            const int lvl = m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()) ?
                m_unitStates[m_unitsSelectedUnit].level : 0;
            const int xp = m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()) ?
                m_unitStates[m_unitsSelectedUnit].experience : 0;

            // STRUPG.QH: information box = 347,300..568,429. Keep all
            // mode-specific content inside it; footer controls start at y=438.
            OriginalDrawSpellText(image, font, unitName, 350, 302, text, 212);

            if (m_unitsCurrentTab == UNITS_TAB_INFO)
            {
                OriginalDrawSpellText(image, font, wxString(spellcross_ui_locale::Tr("native.type_caption", "Type: ")) + GetUnitDisplayName(u.unit_id), 356, 319, text, 143);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.strength", "Strength: %d/%d"), curHp, maxHp), 356, 334, text, 143);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.level", "Level: %d"), lvl), 356, 349, text, 143);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.experience", "Experience: %d"), xp), 356, 364, text, 143);
                OriginalDrawSpellText(image, font,
                    IsTemporaryUnitIndex(static_cast<size_t>(m_unitsSelectedUnit)) ? RetailOriginalText(m_spellData, "INFOTEXT", 33, spellcross_ui_locale::Tr("native.temporary_unit", "Auxiliary unit")) : RetailOriginalText(m_spellData, "INFOTEXT", 32, spellcross_ui_locale::Tr("native.permanent_unit", "Permanent unit")),
                    356, 382, dim, 143);

                if (m_spellData && m_spellData->units)
                {
                    if (auto* rec = m_spellData->units->GetUnit(u.unit_id))
                        OriginalDrawUnitPortrait(image, rec->icon_glyph);
                }
                actionEnabled = false;
            }
            else if (m_unitsCurrentTab == UNITS_TAB_RECRUIT)
            {
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.strength", "Strength: %d/%d"), curHp, maxHp), 356, 320, text, 143);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.level_xp", "Level: %d   XP: %d"), lvl, xp), 356, 336, text, 143);

                if (m_spellData && m_spellData->units)
                {
                    if (auto* rec = m_spellData->units->GetUnit(u.unit_id))
                        OriginalDrawUnitPortrait(image, rec->icon_glyph);
                }

                int q = (m_unitsSelectedUpgrade >= 0 && m_unitsSelectedUpgrade < RECRUIT_QUALITY_COUNT)
                    ? m_unitsSelectedUpgrade : 1;
                m_unitsSelectedUpgrade = q;
                const wxString labels[RECRUIT_QUALITY_COUNT] = {
                    RetailOriginalText(m_spellData, "BIG_MAP", 4, spellcross_ui_locale::Tr("native.recruit_rookies", "Recruit rookies")), RetailOriginalText(m_spellData, "BIG_MAP", 5, spellcross_ui_locale::Tr("native.recruit_veterans", "Recruit veterans")), RetailOriginalText(m_spellData, "BIG_MAP", 6, spellcross_ui_locale::Tr("native.recruit_elite", "Recruit elite"))
                };
                for (int i = 0; i < RECRUIT_QUALITY_COUNT; ++i)
                {
                    const int y = 356 + i * 19;
                    const int choiceCost = GetRecruitCost(m_unitsSelectedUnit, i);
                    const bool choiceUsable = !hasCooldown && u.health < 100 &&
                        choiceCost > 0 && m_money >= choiceCost;
                    if (i == q)
                        OriginalFillRect(image, 350, y - 2, 216, 16, selectedBand);
                    OriginalDrawSpellText(image, font, labels[i], 353, y,
                        i == q ? wxColour(35, 35, 35) : (choiceUsable ? text : dim), 210, true);
                }
                actionCost = GetRecruitCost(m_unitsSelectedUnit, q);
                actionTime = GetRecruitTime(q);
                actionEnabled = !hasCooldown && u.health < 100 && actionCost > 0 && m_money >= actionCost;
            }
            else if (m_unitsCurrentTab == UNITS_TAB_UPGRADE)
            {
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.strength", "Strength: %d/%d"), curHp, maxHp), 356, 320, text, 205);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.level_xp", "Level: %d   XP: %d"), lvl, xp), 356, 336, text, 205);

                wxString installedEngine = L"-";
                wxString installedWeapon = L"-";
                wxString installedArmor = L"-";
                if (m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()))
                {
                    for (int installedId : m_unitStates[m_unitsSelectedUnit].upgrades)
                    {
                        const auto itInstalled = m_upgradeDefs.find(installedId);
                        if (itInstalled == m_upgradeDefs.end())
                            continue;
                        wxString installedName = itInstalled->second.title;
                        if (installedName.empty())
                        {
                            for (const auto& r : m_researchDb)
                                if (r.data == installedId && !r.title.empty()) { installedName = r.title; break; }
                        }
                        if (installedName.empty()) installedName = wxString::Format(L"#%d", installedId);
                        if (itInstalled->second.kind == UpgradeDefRec::Engine) installedEngine = installedName;
                        else if (itInstalled->second.kind == UpgradeDefRec::Weapon) installedWeapon = installedName;
                        else if (itInstalled->second.kind == UpgradeDefRec::Armor) installedArmor = installedName;
                    }
                }
                auto appendPending = [&](int slot, wxString& label)
                {
                    if (m_unitsSelectedUnit >= static_cast<int>(m_unitStates.size())) return;
                    const auto& state = m_unitStates[m_unitsSelectedUnit];
                    const int id = state.pending_upgrade_id[slot];
                    if (id < 0) return;
                    wxString name = wxString::Format(L"#%d", id);
                    const auto itp = m_upgradeDefs.find(id);
                    if (itp != m_upgradeDefs.end() && !itp->second.title.empty()) name = itp->second.title;
                    label += wxString::Format(L" -> %s (%d)", name, state.cooldown_turns);
                };
                appendPending(0, installedEngine);
                appendPending(1, installedWeapon);
                appendPending(2, installedArmor);
                OriginalDrawSpellText(image, font, wxString(spellcross_ui_locale::Tr("native.engine_caption", "Engine: ")) + installedEngine, 353, 351, green, 210);
                OriginalDrawSpellText(image, font, wxString(spellcross_ui_locale::Tr("native.weapon_caption", "Weapon: ")) + installedWeapon, 353, 364, green, 210);
                OriginalDrawSpellText(image, font, wxString(spellcross_ui_locale::Tr("native.armor_caption", "Armor: ")) + installedArmor, 353, 377, green, 210);

                const bool hasUpgradeChoice = m_unitsSelectedUpgrade >= 0 && m_unitsSelectedRearmUnitId <= 0;
                const bool hasRearmChoice = m_unitsSelectedRearmUnitId > 0;
                if (hasUpgradeChoice)
                {
                    const auto it = m_upgradeDefs.find(m_unitsSelectedUpgrade);
                    wxString label = (it != m_upgradeDefs.end() && !it->second.title.empty())
                        ? it->second.title : wxString();
                    if (label.empty())
                        for (const auto& r : m_researchDb)
                            if (r.data == m_unitsSelectedUpgrade && !r.title.empty()) { label = r.title; break; }
                    if (label.empty()) label = wxString::Format(spellcross_ui_locale::Tr("native.upgrade_number", "Upgrade #%d"), m_unitsSelectedUpgrade);
                    OriginalFillRect(image, 350, 391, 216, 16, selectedBand);
                    OriginalDrawSpellText(image, font, label, 353, 393, wxColour(35,35,35), 210, true);
                    if (it != m_upgradeDefs.end())
                    {
                        wxString effects;
                        auto addEffect = [&](const wxString& n, int v) {
                            if (!v) return;
                            if (!effects.empty()) effects += L"  ";
                            effects += n + wxString::Format(L" %+d", v);
                        };
                        addEffect(spellcross_ui_locale::Tr("native.move", "Move"), it->second.move);
                        addEffect(spellcross_ui_locale::Tr("native.defense", "Defense"), it->second.defence);
                        addEffect(RetailOriginalText(m_spellData, "BUTTONS", 37, spellcross_ui_locale::Tr("native.attack", "Attack")), it->second.attack);
                        addEffect(spellcross_ui_locale::Tr("native.attacks", "Attacks"), it->second.attackCount);
                        addEffect(spellcross_ui_locale::Tr("native.range", "Range"), it->second.range);
                        if (!effects.empty())
                            OriginalDrawSpellText(image, font, effects, 353, 410, dim, 210, true);
                    }
                    actionCost = GetTechUpgradeCost(m_unitsSelectedUpgrade);
                    actionTime = GetTechUpgradeTime(m_unitsSelectedUpgrade);
                    bool alreadyInstalled = false;
                    bool categoryBusy = false;
                    bool exclusiveBusy = false;
                    bool allowedToQueue = false;
                    if (m_unitsSelectedUnit < static_cast<int>(m_unitStates.size()))
                    {
                        const auto& state = m_unitStates[m_unitsSelectedUnit];
                        alreadyInstalled = std::find(state.upgrades.begin(), state.upgrades.end(), m_unitsSelectedUpgrade) != state.upgrades.end();
                        exclusiveBusy = state.pending_kind != 0;
                        allowedToQueue = state.cooldown_turns <= 0 ||
                            spellcross_strategy::HasPendingTechUpgrade(state.pending_upgrade_id);
                        if (it != m_upgradeDefs.end() && it->second.kind != UpgradeDefRec::Unknown)
                        {
                            const int slot = static_cast<int>(it->second.kind) - 1;
                            if (slot >= 0 && slot < 3) categoryBusy = state.pending_upgrade_id[slot] >= 0;
                        }
                    }
                    actionEnabled = allowedToQueue && !exclusiveBusy && !alreadyInstalled && !categoryBusy &&
                        actionCost >= 0 && actionTime > 0 && m_money >= actionCost;
                }
                else if (hasRearmChoice)
                {
                    OriginalFillRect(image, 350, 391, 216, 16, selectedBand);
                    OriginalDrawSpellText(image, font, wxString(spellcross_ui_locale::Tr("native.new_type_caption", "New type: ")) + GetUnitDisplayName(m_unitsSelectedRearmUnitId),
                        353, 393, wxColour(35,35,35), 210, true);
                    OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("native.rearm_warning", "Rearming reduces XP and removes upgrades."),
                        353, 410, dim, 210, true);
                    actionCost = GetUpgradeCost(u.unit_id, m_unitsSelectedRearmUnitId);
                    actionTime = GetUpgradeTime(m_unitsSelectedRearmUnitId);
                    actionEnabled = !hasCooldown && actionCost >= 0 && m_money >= actionCost;
                }
                else
                {
                    OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("native.choose_upgrade", "Select upgrade or new type"), 353, 397, dim, 210, true);
                }
            }

            if (hasCooldown)
                OriginalDrawSpellText(image, font,
                    wxString::Format(spellcross_ui_locale::Tr("native.unavailable", "Unavailable: %d turns"), m_unitStates[m_unitsSelectedUnit].cooldown_turns),
                    350, 423, warn, 216, true);
        }
        else
        {
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("native.choose_unit", "Select a unit."), 350, 350, dim, 216, true);
        }

        const bool canDisband = m_unitsSelectedUnit >= 0 && !hasCooldown;
        // Dynamic buttons sit around the native VMU_LST1 time/cost plate.
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 347, 438, L"Propustit", canDisband);
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 495, 438, L"OK", actionEnabled);

        // Time / cost text belongs inside the original VMU_LST1 inset.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 7, spellcross_ui_locale::Tr("strategic.time_caption", "Time:")), 424, 439, text, 28);
        const wxString actionTimeText = actionTime >= 0 ? wxString::Format(L"%d", actionTime) : wxString(L"-");
        OriginalDrawSpellText(image, font, actionTimeText, 455, 439, text, 28, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 8, spellcross_ui_locale::Tr("native.cost", "Cost:")), 424, 452, text, 28);
        const wxString actionCostText = actionCost >= 0 ? wxString::Format(L"%d", actionCost) : wxString(L"-");
        OriginalDrawSpellText(image, font, actionCostText, 455, 452, text, 28, true);

        // Common status area.  The turn appears here AND on the end-turn plate,
        // matching the original game.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 28, spellcross_ui_locale::Tr("native.money", "Money")), 578, 17, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_money), 578, 31, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 29, spellcross_ui_locale::Tr("native.research", "Research")), 578, 47, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_research), 578, 61, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 578, 77, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_turn), 578, 91, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 579, 436, text, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format("%02d", m_turn), 579, 452, text, 60, true);
    }


    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Buy)
    {
        SpellFont* font = m_spellData->font;
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& yellow = colours.category;
        const wxColour& selected = colours.selected;
        const wxColour& dim = colours.blocked;
        const wxColour listBg(32, 60, 20);
        const wxColour listGrid(40, 77, 32);
        const wxColour listFrame(77, 77, 77);
        const wxColour buttonBg(13, 51, 10);
        const wxColour buttonOff(22, 34, 20);
        const wxColour edgeHi(38, 94, 33);
        const wxColour edgeLo(3, 17, 3);

        EnsureUnitCostsLoaded();

        int maxUnits = 32;
        int maxCommanders = 14;
        GetOriginalBuyLimits(maxUnits, maxCommanders);

        // -------------------------------------------------------------
        // LEFT: permanent units. The native BUY screen has two columns of
        // 16 slots, all visible at once, with a 19-pixel row pitch.
        // -------------------------------------------------------------
        std::vector<int> flatBuyUnits;
        for (size_t pIdx = 0; pIdx < m_playerUnits.size(); ++pIdx)
            if (!IsTemporaryUnitIndex(pIdx))
                flatBuyUnits.push_back(static_cast<int>(pIdx));

        constexpr int buyRosterY = 11;
        constexpr int buyRosterRowH = 19;
        for (int slot = 0; slot < static_cast<int>(flatBuyUnits.size()) && slot < 32; ++slot)
        {
            const int pIdx = flatBuyUnits[static_cast<size_t>(slot)];
            if (pIdx < 0 || pIdx >= static_cast<int>(m_playerUnits.size()))
                continue;
            const auto& u = m_playerUnits[static_cast<size_t>(pIdx)];
            const int col = slot / 16;
            const int row = slot % 16;
            const int x = 31 + col * 152;
            const int y = buyRosterY + row * buyRosterRowH;
            const int ty = OriginalCenteredTextY(font, y, 17) + 1;
            OriginalDrawSpellText(image, font, GetUnitDisplayName(u.unit_id), x, ty, text, 129);

            if (haveNativeUiPal)
                OriginalDrawUnitIndicators(image, loader, nativeUiPal,
                    16 + col * 152, y, u.health, GetUnitStatusIconAsset(pIdx), false);

            if (pIdx < static_cast<int>(m_unitStates.size()) && m_unitStates[pIdx].cooldown_turns > 0)
                OriginalDrawSpellText(image, font,
                    wxString::Format(L"%d", m_unitStates[pIdx].cooldown_turns),
                    152 + col * 152, ty, green, 9, true);
        }

        // -------------------------------------------------------------
        // LEFT BOTTOM: owned commanders, seven slots per column.
        // -------------------------------------------------------------
        for (int slot = 0; slot < static_cast<int>(m_playerCommanders.size()) && slot < 14; ++slot)
        {
            const auto& commander = m_playerCommanders[static_cast<size_t>(slot)];
            const int col = slot / 7;
            const int row = slot % 7;
            const int y = 331 + row * 19;
            const int ty = OriginalCenteredTextY(font, y, 16) + 1;
            const wxString label = LocalizedOriginalRankAbbrev(m_spellData, commander.rank) + L" " + wxString::FromUTF8(commander.name);
            OriginalDrawSpellText(image, font, label, 31 + col * 153, ty, text, 122);
        }

        // -------------------------------------------------------------
        // UPPER RIGHT: original categorized purchase list.
        // -------------------------------------------------------------

        const auto buyRows = BuildOriginalBuyRows();
        bool selectedUnitPresent = false;
        bool selectedCommanderPresent = false;
        for (const auto& row : buyRows)
        {
            if (row.kind == OriginalBuyRowKind::Unit && row.id == m_originalBuySelectedUnitId)
                selectedUnitPresent = true;
            if (row.kind == OriginalBuyRowKind::Commander && row.id == m_originalBuySelectedCommander)
                selectedCommanderPresent = true;
        }
        if (!selectedUnitPresent)
            m_originalBuySelectedUnitId = -1;
        if (!selectedCommanderPresent)
            m_originalBuySelectedCommander = -1;

        constexpr int buyListY = 10;
        constexpr int buyListRowH = 14;
        const wxRect buyListViewport(418, 6, 135, 281);
        const int buyVisibleRows = OriginalStrategicListVisibleRows(font, buyListViewport, buyListY, buyListRowH);
        const int buyMaxScroll = std::max(0, static_cast<int>(buyRows.size()) - buyVisibleRows);
        m_originalBuyListScroll = std::clamp(m_originalBuyListScroll, 0, buyMaxScroll);
        m_originalScrollbarValue = &m_originalBuyListScroll;
        m_originalScrollbarMax = buyMaxScroll;
        m_originalScrollbarVisible = buyVisibleRows;
        m_originalScrollbarHeight = 287;

        for (int visible = 0; visible < buyVisibleRows; ++visible)
        {
            const int idx = m_originalBuyListScroll + visible;
            if (idx >= static_cast<int>(buyRows.size()))
                break;
            const auto& row = buyRows[static_cast<size_t>(idx)];
            if (row.kind == OriginalBuyRowKind::Spacer)
                continue;
            const int y = buyListY + visible * buyListRowH;
            if (row.kind == OriginalBuyRowKind::Heading)
            {
                OriginalDrawSpellTextClipped(image, font, row.label, 420, y, yellow, buyListViewport, 132, true);
                continue;
            }
            const bool isSelected =
                (row.kind == OriginalBuyRowKind::Unit && row.id == m_originalBuySelectedUnitId) ||
                (row.kind == OriginalBuyRowKind::Commander && row.id == m_originalBuySelectedCommander);
            OriginalDrawSpellTextClipped(image, font, row.label, 424, y,
                isSelected ? selected : (row.enabled ? text : dim), buyListViewport, 126);
        }


        // -------------------------------------------------------------
        // LOWER RIGHT: selected unit/commander information and purchase.
        // -------------------------------------------------------------
        int actionCost = -1;
        int actionTime = -1;
        bool actionEnabled = false;

        if (m_originalBuySelectedUnitId >= 0 && m_spellData && m_spellData->units)
        {
            const int tid = m_originalBuySelectedUnitId;
            if (auto* rec = m_spellData->units->GetUnit(tid))
            {
                OriginalDrawSpellText(image, font, GetUnitDisplayName(tid), 346, 296, text, 217);
                OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "INFOTEXT", 17, spellcross_ui_locale::Tr("native.attack_caption", "Attack:")), 369, 312, text, 126);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.light_attack", "Light: %d"), rec->attack_light), 385, 327, text, 112);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.heavy_attack", "Heavy: %d"), rec->attack_armored), 385, 342, text, 112);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.air_attack", "Air: %d"), rec->attack_air), 385, 357, text, 112);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("buy.stats.objects", "Objects: %d"), rec->attack_objects), 385, 372, text, 112);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("buy.stats.defense", "Defense: %d"), rec->defence), 369, 387, text, 128);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("native.range_value", "Range: %d"), rec->fire_range), 369, 402, text, 128);
                OriginalDrawSpellText(image, font, wxString::Format(spellcross_ui_locale::Tr("buy.stats.sight", "Sight: %d"), rec->sdir), 369, 417, text, 128);

                if (rec->icon_glyph)
                {
                    wxBitmap* iconBmp = rec->icon_glyph->Render(56, 48);
                    if (iconBmp && iconBmp->IsOk())
                    {
                        wxImage src = iconBmp->ConvertToImage();
                        if (src.IsOk() && src.GetData())
                        {
                            unsigned char* dst = image.GetData();
                            const unsigned char* sd = src.GetData();
                            const unsigned char* sa = src.HasAlpha() ? src.GetAlpha() : nullptr;
                            const int sw = src.GetWidth();
                            const int sh = src.GetHeight();
                            for (int sy = 0; sy < sh; ++sy)
                                for (int sx = 0; sx < sw; ++sx)
                                {
                                    const size_t sp = static_cast<size_t>(sy) * sw + sx;
                                    const unsigned char rr = sd[sp * 3u + 0];
                                    const unsigned char gg = sd[sp * 3u + 1];
                                    const unsigned char bb = sd[sp * 3u + 2];
                                    if ((sa && sa[sp] == 0) || (!sa && rr < 12 && gg < 12 && bb < 12))
                                        continue;
                                    const int dx = 505 + sx;
                                    const int dy = 299 + sy;
                                    if (dx < 0 || dx >= image.GetWidth() || dy < 0 || dy >= image.GetHeight())
                                        continue;
                                    const size_t dp = (static_cast<size_t>(dy) * image.GetWidth() + dx) * 3u;
                                    dst[dp + 0] = rr; dst[dp + 1] = gg; dst[dp + 2] = bb;
                                }
                        }
                    }
                    delete iconBmp;
                }
            }

            actionCost = GetUnitBuyCost(tid);
            actionTime = 2;
            int ownedUnits = 0;
            for (size_t i = 0; i < m_playerUnits.size(); ++i)
                if (!IsTemporaryUnitIndex(i))
                    ++ownedUnits;
            actionEnabled = actionCost > 0 && m_money >= actionCost && ownedUnits < maxUnits;
        }
        else if (m_originalBuySelectedCommander >= 0 &&
                 m_originalBuySelectedCommander < static_cast<int>(m_availableCommanders.size()))
        {
            const auto& commander = m_availableCommanders[static_cast<size_t>(m_originalBuySelectedCommander)];
            const wxString label = LocalizedOriginalRankAbbrev(m_spellData, commander.rank) + L" " + wxString::FromUTF8(commander.name);
            OriginalDrawSpellText(image, font, label, 346, 296, text, 217);
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("native.alliance_commander", "Alliance commander"), 369, 322, text, 128);
            actionCost = 0;
            actionTime = 1;
            actionEnabled = static_cast<int>(m_playerCommanders.size()) < maxCommanders;
        }

        OriginalDrawActionButton(image, font, loader, nativeUiPal,
            495, 438, RetailOriginalText(m_spellData, "BUTTONS", 46, spellcross_ui_locale::Tr("buy.action.buy", "Buy")), actionEnabled);

        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 7, spellcross_ui_locale::Tr("native.time", "Time:")), 423, 438, text, 38);
        OriginalDrawSpellText(image, font,
            actionTime >= 0 ? wxString::Format(L"%d", actionTime) : wxString(L"-"),
            469, 438, text, 25);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 8, spellcross_ui_locale::Tr("native.cost", "Cost:")), 423, 454, text, 38);
        OriginalDrawSpellText(image, font,
            actionCost >= 0 ? wxString::Format(L"%d", actionCost) : wxString(L"-"),
            469, 454, text, 25);

        // Common right-hand status and end-turn plate.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 28, spellcross_ui_locale::Tr("native.money", "Money")), 578, 17, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_money), 578, 31, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 29, spellcross_ui_locale::Tr("native.research", "Research")), 578, 47, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_research), 578, 61, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 578, 77, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", m_turn), 578, 91, text, 61, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "OTHER", 39, spellcross_ui_locale::Tr("native.turn", "Turn")), 579, 436, text, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format("%02d", m_turn), 579, 452, text, 60, true);
    }

    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Research)
    {
        SpellFont* font = m_spellData->font;
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& yellow = colours.category;
        const wxColour& red = colours.selected;
        const wxColour& dim = colours.blocked;
        const wxColour done(76, 132, 76);
        const wxColour progress(232, 74, 67);
        EnsureResearchLoaded();

        // The DOS VMR_FULL resource is only the metallic silhouette. The tall
        // research browser on the right is a live CRT panel drawn/populated by
        // the game. Stage 6 left that area black, which is why the restored
        // research screen looked visibly broken. Recreate the native green
        // grid/list frame before painting the dynamic rows.
        constexpr int researchListX = 417;
        constexpr int researchListY = 12;
        constexpr int researchListW = 136;
        constexpr int researchListH = 464; // STRRSR.QH

        auto groupLabel = [this](const wxString& g) -> wxString {
            if (g == "Global") return RetailOriginalText(m_spellData, "OTHER", 22, spellcross_ui_locale::Tr("research.group.global", "Global"));
            if (g == "Technologies") return RetailOriginalText(m_spellData, "OTHER", 24, spellcross_ui_locale::Tr("research.group.technologies", "Technologies"));
            if (g == "Upgrades") return RetailOriginalText(m_spellData, "OTHER", 25, spellcross_ui_locale::Tr("research.group.upgrades", "Upgrades"));
            if (g == "Races") return RetailOriginalText(m_spellData, "OTHER", 23, spellcross_ui_locale::Tr("research.group.races", "Races and units"));
            return g;
        };
        struct RRow { bool heading=false; int index=-1; wxString label; };
        std::vector<RRow> rows;
        wxString lastGroup;
        for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
        {
            const ResearchItem& it = m_researchDb[static_cast<size_t>(i)];
            if (!IsResearchAvailable(it)) continue;
            if (it.group != lastGroup)
            {
                lastGroup = it.group;
                if (!lastGroup.empty()) rows.push_back({true, -1, groupLabel(lastGroup)});
            }
            rows.push_back({false, i, it.title});
        }

        constexpr int listX = 421, listY = 12, rowH = 14;
        const wxRect researchListViewport(researchListX, researchListY, researchListW, researchListH);
        const int visibleRows = OriginalStrategicListVisibleRows(font, researchListViewport, listY, rowH);
        const int maxScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
        // The selected research project must not snap the scroll position
        // back on EVERY paint. Doing so made dragging/wheeling the native
        // scrollbar impossible as soon as its selection left the viewport.
        m_originalResearchListScroll = std::clamp(m_originalResearchListScroll, 0, maxScroll);
        m_originalScrollbarValue = &m_originalResearchListScroll;
        m_originalScrollbarMax = maxScroll;
        m_originalScrollbarVisible = visibleRows;
        m_originalScrollbarHeight = 472;
        for (int vr = 0; vr < visibleRows; ++vr)
        {
            const int ri = m_originalResearchListScroll + vr;
            if (ri >= static_cast<int>(rows.size())) break;
            const RRow& row = rows[static_cast<size_t>(ri)];
            const int y = listY + vr * rowH;
            if (row.heading)
                OriginalDrawSpellTextClipped(image, font, row.label, listX, y, yellow, researchListViewport, 130, true);
            else
            {
                const bool selected = row.index == m_researchBrowseIndex;
                const ResearchItem& rowItem = m_researchDb[static_cast<size_t>(row.index)];
                const bool paused = (rowItem.id >= 0 &&
                    m_researchProgressById.count(rowItem.id) > 0 &&
                    m_researchProgressById.at(rowItem.id) > 0 &&
                    row.index != m_researchActiveIndex);
                // Original DOS UI marks a stopped project with a green bulb.
                // We draw the small luminous marker separately so the item text
                // keeps the original white/red selection colour.
                if (paused)
                {
                    OriginalFillRect(image, listX + 1, y + 5, 4, 4, green);
                    OriginalFillRect(image, listX + 2, y + 4, 2, 6, green);
                }
                const bool activeProject = row.index == m_researchActiveIndex;
                const wxColour& rowColour = selected ? red : (activeProject ? green : text);
                OriginalDrawSpellTextClipped(image, font, row.label, listX + 7, y, rowColour, researchListViewport, 122);
            }
        }

        if (m_researchActiveIndex >= 0 && m_researchActiveIndex < static_cast<int>(m_researchDb.size()))
        {
            const ResearchItem& active = m_researchDb[static_cast<size_t>(m_researchActiveIndex)];
            OriginalDrawSpellText(image, font, active.title, 31, 8, text, 228, true);
            const int cost = std::max(1, active.cost);
            const int prog = m_researchProgressById.count(active.id) ? m_researchProgressById.at(active.id) : 0;

            // STRRSR.QH defines the progress indicator at 14,33,262x21.
            // The coloured liquid itself occupies the inner glass cavity; tint
            // that cavity while retaining RSRCH_BG's original glass highlights.
            constexpr int tubeX = 14;
            constexpr int tubeY = 35;
            constexpr int tubeW = 262;
            constexpr int tubeH = 16;
            const int fill = std::clamp((prog * tubeW) / cost, 0, tubeW);
            if (fill > 0 && image.GetData())
            {
                static constexpr int leftInset[tubeH] = {5,3,2,1,1,0,0,0,0,0,0,1,1,2,3,5};
                unsigned char* px = image.GetData();
                const int iw = image.GetWidth();
                const int ih = image.GetHeight();
                for (int yy = 0; yy < tubeH; ++yy)
                {
                    const int inset = leftInset[yy];
                    const int rowW = std::max(0, fill - inset);
                    if (rowW <= 0) continue;
                    const wxColour tint = (yy <= 2)
                        ? wxColour(226, 108, 105)
                        : ((yy >= 13) ? wxColour(202, 72, 68) : progress);
                    const int py = tubeY + yy;
                    for (int xx = 0; xx < rowW; ++xx)
                    {
                        const int pxX = tubeX + inset + xx;
                        if (pxX < 0 || pxX >= iw || py < 0 || py >= ih) continue;
                        const size_t dp = (static_cast<size_t>(py) * static_cast<size_t>(iw) + static_cast<size_t>(pxX)) * 3u;
                        // Tint rather than overwrite: the tube's original glass
                        // highlights remain visible over the pink research fluid.
                        px[dp + 0] = static_cast<unsigned char>((px[dp + 0] * 32 + tint.Red()   * 68) / 100);
                        px[dp + 1] = static_cast<unsigned char>((px[dp + 1] * 32 + tint.Green() * 68) / 100);
                        px[dp + 2] = static_cast<unsigned char>((px[dp + 2] * 32 + tint.Blue()  * 68) / 100);
                    }
                }
            }

            // Keep the active project visible even while paused. Pausing only
            // stops spending research points; the text remains independently
            // scrollable inside the upper research window.
            const wxString txt = active.brief.empty() ? active.info : active.brief;
            const auto lines = OriginalWrapText(font, txt, 356, 200);
            constexpr int visibleTextLines = 9;
            const int maxTextScroll = std::max(0, static_cast<int>(lines.size()) - visibleTextLines);
            m_originalResearchActiveTextScroll = std::clamp(m_originalResearchActiveTextScroll, 0, maxTextScroll);
            int y = 73;
            for (int li = 0; li < visibleTextLines; ++li)
            {
                const int src = m_originalResearchActiveTextScroll + li;
                if (src >= static_cast<int>(lines.size())) break;
                OriginalDrawSpellText(image, font, lines[static_cast<size_t>(src)], 20, y, green, 365, true);
                y += 14;
            }
        }

        if (m_researchBrowseIndex >= 0 && m_researchBrowseIndex < static_cast<int>(m_researchDb.size()))
        {
            const ResearchItem& browse = m_researchDb[static_cast<size_t>(m_researchBrowseIndex)];
            OriginalDrawSpellText(image, font, browse.title, 31, 236, text, 228, true);
            const wxString txt = browse.info.empty() ? browse.brief : browse.info;
            const auto lines = OriginalWrapText(font, txt, 356, 200);
            constexpr int visibleBrowseLines = 9;
            const int maxBrowseScroll = std::max(0, static_cast<int>(lines.size()) - visibleBrowseLines);
            m_originalResearchBrowseTextScroll = std::clamp(m_originalResearchBrowseTextScroll, 0, maxBrowseScroll);
            int y = 286;
            for (int li = 0; li < visibleBrowseLines; ++li)
            {
                const int src = m_originalResearchBrowseTextScroll + li;
                if (src >= static_cast<int>(lines.size())) break;
                OriginalDrawSpellText(image, font, lines[static_cast<size_t>(src)], 20, y, green, 365, true);
                y += 14;
            }
        }

        // In the DOS screen the middle button is a STOP control for the currently
        // running project; choosing/starting a project is confirmed with OK below.
        const bool researchRunning = (m_researchAllocPerTurn > 0 &&
            m_researchActiveIndex >= 0 && m_researchActiveIndex < static_cast<int>(m_researchDb.size()));
        bool canConfirm = false;
        if (!researchRunning && m_researchBrowseIndex >= 0 &&
            m_researchBrowseIndex < static_cast<int>(m_researchDb.size()))
        {
            const ResearchItem& cand = m_researchDb[static_cast<size_t>(m_researchBrowseIndex)];
            canConfirm = IsResearchAvailable(cand);
        }
        // COMMON.FS tooltip geometry: STOP 305,227,69x28; OK 305,438,69x28.
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 304, 224, L"STOP", researchRunning);
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 304, 436, L"OK", canConfirm);

        OriginalDrawStrategicStatus(image, font, m_money, m_research, m_turn, strategic_english(m_spellData));
    }

    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Info)
    {
        SpellFont* font = m_spellData->font;
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& yellow = colours.category;
        const wxColour& red = colours.selected;
        EnsureResearchLoaded();

        // INFO uses the same live list backing as RESEARCH. VMI_FULL only
        // supplies the metal silhouette, so the CRT/grid must be painted here.
        constexpr int infoListX = 417;
        constexpr int infoListY = 7;
        constexpr int infoListW = 136;
        constexpr int infoListH = 467; // STRINFO.QH

        auto groupLabel = [this](const wxString& g) -> wxString {
            if (g == "Global") return RetailOriginalText(m_spellData, "OTHER", 22, spellcross_ui_locale::Tr("research.group.global", "Global"));
            if (g == "Technologies") return RetailOriginalText(m_spellData, "OTHER", 24, spellcross_ui_locale::Tr("research.group.technologies", "Technologies"));
            if (g == "Upgrades") return RetailOriginalText(m_spellData, "OTHER", 25, spellcross_ui_locale::Tr("research.group.upgrades", "Upgrades"));
            if (g == "Races") return RetailOriginalText(m_spellData, "OTHER", 23, spellcross_ui_locale::Tr("research.group.races", "Races and units"));
            return g;
        };
        struct IRow { bool heading=false; int index=-1; wxString label; };
        std::vector<IRow> rows;
        wxString lastGroup;
        for (int i = 0; i < static_cast<int>(m_researchDb.size()); ++i)
        {
            const ResearchItem& it = m_researchDb[static_cast<size_t>(i)];
            if (!IsInfoItemVisible(it)) continue;
            if (it.group != lastGroup)
            {
                lastGroup = it.group;
                if (!lastGroup.empty()) rows.push_back({true, -1, groupLabel(lastGroup)});
            }
            rows.push_back({false, i, it.title});
        }
        if (m_infoBrowseIndex < 0)
            for (const auto& row : rows) if (!row.heading) { m_infoBrowseIndex = row.index; break; }

        constexpr int listY = 12, rowH = 14;
        const wxRect infoListViewport(infoListX, infoListY, infoListW, infoListH);
        const int visibleRows = OriginalStrategicListVisibleRows(font, infoListViewport, listY, rowH);
        const int maxListScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
        m_originalInfoListScroll = std::clamp(m_originalInfoListScroll, 0, maxListScroll);
        m_originalScrollbarValue = &m_originalInfoListScroll;
        m_originalScrollbarMax = maxListScroll;
        m_originalScrollbarVisible = visibleRows;
        m_originalScrollbarHeight = 472;
        for (int vr = 0; vr < visibleRows; ++vr)
        {
            const int ri = m_originalInfoListScroll + vr;
            if (ri >= static_cast<int>(rows.size())) break;
            const auto& row = rows[static_cast<size_t>(ri)];
            const int y = listY + vr * rowH;
            if (row.heading)
                OriginalDrawSpellTextClipped(image, font, row.label, 421, y, yellow, infoListViewport, 132, true);
            else
                OriginalDrawSpellTextClipped(image, font, row.label, 424, y,
                    row.index == m_infoBrowseIndex ? red : text, infoListViewport, 128);
        }

        wxString body;
        if (m_infoBrowseIndex >= 0 && m_infoBrowseIndex < static_cast<int>(m_researchDb.size()))
        {
            const ResearchItem& cur = m_researchDb[static_cast<size_t>(m_infoBrowseIndex)];
            body = cur.info.empty() ? cur.brief : cur.info;
        }
        auto allLines = OriginalWrapText(font, body, 374, 200);
        constexpr int visibleTextLines = 29;
        const int maxTextScroll = std::max(0, static_cast<int>(allLines.size()) - visibleTextLines);
        m_originalInfoTextScroll = std::clamp(m_originalInfoTextScroll, 0, maxTextScroll);
        int y = 17;
        for (int i = 0; i < visibleTextLines; ++i)
        {
            const int li = m_originalInfoTextScroll + i;
            if (li >= static_cast<int>(allLines.size())) break;
            OriginalDrawSpellText(image, font, allLines[static_cast<size_t>(li)], 20, y, green, 378);
            y += 14;
        }
        // The native INFO controls are actual green grid buttons inside the
        // metal recess, not bare labels. Their text is vertically centred in
        // the live button face (the previous hard-coded y=444 sat too high).
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 197, 438, RetailOriginalText(m_spellData, "BUTTONS", 67, spellcross_ui_locale::Tr("native.down", "Down")),
            m_originalInfoTextScroll < maxTextScroll);
        OriginalDrawActionButton(image, font, loader, nativeUiPal, 284, 438, RetailOriginalText(m_spellData, "BUTTONS", 68, spellcross_ui_locale::Tr("native.up", "Up")),
            m_originalInfoTextScroll > 0);

        OriginalDrawStrategicStatus(image, font, m_money, m_research, m_turn, strategic_english(m_spellData));
    }

    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Resources)
    {
        SpellFont* font = m_spellData->font;
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour dark(8, 35, 9);
        const wxColour border(0, 215, 0);

        // Keep the restored screen and the working wx page on exactly the same
        // strategic-point state.  This also migrates old Stage-6 saves on sight.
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
                if (it->second.incomePerTurn <= 0 && t.strategic_points_per_turn > 0)
                    it->second.incomePerTurn = t.strategic_points_per_turn;
                if (it->second.total <= 0 && t.strategic_points_total > 0)
                {
                    it->second.total = t.strategic_points_total;
                    it->second.remaining = it->second.total;
                }
                it->second.remaining = std::clamp(it->second.remaining, 0, std::max(0, it->second.total));
            }
        }
        SetGlobalResearchAllocation(m_territoryResources[kResourcesMetaTerritoryId].researchCarry);

        // FACTORY.LZ is correctly registered at (6,8).  Older restoration passes
        // authored the live map overlay while the asset was incorrectly at (3,8),
        // so the live layer must use the same +3 px X registration as the asset.
        constexpr int mapX = 99, mapY = 18, mapW = 379, mapH = 259;
        if (m_hasClk && m_clkW == mapW && m_clkH == mapH &&
            m_clkValues.size() == static_cast<size_t>(mapW * mapH))
        {
            unsigned char* dst = image.GetData();
            wxImage sourceMap;
            if (m_bgBitmap.IsOk())
            {
                sourceMap = m_bgBitmap.ConvertToImage();
                if (sourceMap.IsOk() && (sourceMap.GetWidth() != mapW || sourceMap.GetHeight() != mapH))
                    sourceMap = sourceMap.Scale(mapW, mapH, wxIMAGE_QUALITY_NEAREST);
            }
            const unsigned char* srcMap = sourceMap.IsOk() ? sourceMap.GetData() : nullptr;
            auto isOwned = [this](int tid) {
                return std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), tid) != m_ownedTerritories.end();
            };

            for (int py = 0; py < mapH; ++py)
            {
                for (int px = 0; px < mapW; ++px)
                {
                    const uint8_t raw = m_clkValues[static_cast<size_t>(py) * mapW + px];
                    if (!raw) continue;
                    const bool edge = raw >= 129;
                    const int tid = edge ? static_cast<int>(raw) - 128 : static_cast<int>(raw);
                    if (tid <= 0 || !isOwned(tid)) continue;

                    const auto rs = m_territoryResources.find(tid);
                    const bool depleted = rs != m_territoryResources.end() && rs->second.remaining <= 0;
                    const bool selected = tid == m_selectedTerritory;
                    unsigned char rr = selected ? 35 : (depleted ? 70 : 5);
                    unsigned char gg = selected ? 245 : (depleted ? 86 : 180);
                    unsigned char bb = selected ? 20 : (depleted ? 70 : 7);
                    if (!edge && srcMap)
                    {
                        const size_t sp = (static_cast<size_t>(py) * mapW + px) * 3u;
                        const int lum = (static_cast<int>(srcMap[sp+0]) + srcMap[sp+1] + srcMap[sp+2]) / 3;
                        if (!depleted)
                            gg = static_cast<unsigned char>(std::clamp(95 + lum, 105, selected ? 255 : 235));
                    }
                    if (edge) { rr = 1; gg = 22; bb = 1; }
                    const int dx = mapX + px, dy = mapY + py;
                    if (dx < 0 || dy < 0 || dx >= image.GetWidth() || dy >= image.GetHeight()) continue;
                    const size_t dp = (static_cast<size_t>(dy) * image.GetWidth() + dx) * 3u;
                    dst[dp+0] = rr; dst[dp+1] = gg; dst[dp+2] = bb;
                }
            }

            // Original labels mean "SB per turn (turns remaining)".
            for (int tid : m_ownedTerritories)
            {
                const auto c = m_territoryCentroids.find(tid);
                const auto rs = m_territoryResources.find(tid);
                if (tid <= 0 || c == m_territoryCentroids.end() || rs == m_territoryResources.end()) continue;
                const TerritoryResourceState& st = rs->second;
                if (st.incomePerTurn <= 0 || st.remaining <= 0) continue;
                const int rounds = (st.remaining + st.incomePerTurn - 1) / st.incomePerTurn;
                const wxString label = wxString::Format(L"%d (%d)", st.incomePerTurn, rounds);
                const int tw = OriginalTextWidth(font, label) + 8;
                const int bx = mapX + c->second.x - tw / 2;
                const int by = mapY + c->second.y - 8;
                OriginalFillRect(image, bx, by, tw, 17, dark);
                OriginalHLine(image, bx, bx + tw - 1, by, border);
                OriginalHLine(image, bx, bx + tw - 1, by + 16, border);
                OriginalVLine(image, bx, by, by + 16, border);
                OriginalVLine(image, bx + tw - 1, by, by + 16, border);
                OriginalDrawSpellText(image, font, label, bx + 4, by + 3, text, tw - 8, true);
            }
        }

        // Resources overlay geometry verified against the original 640x480 game
        // capture and COMMON.FS/STRRES.QH.  Do not apply one shared Y offset here:
        // the source values sit in differently-sized native FACTORY.LZ boxes.
        //
        // FACTORY.LZ geometry in this composited framebuffer:
        //   yield cells : x=88..489, pitch 25, y=335..356
        //   total box   : x=262..315, y=376..406
        //   research    : x=167..226, y=406..446
        //   money       : x=342..401, y=406..446
        //   slider fill : x=251..317, y=422..437
        // STRRES.QH independently identifies the corresponding native controls
        // (resource row / total / research / money / allocation slider).

        // The original FACTORY row has sixteen 25px cells.  Draw the current
        // per-territory yields centred in those exact cells.
        int slot = 0;
        for (int tid : m_ownedTerritories)
        {
            const auto it = m_territoryResources.find(tid);
            if (it == m_territoryResources.end() || slot >= 16) continue;
            const int yield = std::min(std::max(0, it->second.incomePerTurn), std::max(0, it->second.remaining));
            if (yield <= 0) continue;
            OriginalDrawSpellText(image, font, wxString::Format(L"%d", yield),
                88 + slot * 25, 339, text, 25, true);
            ++slot;
        }

        const int totalIncome = GetCurrentStrategicPointIncome();
        OriginalDrawSpellText(image, font, wxString::Format(L"%d", totalIncome),
            262, 384, green, 54, true);

        const int maxResearch = totalIncome / 3;
        const int R = std::clamp(m_resourcesGlobalResearch, 0, maxResearch);
        const int M = std::max(0, totalIncome - 3 * R);

        // Native lower information boxes.  Labels and values have different
        // baselines in the original; a shared offset is visibly wrong.
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 29, spellcross_ui_locale::Tr("native.research", "Research")), 167, 410, green, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format(L"%d", R), 167, 430, green, 60, true);
        OriginalDrawSpellText(image, font, RetailOriginalText(m_spellData, "BIG_MAP", 28, spellcross_ui_locale::Tr("native.money", "Money")), 342, 410, green, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format(L"%d", M), 342, 430, green, 60, true);

        // FACTORY.LZ deliberately contains palette-index-131 pink placeholder
        // pixels throughout the allocation control (centre bar *and* parts of
        // the arrow/connector chrome).  In the original 640x480 capture none
        // of that pink survives: those pixels are recoloured to the dark meter
        // green, then the allocated part of the centre bar is painted bright.
        constexpr int meterX = 251, meterY = 422, meterW = 67, meterH = 16;
        const wxColour meterEmpty(4, 134, 4);
        const wxColour meterFill(4, 219, 4);
        if (unsigned char* rgb = image.GetData())
        {
            constexpr int recolorX0 = 223, recolorY0 = 408;
            constexpr int recolorX1 = 347, recolorY1 = 447; // exclusive
            for (int yy = recolorY0; yy < recolorY1; ++yy)
            {
                for (int xx = recolorX0; xx < recolorX1; ++xx)
                {
                    const size_t q = (static_cast<size_t>(yy) * image.GetWidth() + xx) * 3u;
                    if (rgb[q + 0] == 219 && rgb[q + 1] == 100 && rgb[q + 2] == 129)
                    {
                        rgb[q + 0] = meterEmpty.Red();
                        rgb[q + 1] = meterEmpty.Green();
                        rgb[q + 2] = meterEmpty.Blue();
                    }
                }
            }
        }
        OriginalFillRect(image, meterX, meterY, meterW, meterH, meterEmpty);
        if (maxResearch > 0 && R > 0)
        {
            const int fill = std::clamp((R * meterW) / maxResearch, 1, meterW);
            OriginalFillRect(image, meterX, meterY, fill, meterH, meterFill);
        }
        OriginalDrawStrategicStatus(image, font, m_money, m_research, m_turn, strategic_english(m_spellData));
    }

    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Stats)
    {
        SpellFont* font = m_spellData->font;
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& text = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& dim = colours.blocked;

        // STRSTAT.QH defines the three outer regions. The internal geometry
        // and text origins are measured in the original 640x480 DOS capture
        // (Statistiky.png at 2x), with STATS.LZ registered at (6,8).
        // FONT_001.FNT is 14px high; its uppercase/digit ink starts at y+3.
        constexpr int kStatsLabelX = 138;
        constexpr int kStatsLabelX1 = 220;
        constexpr int kStatsAllianceX1 = 355;
        constexpr int kStatsX1 = 494;
        constexpr int kStatsLevelOffset = 155;

        auto drawCentered = [&](const wxString& value, int x0, int x1, int y,
                                const wxColour& colour)
        {
            OriginalDrawSpellText(image, font, value, x0, y, colour, x1 - x0, true);
        };

        const std::array<wxString,4> labels = {RetailOriginalText(m_spellData, "OTHER", 44, spellcross_ui_locale::Tr("stats.light", "Light")), RetailOriginalText(m_spellData, "OTHER", 45, spellcross_ui_locale::Tr("stats.heavy", "Heavy")), RetailOriginalText(m_spellData, "OTHER", 46, spellcross_ui_locale::Tr("stats.air", "Air")), RetailOriginalText(m_spellData, "OTHER", 47, spellcross_ui_locale::Tr("stats.commanders", "Commanders"))};
        const auto allianceHeader = RetailOriginalText(m_spellData, "OTHER", 48, spellcross_ui_locale::Tr("stats.alliance_losses", "Alliance - losses"));
        const auto enemyHeader = RetailOriginalText(m_spellData, "OTHER", 49, spellcross_ui_locale::Tr("stats.enemy_losses", "Other Side - losses"));

        auto drawLossTable = [&](const wxString& title, const std::array<int,4>& alliance,
                                 const std::array<int,4>& enemy, int dy)
        {
            // The title is centred at x=318, the numeric columns at x=288
            // and x=425 (original screenshot). Both tables use the same
            // 26px row pitch, not the previously uneven estimated rows.
            drawCentered(title, 161, 475, 36 + dy, text);
            drawCentered(allianceHeader, 222, 352, 59 + dy, text);
            drawCentered(enemyHeader, 357, kStatsX1 - 1, 59 + dy, text);
            for (int r = 0; r < 4; ++r)
            {
                const int y = 83 + dy + 26 * r;
                const auto idx = static_cast<size_t>(r);
                // Keep the entire native label cell available: the English
                // "Commanders" needs more than the old 77px clipping width.
                OriginalDrawSpellText(image, font, labels[idx], kStatsLabelX, y,
                    text, kStatsLabelX1 - kStatsLabelX);
                drawCentered(wxString::Format(L"%d", alliance[idx]),
                    kStatsLabelX1 + 2, kStatsAllianceX1 - 1, y, text);
                drawCentered(wxString::Format(L"%d", enemy[idx]),
                    kStatsAllianceX1 + 2, kStatsX1 - 1, y, text);
            }
        };

        const std::array<int,4> ay = {m_lossStats.alliance_all.light, m_lossStats.alliance_all.heavy,
                                      m_lossStats.alliance_all.air, m_lossStats.alliance_all.commanders};
        const std::array<int,4> ey = {m_lossStats.enemy_all.light, m_lossStats.enemy_all.heavy,
                                      m_lossStats.enemy_all.air, m_lossStats.enemy_all.commanders};
        const std::array<int,4> al = {m_lossStats.alliance_level.light, m_lossStats.alliance_level.heavy,
                                      m_lossStats.alliance_level.air, m_lossStats.alliance_level.commanders};
        const std::array<int,4> el = {m_lossStats.enemy_level.light, m_lossStats.enemy_level.heavy,
                                      m_lossStats.enemy_level.air, m_lossStats.enemy_level.commanders};
        drawLossTable(RetailOriginalText(m_spellData, "OTHER", 50, spellcross_ui_locale::Tr("stats.game", "Overall game statistics")), ay, ey, 0);
        drawLossTable(RetailOriginalText(m_spellData, "OTHER", 51, spellcross_ui_locale::Tr("stats.level", "Current level statistics")), al, el, kStatsLevelOffset);

        auto localizedRank = [this](int rank) -> wxString {
            static constexpr const char* ranks[] = {
                "Lieutenant", "First lieutenant", "Captain", "Major",
                "Lieutenant colonel", "Colonel", "Major general",
                "Lieutenant general", "Army general"
            };
            if (rank >= 0 && rank < static_cast<int>(sizeof(ranks) / sizeof(ranks[0])))
            {
                const std::string key = "stats.rank." + std::to_string(rank);
                return RetailOriginalText(m_spellData, "HODNOSTI",
                    static_cast<size_t>(rank * 2),
                    spellcross_ui_locale::Tr(key.c_str(), ranks[rank]));
            }
            return spellcross_ui_locale::Tr("stats.rank_unknown", "Rank") +
                wxString::Format(L" %d", rank);
        };
        int maxUnits = 0, maxCommanders = 0;
        if (const CommanderRankRec* rr = FindRankRec(m_player.rank))
        {
            maxUnits = std::clamp(rr->max_units, 0, 32);
            maxCommanders = std::clamp(rr->max_commanders, 0, 14);
        }
        const int nextExp = FindNextRankExp(m_player.rank);

        // Original player panel (STRSTAT.QH: 132,344,256,102).
        // DOS screenshot: title x=142, fields x=158, text origins y=354,
        // 370,386,402,418. Each value follows the actual localized caption,
        // rather than a fixed X coordinate that overlaps longer translations.
        constexpr int playerRight = 384;
        constexpr int playerFieldX = 158;
        constexpr int playerGap = 4; // in addition to the font's final advance

        auto drawPlayerField = [&](wxString caption, const wxString& value, int y)
        {
            caption.Trim(true).Trim(false);
            if (!caption.EndsWith(":"))
                caption += ":";
            const int valueWidth = OriginalTextWidth(font, value);
            const int maxCaptionWidth = std::max(0,
                playerRight - playerFieldX - playerGap - valueWidth);

            // Normal retail CZ/EN captions fit in full. If an unusually long
            // value consumes the row, abbreviate the caption, never overpaint
            // the value or the panel frame.
            if (OriginalTextWidth(font, caption) > maxCaptionWidth)
            {
                const wxString ellipsis = "...";
                while (!caption.empty() &&
                       OriginalTextWidth(font, caption + ellipsis) > maxCaptionWidth)
                    caption.RemoveLast();
                if (OriginalTextWidth(font, caption + ellipsis) <= maxCaptionWidth)
                    caption += ellipsis;
                else
                    caption.clear();
            }
            const int captionWidth = OriginalTextWidth(font, caption);
            const int valueX = playerFieldX + (caption.empty() ? 0 : captionWidth + playerGap);
            if (!caption.empty())
                OriginalDrawSpellText(image, font, caption, playerFieldX, y, green, captionWidth);
            OriginalDrawSpellText(image, font, value, valueX, y, dim, playerRight - valueX);
        };

        wxString playerPrefix = spellcross_ui_locale::Tr("stats.player_prefix", "Player - ");
        playerPrefix.Trim(true);
        OriginalDrawSpellText(image, font, playerPrefix + " " + wxString::FromUTF8(m_player.name),
            142, 354, text, playerRight - 142);
        drawPlayerField(RetailOriginalText(m_spellData, "OTHER", 54, spellcross_ui_locale::Tr("stats.rank_caption", "Rank:")),
            localizedRank(m_player.rank), 370);
        drawPlayerField(RetailOriginalText(m_spellData, "INFOTEXT", 10, spellcross_ui_locale::Tr("stats.experience_caption", "Experience:")),
            nextExp > m_player.experience ? wxString::Format(L"%d (%d)", m_player.experience, nextExp)
                                          : wxString::Format(L"%d (-)", m_player.experience), 386);
        drawPlayerField(RetailOriginalText(m_spellData, "OTHER", 55, spellcross_ui_locale::Tr("stats.max_units", "Max. permanent units:")),
            wxString::Format(L"%d", maxUnits), 402);
        drawPlayerField(RetailOriginalText(m_spellData, "OTHER", 56, spellcross_ui_locale::Tr("stats.max_commanders", "Max. commanders:")),
            wxString::Format(L"%d", maxCommanders), 418);

        OriginalDrawStrategicStatus(image, font, m_money, m_research, m_turn, strategic_english(m_spellData));
    }

    if (image.IsOk() && m_spellData->font &&
        m_originalStrategicScreen == OriginalStrategicScreen::Options)
    {
        SpellFont* font = m_spellData->font;
        const wxColour green(0, 242, 0);
        const wxColour dim(90, 112, 90);
        const wxColour selected(255, 224, 24);

        // Save/load columns: STROPT.QH defines the exact parent rectangles;
        // the OPTIONS layout uses nine rows at a 31 px pitch.  The live button
        // is 28 px high (22..49 inclusive for row 0), while the central save
        // caption lives in the OPTIONS.LZ well at y=27..44.
        for (int i = 0; i < kOptSaveSlotCount; ++i)
        {
            const int slot = i + 1;
            const OriginalUiRect loadButton {
                kOptLoadColumn.x,
                kOptLoadColumn.y + i * kOptSaveRowPitch,
                kOptLoadColumn.w,
                kOptSaveButtonH
            };
            const OriginalUiRect saveButton {
                kOptSaveColumn.x,
                kOptSaveColumn.y + i * kOptSaveRowPitch,
                kOptSaveColumn.w,
                kOptSaveButtonH
            };
            const OriginalUiRect slotRow {
                kOptSavedRow0.x,
                kOptSavedRow0.y + i * kOptSaveRowPitch,
                kOptSavedRow0.w,
                kOptSavedRow0.h
            };

            const auto path = GetStrategicSaveSlotPath(m_level, slot);
            std::error_code ec;
            const bool exists = std::filesystem::exists(path, ec);
            OriginalDrawOptionsButton(image, font, loader, nativeUiPal, loadButton, spellcross_ui_locale::Tr("options.load", "Load"), exists);
            OriginalDrawOptionsButton(image, font, loader, nativeUiPal, saveButton, spellcross_ui_locale::Tr("options.save", "Save"), true);

            wxString slotText = spellcross_ui_locale::Tr("options.empty", "-= EMPTY =-");
            if (exists)
            {
                int money = 0, rank = 0, xp = 0;
                std::string ts;
                if (PeekStrategicSaveSummary(path, money, rank, xp, ts))
                {
                    // ISO local timestamp -> compact original-style caption.
                    // Example: 2026-09-29T21:48:10 -> 29092026 21:48
                    if (ts.size() >= 16 && ts[4] == '-' && ts[7] == '-')
                    {
                        slotText = wxString::FromUTF8(
                            (ts.substr(8,2) + ts.substr(5,2) + ts.substr(0,4) +
                             " " + ts.substr(11,5)).c_str());
                    }
                    else if (!ts.empty())
                        slotText = wxString::FromUTF8(ts);
                    else
                        slotText = spellcross_ui_locale::Tr("options.slot", "SLOT") + wxString::Format(L" %02d", slot);
                }
            }
            OriginalDrawSpellText(image, font, slotText, slotRow.x,
                OriginalCenteredTextY(font, slotRow.y, slotRow.h),
                exists ? green : dim, slotRow.w, true);
        }

        // Slider captions are centred in the exact 18 px header bands of the
        // three STROPT controls.  The +/- button chrome is already present in
        // OPTIONS.LZ; do not draw a second, shifted pair of glyphs on top.
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.gamma", "Gamma Correction"), kOptGammaTitle.x,
            OriginalCenteredTextY(font, kOptGammaTitle.y, kOptGammaTitle.h),
            green, kOptGammaTitle.w, true);
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.music", "Music Volume"), kOptMusicTitle.x,
            OriginalCenteredTextY(font, kOptMusicTitle.y, kOptMusicTitle.h),
            green, kOptMusicTitle.w, true);
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.sound", "Sound Volume"), kOptSoundTitle.x,
            OriginalCenteredTextY(font, kOptSoundTitle.y, kOptSoundTitle.h),
            green, kOptSoundTitle.w, true);

        // Game difficulty.  The DOS OPTIONS artwork contains a now-obsolete
        // tactical-resolution panel here.  Preserve its metal frame, repaint
        // only the green CRT interior, and use that native space for the
        // persistent difficulty selector requested by the restoration.
        OriginalFillRect(image, kOptDifficultyInner.x, kOptDifficultyInner.y,
            kOptDifficultyInner.w, kOptDifficultyInner.h, wxColour(4, 28, 4));
        for (int gx = kOptDifficultyInner.x + 1;
             gx < kOptDifficultyInner.x + kOptDifficultyInner.w; gx += 12)
            OriginalVLine(image, gx, kOptDifficultyInner.y + 1,
                kOptDifficultyInner.y + kOptDifficultyInner.h - 2, wxColour(16, 62, 16));
        for (int gy = kOptDifficultyInner.y + 1;
             gy < kOptDifficultyInner.y + kOptDifficultyInner.h; gy += 12)
            OriginalHLine(image, kOptDifficultyInner.x + 1,
                kOptDifficultyInner.x + kOptDifficultyInner.w - 2, gy, wxColour(16, 62, 16));

        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.difficulty", "Game Difficulty"), kOptDifficultyTitle.x,
            OriginalCenteredTextY(font, kOptDifficultyTitle.y, kOptDifficultyTitle.h),
            green, kOptDifficultyTitle.w, true);

        const int difficultyValue = m_main
            ? static_cast<int>(m_main->GetGameDifficulty())
            : static_cast<int>(SpellMap::GameDifficulty::NORMAL);
        const bool englishDifficulty = m_spellData && m_spellData->units && m_spellData->units->IsEnglish();
        if (!englishDifficulty)
        {
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.easy", "Easy"), kOptDifficultyEasy.x,
                OriginalCenteredTextY(font, kOptDifficultyEasy.y, kOptDifficultyEasy.h),
                difficultyValue == static_cast<int>(SpellMap::GameDifficulty::EASY) ? selected : green,
                kOptDifficultyEasy.w, true);
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.normal", "Normal"), kOptDifficultyNormal.x,
                OriginalCenteredTextY(font, kOptDifficultyNormal.y, kOptDifficultyNormal.h),
                difficultyValue == static_cast<int>(SpellMap::GameDifficulty::NORMAL) ? selected : green,
                kOptDifficultyNormal.w, true);
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.hard", "Hard"), kOptDifficultyHard.x,
                OriginalCenteredTextY(font, kOptDifficultyHard.y, kOptDifficultyHard.h),
                difficultyValue == static_cast<int>(SpellMap::GameDifficulty::HARD) ? selected : green,
                kOptDifficultyHard.w, true);
        }
        else
        {
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.normal", "Normal"), kOptDifficultyNormalEn.x,
                OriginalCenteredTextY(font, kOptDifficultyNormalEn.y, kOptDifficultyNormalEn.h),
                difficultyValue == static_cast<int>(SpellMap::GameDifficulty::NORMAL) ? selected : green,
                kOptDifficultyNormalEn.w, true);
            OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.hard", "Hard"), kOptDifficultyHardEn.x,
                OriginalCenteredTextY(font, kOptDifficultyHardEn.y, kOptDifficultyHardEn.h),
                difficultyValue == static_cast<int>(SpellMap::GameDifficulty::HARD) ? selected : green,
                kOptDifficultyHardEn.w, true);
        }

        // Quick Help live overlay inside STROPT.QH #2.  These sub-rectangles
        // are aligned to the original runtime overlay rather than offsetting
        // text from the parent rectangle by arbitrary constants.
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.quick_help", "Quick Help"), kOptQuickTitle.x,
            OriginalCenteredTextY(font, kOptQuickTitle.y, kOptQuickTitle.h),
            green, kOptQuickTitle.w, true);
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.on", "On"), kOptQuickOn.x,
            OriginalCenteredTextY(font, kOptQuickOn.y, kOptQuickOn.h),
            m_originalQuickHelp ? selected : green, kOptQuickOn.w, true);
        OriginalDrawSpellText(image, font, spellcross_ui_locale::Tr("options.off", "Off"), kOptQuickOff.x,
            OriginalCenteredTextY(font, kOptQuickOff.y, kOptQuickOff.h),
            !m_originalQuickHelp ? selected : green, kOptQuickOff.w, true);

        const int helpY = m_originalQuickHelp ? kOptQuickBracketOnY : kOptQuickBracketOffY;
        OriginalVLine(image, kOptQuickBracketLeft, kOptQuickBracketTop, helpY, green);
        OriginalVLine(image, kOptQuickBracketRight, kOptQuickBracketTop, helpY, green);
        OriginalHLine(image, kOptQuickBracketLeft, kOptQuickBracketLeft + 21, helpY, green);
        OriginalHLine(image, kOptQuickBracketRight - 21, kOptQuickBracketRight, helpY, green);
        OriginalSetPixel(image, kOptQuickBracketLeft + 20, helpY - 1, green);
        OriginalSetPixel(image, kOptQuickBracketLeft + 20, helpY + 1, green);
        OriginalSetPixel(image, kOptQuickBracketRight - 20, helpY - 1, green);
        OriginalSetPixel(image, kOptQuickBracketRight - 20, helpY + 1, green);

        // STROPT.QH #3 is the 113x41 active Exit region; the visible live
        // button inside it is the original 71x29 rectangle at 346,440.
        OriginalDrawOptionsButton(image, font, loader, nativeUiPal, kOptExitButton, spellcross_ui_locale::Tr("options.exit", "Exit"), true);

        OriginalDrawStrategicStatus(image, font, m_money, m_research, m_turn, strategic_english(m_spellData));
    }

    // Native end-turn animation, shared by every reconstructed strategic page.
    // ET_BTN0/1 are 41x36 (not 36x41): the original DOS UI reveals ET_BTN0
    // from left to right over the idle "Kolo NN" plate, then wipes it back out
    // when the pointer leaves.  This behavior was measured frame-by-frame from
    // the original game capture (2026-09-30_20h35_27.mp4).
    if (image.IsOk() && haveNativeUiPal && m_originalEndTurnReveal > 0)
    {
        wxImage et = OriginalLoadRawIndexed(loader, "ET_BTN0.LZ", 41, 36, nativeUiPal);
        if (et.IsOk())
        {
            const int reveal = std::clamp(m_originalEndTurnReveal, 0, 41);
            if (reveal >= 41)
            {
                OriginalBlitImage(image, et, 588, 432);
            }
            else if (reveal > 0)
            {
                wxImage partial = et.GetSubImage(wxRect(0, 0, reveal, 36));
                OriginalBlitImage(image, partial, 588, 432);
            }
        }
    }

    if (image.IsOk() && m_originalScrollbarValue)
    {
        const OriginalStrategicScrollbarGeometry g{kOriginalRightScrollbarX, 5, m_originalScrollbarHeight};
        OriginalDrawScrollbarThumb(image, g, *m_originalScrollbarValue,
            m_originalScrollbarMax, m_originalScrollbarVisible);
    }

    m_originalStrategicBitmap = image.IsOk() ? wxBitmap(image) : wxBitmap();
    if (!m_originalStrategicBitmap.IsOk())
        m_originalStrategicError = "Original UI: wxImage/wxBitmap creation failed after successful render.";
    else
        m_originalStrategicError.clear();

    // Dynamic map markers (timeouts, final territory, counter-attacks). Reuse the
    // already-tested game-state marker logic, but place it in original 640x480
    // map coordinates. CLK centroids are native 379x259 map coordinates.
    if (m_originalStrategicBitmap.IsOk() && m_gameModeEnabled &&
        m_originalStrategicScreen == OriginalStrategicScreen::Map)
    {
        wxMemoryDC markerDc(m_originalStrategicBitmap);
        for (const auto& t : m_level.territories)
        {
            if (t.id <= 0 || t.id >= static_cast<int>(m_visibleTerritory.size()) ||
                m_visibleTerritory[t.id] == 0)
                continue;

            auto it = m_territoryCentroids.find(t.id);
            if (it == m_territoryCentroids.end())
                continue;

            DrawTerritoryMarker(markerDc, t.id,
                StrategicOriginalRenderer::kMapX + it->second.x,
                StrategicOriginalRenderer::kMapY + it->second.y, 1.0);
        }
        markerDc.SelectObject(wxNullBitmap);
    }

    // Overlay the original strategic navigation glyphs. These are real VM_*.ICO
    // resources; desaturation compensates for the editor's legacy strategy-pal
    // loader and matches the grey DOS toolbar more closely.
    if (m_originalStrategicBitmap.IsOk())
    {
        wxMemoryDC dc(m_originalStrategicBitmap);
        const std::array<wxString, 9> icons = {
            "strategic_map", "hierarchy", "units", "buy_sell", "research",
            "info", "resources", "statistics", "options"
        };
        for (size_t i = 0; i < icons.size(); ++i)
        {
            // STRBAR.QH: native plate is exactly 37x24 at x=590 and a 31px
            // vertical pitch.  BMPAN__N/A are the real normal/hover states.
            const int slotX = 590;
            const int slotY = 131 + static_cast<int>(i) * kOriginalToolbarPitch;
            if (haveNativeUiPal)
            {
                const char* plateName = (m_originalToolbarHoverSlot == static_cast<int>(i))
                    ? "BMPAN__A.BTN" : "BMPAN__N.BTN";
                wxImage plateImage = OriginalLoadIcoLike(loader, plateName, nativeUiPal);
                if (plateImage.IsOk())
                    dc.DrawBitmap(wxBitmap(plateImage), slotX, slotY, true);
            }

            wxBitmap icon = LoadMenuIcon(m_spellData, icons[i]);
            if (!icon.IsOk())
                continue;
            const int x = slotX + (37 - icon.GetWidth()) / 2;
            const int y = slotY + (24 - icon.GetHeight()) / 2;
            dc.DrawBitmap(icon, x, y, true);
        }

        // Exact active-screen wedge measured from the native 640x480 DOS
        // screenshots: x=591..596 and y=132 + slot*31 .. +5.  The old
        // x=581 marker visibly leaked ten pixels into the screen content.
        const int activeSlot = static_cast<int>(m_originalStrategicScreen);
        if (activeSlot >= 0 && activeSlot < 9)
        {
            const int y = kOriginalToolbarY0 + activeSlot * kOriginalToolbarPitch;
            wxPoint tri[3] = { wxPoint(591, y), wxPoint(597, y), wxPoint(591, y + 6) };
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(wxColour(245, 24, 16)));
            dc.DrawPolygon(3, tri);
        }
        dc.SelectObject(wxNullBitmap);
    }

    m_originalStrategicDirty = false;
    m_originalStrategicPanel->SetToolTip(m_originalStrategicError);
    m_originalStrategicPanel->Refresh();
}

void StrategicLevelFrame::OnOriginalStrategicPaint(wxPaintEvent&)
{
    if (!m_originalStrategicPanel)
        return;

    if (m_originalStrategicDirty || !m_originalStrategicBitmap.IsOk())
        RefreshOriginalStrategicView();

    wxAutoBufferedPaintDC dc(m_originalStrategicPanel);
    dc.SetBackground(*wxBLACK_BRUSH);
    dc.Clear();
    m_originalStrategicDrawRect = wxRect();

    if (!m_originalStrategicBitmap.IsOk())
    {
        dc.SetTextForeground(*wxLIGHT_GREY);
        dc.DrawText("Original strategic renderer could not build this screen.", 12, 12);
        if (!m_originalStrategicError.empty())
        {
            dc.SetTextForeground(wxColour(255, 180, 90));
            dc.DrawText(m_originalStrategicError, 12, 34);
        }
        dc.SetTextForeground(wxColour(150, 150, 150));
        dc.DrawText("The Current UI remains available from Strategic UI -> Current UI.", 12, 58);
        return;
    }

    const wxSize client = m_originalStrategicPanel->GetClientSize();
    if (client.x <= 0 || client.y <= 0)
        return;

    // Prefer exact integer scaling (e.g. 1280x960 == 2x) so the DOS pixels
    // remain crisp. Fractional scaling is used only when the window is smaller.
    double scale = std::min(
        static_cast<double>(client.x) / StrategicOriginalRenderer::kScreenW,
        static_cast<double>(client.y) / StrategicOriginalRenderer::kScreenH);
    if (scale >= 1.0)
    {
        // Keep pixel-art nearest scaling while allowing 125% presentation
        // throughout the game, including the strategic and main-menu screens.
        const double integerBase = std::max(1.0, std::floor(scale));
        scale = std::min(scale, integerBase *
            (spellcross_display::Current().scale_percent / 100.0));
    }

    const int drawW = std::max(1, static_cast<int>(std::lround(StrategicOriginalRenderer::kScreenW * scale)));
    const int drawH = std::max(1, static_cast<int>(std::lround(StrategicOriginalRenderer::kScreenH * scale)));
    const int drawX = (client.x - drawW) / 2;
    const int drawY = (client.y - drawH) / 2;
    m_originalStrategicDrawRect = wxRect(drawX, drawY, drawW, drawH);

    // All nine original strategic pages share the same exterior artwork.
    // The native screen rectangle and hit testing remain unchanged.
    m_strategicCableExtension.Draw(dc, client, m_originalStrategicDrawRect,
        m_originalStrategicBitmap);

    wxBitmap drawBmp = spellcross_display::AdjustBitmap(m_originalStrategicBitmap);
    if (drawW != StrategicOriginalRenderer::kScreenW || drawH != StrategicOriginalRenderer::kScreenH)
        drawBmp = wxBitmap(drawBmp.ConvertToImage().Scale(
            drawW, drawH, spellcross_display::ResizeQuality()));

    if (drawBmp.IsOk())
        dc.DrawBitmap(drawBmp, drawX, drawY, false);
}

