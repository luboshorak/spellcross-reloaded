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

#pragma once
#include <string>
#include <filesystem>
#include <cstddef>
#include <vector>
#include <set>
struct LevelData;
#include <wx/colour.h>
#include <wx/gdicmn.h>
#include <wx/string.h>
class wxBitmap;
class wxPanel;
class wxWindow;
class wxButton;
class wxFont;
class SpellData;
class wxListCtrl;
class wxTextDropTarget;
class StrategicLevelFrame;

namespace spellcross_level_detail
{
    inline constexpr int kStrategicScreenH = 480;
    inline constexpr int kStrategicScreenW = 575;
    inline constexpr int kCleanUiGap = 7;
    inline constexpr int kCleanSidebarWidth = 204;
    inline constexpr int kMapChromeW = 412;
    inline constexpr int kMapChromeH = 299;
    // Geometry of the map frame inside the original 575x480 VMM_FULL screen.
    inline constexpr int kMapViewportX = 17;
    inline constexpr int kMapViewportY = 19;
    inline constexpr int kMapViewportW = 379;
    inline constexpr int kMapViewportH = 259;
    inline constexpr int kCleanButtonHeight = 38;
    inline constexpr int kCleanUiMargin = 10;
    inline constexpr int kResourcesMetaTerritoryId = 0;
    bool BindStrategicScreenSlice(wxPanel* panel, SpellData* spellData,
        const char* resourceName, const wxRect& sourceRect);
    wxButton* CreateStrategicButton(wxWindow* parent, int id, const wxString& text,
        const wxFont& font, const wxColour& textColor, const wxColour& background,
        const wxSize& minSize = wxDefaultSize);
    wxString RetailOriginalText(const SpellData* data, const char* group,
        std::size_t index, const wxString& fallback);
    std::filesystem::path BundledDataDir();
    bool ParseJsonStringField(const std::string& obj, const char* key, std::string& outValue);
    std::string trim(std::string s);
    std::string to_upper(std::string s);
    std::string to_lower(std::string s);
    bool strategic_english(const SpellData* data);
    std::set<int> GetCumulativeResearchFlags(const std::filesystem::path& currentLevelPath);
    wxBitmap LoadMenuIcon(SpellData* spellData, const wxString& name, const wxSize& targetSize = wxDefaultSize);
    std::vector<int> ChooseStartTerritories_NoBriefing(const LevelData& level, const SpellData* spellData = nullptr);
    std::filesystem::path GetStrategicSaveSlotPath(const LevelData& level, int slot);
    bool PeekStrategicSaveSummary(const std::filesystem::path& path, int& outMoney, int& outRank, int& outExp, std::string& outTs);
    std::filesystem::path GetStrategicStatePath(const LevelData& level);
    std::filesystem::path FindPreviousLevelSavePath(const LevelData& currentLevel);
    wxString LocalizedOriginalRankAbbrev(const SpellData* data, int rank);
    wxTextDropTarget* MakeHierarchyPoolDropTarget(StrategicLevelFrame* owner, std::string type);
    void BindListGridOverlay(wxListCtrl* list, const wxColour& gridColor = wxColour(0x40, 0x60, 0x38));
    std::filesystem::path GetStableBaseDir();
    int StrategicLevelNumberFromPath(const std::string& sourcePath);
    bool ParseJsonIntField(const std::string& obj, const char* key, int& outValue);
}
