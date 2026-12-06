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
#include "level_internal.h"
#include "../../spellcross.h"
#include "../../strategic_original_renderer.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <wx/bitmap.h>
#include <wx/image.h>

namespace spellcross_original_ui_detail
{
    // Restored strategic-map logical layout (original 640x480 screen coordinates).
    inline constexpr int kOriginalListX = 418;
    inline constexpr int kOriginalListY = 8;
    inline constexpr int kOriginalListW = 135;
    inline constexpr int kOriginalListH = 420;

    // Native SB_BG* scrollbars begin at x=553 in the original 640x480 framebuffer.
    inline constexpr int kOriginalRightScrollbarX = 553;
    inline constexpr int kOriginalUnitRowsY = 83;
    inline constexpr int kOriginalUnitRowH = 14;
    inline constexpr int kOriginalVisibleRows = 24;
    // STRMAP.QH native hit rectangles. The BIGMB sprites themselves start one
    // pixel left and two pixels above those active rectangles (measured against
    // the original 640x480 frame).
    inline constexpr int kOriginalAttackX = 422;
    inline constexpr int kOriginalCancelX = 497;
    inline constexpr int kOriginalAttackY = 441;
    inline constexpr int kOriginalButtonW = 70;
    inline constexpr int kOriginalButtonH = 27;
    inline constexpr int kOriginalAttackDrawX = 421;
    inline constexpr int kOriginalCancelDrawX = 496;
    inline constexpr int kOriginalAttackDrawY = 439;

    // Exact DOS strategic-toolbar geometry.  The buttons have a 31 px pitch;
    // the active red wedge lives *inside* the toolbar at x=591, not on the
    // boundary between the main screen and the toolbar.
    inline constexpr int kOriginalToolbarX0 = 580;
    inline constexpr int kOriginalToolbarX1 = 640;
    inline constexpr int kOriginalToolbarY0 = 132;
    inline constexpr int kOriginalToolbarPitch = 31;
    inline constexpr int kOriginalToolbarCount = 9;

    // Territory id 0 is reserved for global resources settings (meta).
    // Keep this declaration near the other translation-unit constants because
    // the Original UI renderer uses it before the Resources-page functions.

    // Clean wx strategic UI: presentation-only geometry.  The reconstructed
    // Original UI uses a completely separate render/input path and does not
    // consume these values.

    // Exact strategy OPTIONS rectangles from source/spellcross_ui_coordinate_catalog
    // (COMMON.FS/STROPT.QH), native 640x480 top-left coordinate space.
    struct OriginalUiRect { int x, y, w, h; };
    inline constexpr OriginalUiRect kOptResolution    {234, 339, 166,  76};
    inline constexpr OriginalUiRect kOptQuickHelp     {434, 336,  74,  77};
    inline constexpr OriginalUiRect kOptExit          {327, 435, 113,  41};
    inline constexpr OriginalUiRect kOptSavedPositions{115,  25, 355, 277};
    inline constexpr OriginalUiRect kOptLoadColumn    { 20,  22,  75, 280};
    inline constexpr OriginalUiRect kOptSaveColumn    {490,  22,  75, 280};
    inline constexpr OriginalUiRect kOptGamma         { 28, 333, 178,  41};
    inline constexpr OriginalUiRect kOptMusic         { 28, 380, 178,  41};
    inline constexpr OriginalUiRect kOptSound         { 28, 425, 178,  41};

    // OPTIONS.LZ live-overlay geometry.  STROPT.QH gives the authoritative
    // parent hit regions above; these inner rectangles follow the actual
    // repeated wells/controls in the original OPTIONS artwork/runtime frame.
    // Keeping them explicit prevents any more ad-hoc +4/+9/+12 placement.
    inline constexpr int kOptSaveSlotCount = 9;
    inline constexpr int kOptSaveRowPitch = 31;
    inline constexpr int kOptSaveButtonH = 28;               // y=22..49, then +31
    inline constexpr OriginalUiRect kOptSavedRow0 {115, 27, 355, 18};

    inline constexpr OriginalUiRect kOptGammaTitle { 28, 333, 178, 18};
    inline constexpr OriginalUiRect kOptMusicTitle { 28, 380, 178, 18};
    inline constexpr OriginalUiRect kOptSoundTitle { 28, 425, 178, 18};
    inline constexpr OriginalUiRect kOptGammaTrack { 28, 351, 178, 23};
    inline constexpr OriginalUiRect kOptMusicTrack { 28, 398, 178, 23};
    inline constexpr OriginalUiRect kOptSoundTrack { 28, 443, 178, 23};
    inline constexpr int kOptSliderTrackX = 47;
    inline constexpr int kOptSliderTrackW = 140;              // x=47..186
    inline constexpr int kOptSliderThumbW = 10;

    // The original tactical-resolution selector is not meaningful in the remake.
    // Reuse that native framed panel for the user-requested persistent game
    // difficulty selector instead of hiding the setting in the wx menubar.
    inline constexpr OriginalUiRect kOptDifficultyInner {241, 345, 152, 62};
    inline constexpr OriginalUiRect kOptDifficultyTitle {241, 348, 152, 18};
    inline constexpr OriginalUiRect kOptDifficultyEasy  {244, 377, 42, 18};
    inline constexpr OriginalUiRect kOptDifficultyNormal{286, 377, 64, 18};
    inline constexpr OriginalUiRect kOptDifficultyHard  {350, 377, 40, 18};
    inline constexpr OriginalUiRect kOptDifficultyNormalEn{258, 377, 70, 18};
    inline constexpr OriginalUiRect kOptDifficultyHardEn  {330, 377, 54, 18};

    inline constexpr OriginalUiRect kOptQuickTitle {434, 339, 74, 18};
    inline constexpr OriginalUiRect kOptQuickOn    {434, 357, 74, 18};
    inline constexpr OriginalUiRect kOptQuickOff   {434, 375, 74, 18};
    inline constexpr int kOptQuickBracketLeft = 436;
    inline constexpr int kOptQuickBracketRight = 505;
    inline constexpr int kOptQuickBracketTop = 354;
    inline constexpr int kOptQuickBracketOnY = 367;
    inline constexpr int kOptQuickBracketOffY = 385;

    inline constexpr OriginalUiRect kOptExitButton {346, 440, 71, 29};

    using OriginalUiPalette = std::array<std::array<std::uint8_t, 3>, 256>;

    inline constexpr int kOriginalHierarchyVisibleRows = 31;

    struct OriginalHierarchyHitSlot
    {
        wxRect rect;
        std::string id;
        bool commander = false;
    };

    struct OriginalStrategicScrollbarGeometry
    {
        int x = kOriginalRightScrollbarX;
        int y = 6;
        int h = 426;
        static constexpr int width = 22;
        static constexpr int buttonH = 28;

        int trackY() const { return y + buttonH; }
        int trackH() const { return std::max(1, h - buttonH * 2); }
        int downY() const { return y + h - buttonH; }

        bool HitUp(int px, int py) const
        {
            return px >= x && px < x + width && py >= y && py < y + buttonH;
        }
        bool HitDown(int px, int py) const
        {
            return px >= x && px < x + width && py >= downY() && py < y + h;
        }
    };

    struct OriginalStrategicTextColours
    {
        // State palette matched to the original DOS strategic UI. Right-side
        // menu/list text is bright white, headings are yellow, active/owned
        // entries are vivid green, selected entries are red and unavailable
        // entries are dim grey.  Resource values (money/research/turn) use
        // their own neutral grey, while the end-turn plate remains white.
        wxColour usable{218, 222, 211};
        wxColour selected{243, 44, 44};
        wxColour category{255, 247, 4};
        wxColour active{4, 219, 4};
        wxColour blocked{150, 150, 150};
        wxColour statusValue{150, 150, 150};
    };

    bool OriginalBuildUiPalette(const StrategicOriginalRenderer::AssetLoader& load,
        OriginalUiPalette& pal);

    bool OriginalBuildUnitsPalette(const StrategicOriginalRenderer::AssetLoader& load,
        OriginalUiPalette& pal);

    bool OriginalBuildHierarchyPalette(const StrategicOriginalRenderer::AssetLoader& load,
        OriginalUiPalette& pal);

    wxImage OriginalDecodeIcoLike(const std::vector<std::uint8_t>& bytes,
        const OriginalUiPalette& pal);

    bool OriginalBlitImage(wxImage& dst, const wxImage& src, int dx, int dy);

    wxImage OriginalLoadIcoLike(const StrategicOriginalRenderer::AssetLoader& load,
        const std::string& name, const OriginalUiPalette& pal);

    void OriginalDrawUnitIndicators(wxImage& image,
        const StrategicOriginalRenderer::AssetLoader& load, const OriginalUiPalette& pal,
        int cellX, int cellY, int health, const char* statusAsset, bool hierarchy);

    wxImage OriginalLoadRawIndexed(const StrategicOriginalRenderer::AssetLoader& load,
        const std::string& name, int w, int h, const OriginalUiPalette& pal);

    wxImage OriginalLoadRawIndexedTransparentZero(
        const StrategicOriginalRenderer::AssetLoader& load,
        const std::string& name, int w, int h, const OriginalUiPalette& pal);

    std::vector<OriginalHierarchyHitSlot> OriginalHierarchySlotsForPage(int brigadeIndex);

    void OriginalSetPixel(wxImage& image, int x, int y, const wxColour& color);

    void OriginalFillRect(wxImage& image, int x, int y, int w, int h, const wxColour& color);

    void OriginalHLine(wxImage& image, int x0, int x1, int y, const wxColour& color);

    void OriginalVLine(wxImage& image, int x, int y0, int y1, const wxColour& color);

    int OriginalCenteredTextY(SpellFont* font, int y, int h);

    wxRect OriginalScrollbarThumb(const OriginalStrategicScrollbarGeometry& g,
        int position, int maxScroll, int visibleRows);

    void OriginalDrawScrollbarThumb(wxImage& image,
        const OriginalStrategicScrollbarGeometry& g, int position, int maxScroll, int visibleRows);

    int OriginalScrollbarArrowDelta(const OriginalStrategicScrollbarGeometry& g, int px, int py);

    int OriginalTextWidth(SpellFont* font, const wxString& text);

    void OriginalDrawSpellText(wxImage& image, SpellFont* font, const wxString& text,
        int x, int y, const wxColour& fg, int boxWidth = 0, bool centered = false,
        SpellFont::FontAlign align = SpellFont::LEFT);

    void OriginalDrawSpellTextClipped(wxImage& image, SpellFont* font, const wxString& text,
        int x, int y, const wxColour& fg, const wxRect& clipRect,
        int boxWidth = 0, bool centered = false,
        SpellFont::FontAlign align = SpellFont::LEFT);

    int OriginalStrategicListVisibleRows(SpellFont* font, const wxRect& viewport,
        int firstTextY, int rowH);

    wxString OriginalCleanBriefing(wxString text);

    std::vector<wxString> OriginalWrapText(SpellFont* font, const wxString& text, int maxWidth, int maxLines);

    const OriginalStrategicTextColours& OriginalStrategicTextPalette();

    void OriginalDrawStrategicStatus(wxImage& image, SpellFont* font,
        int money, int research, int turn, bool english);

    void OriginalDrawActionButton(wxImage& image, SpellFont* font,
        const StrategicOriginalRenderer::AssetLoader& load, const OriginalUiPalette& pal,
        int x, int y, const wxString& label, bool enabled, bool hovered = false);

    void OriginalDrawOptionsButton(wxImage& image, SpellFont* font,
        const StrategicOriginalRenderer::AssetLoader& load, const OriginalUiPalette& pal,
        const OriginalUiRect& r, const wxString& label, bool enabled);

    bool OriginalDrawUnitPortrait(wxImage& image, SpellGraphicItem* glyph,
        int boxX = 505, int boxY = 296, int boxW = 60, int boxH = 60);

    wxBitmap OriginalDesaturateBitmap(const wxBitmap& source);
}
