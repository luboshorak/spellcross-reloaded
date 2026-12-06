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


#include "level_original_ui_internal.h"
#include "../../other.h"
#include "../../strategic_hierarchy_layout.h"
#include <cmath>
#include <cstring>

namespace spellcross_original_ui_detail
{
    // Build the palette used by the common strategic chrome/buttons.  The DOS
    // game combines three palette banks: shared UI colours (0..127), STRATEGY
    // as a fallback, and BIG_MAP stone/button colours (192..255).
    bool OriginalBuildUiPalette(const StrategicOriginalRenderer::AssetLoader& load,
        OriginalUiPalette& pal)
    {
        std::vector<std::uint8_t> strategy, shared, bigMap;
        if (!load || !load("STRATEGY.PAL", strategy) || strategy.size() < 256u * 3u)
            return false;
        if (!load("_SHARED1.PAL", shared) || shared.size() < 128u * 3u)
            return false;
        if (!load("BIG_MAP.PAL", bigMap) || bigMap.size() < 64u * 3u)
            return false;

        for (int i = 0; i < 256; ++i)
            pal[static_cast<size_t>(i)] = {
                strategy[static_cast<size_t>(i) * 3u + 0u],
                strategy[static_cast<size_t>(i) * 3u + 1u],
                strategy[static_cast<size_t>(i) * 3u + 2u]
            };
        for (int i = 0; i < 128; ++i)
            pal[static_cast<size_t>(i)] = {
                shared[static_cast<size_t>(i) * 3u + 0u],
                shared[static_cast<size_t>(i) * 3u + 1u],
                shared[static_cast<size_t>(i) * 3u + 2u]
            };
        for (int i = 0; i < 64; ++i)
            pal[static_cast<size_t>(192 + i)] = {
                bigMap[static_cast<size_t>(i) * 3u + 0u],
                bigMap[static_cast<size_t>(i) * 3u + 1u],
                bigMap[static_cast<size_t>(i) * 3u + 2u]
            };
        return true;
    }

    bool OriginalBuildUnitsPalette(const StrategicOriginalRenderer::AssetLoader& load,
        OriginalUiPalette& pal)
    {
        std::vector<std::uint8_t> shared, units, bigMap;
        if (!load || !load("_SHARED1.PAL", shared) || shared.size() < 128u * 3u)
            return false;
        if (!load("_UNITS.PAL", units) || units.size() < 64u * 3u)
            return false;
        if (!load("BIG_MAP.PAL", bigMap) || bigMap.size() < 64u * 3u)
            return false;

        for (int i = 0; i < 128; ++i)
            pal[(size_t)i] = { shared[(size_t)i*3u], shared[(size_t)i*3u+1u], shared[(size_t)i*3u+2u] };
        for (int i = 0; i < 64; ++i)
            pal[(size_t)(128+i)] = { units[(size_t)i*3u], units[(size_t)i*3u+1u], units[(size_t)i*3u+2u] };
        for (int i = 0; i < 64; ++i)
            pal[(size_t)(192+i)] = { bigMap[(size_t)i*3u], bigMap[(size_t)i*3u+1u], bigMap[(size_t)i*3u+2u] };
        return true;
    }

    bool OriginalBuildHierarchyPalette(const StrategicOriginalRenderer::AssetLoader& load,
        OriginalUiPalette& pal)
    {
        std::vector<std::uint8_t> shared, hierarchy, bigMap;
        if (!load || !load("_SHARED1.PAL", shared) || shared.size() < 128u * 3u)
            return false;
        if (!load("_HIERAR.PAL", hierarchy) || hierarchy.size() < 64u * 3u)
            return false;
        if (!load("BIG_MAP.PAL", bigMap) || bigMap.size() < 64u * 3u)
            return false;
        for (int i = 0; i < 128; ++i)
            pal[(size_t)i] = { shared[(size_t)i*3u], shared[(size_t)i*3u+1u], shared[(size_t)i*3u+2u] };
        for (int i = 0; i < 64; ++i)
            pal[(size_t)(128+i)] = { hierarchy[(size_t)i*3u], hierarchy[(size_t)i*3u+1u], hierarchy[(size_t)i*3u+2u] };
        for (int i = 0; i < 64; ++i)
            pal[(size_t)(192+i)] = { bigMap[(size_t)i*3u], bigMap[(size_t)i*3u+1u], bigMap[(size_t)i*3u+2u] };
        return true;
    }

    // Decode Spellcross ICO/BTN sparse scanlines into an RGBA wxImage.  Pixels
    // not present in the sparse stream remain transparent; an encoded colour 0
    // is the game's alternate solid black (palette entry 254), just like
    // SpellGraphics::AddICO().
    wxImage OriginalDecodeIcoLike(const std::vector<std::uint8_t>& bytes,
        const OriginalUiPalette& pal)
    {
        if (bytes.size() < 7)
            return wxImage();

        const int xOfs = static_cast<int>(bytes[2] | (static_cast<unsigned>(bytes[3]) << 8));
        const int w = static_cast<int>(bytes[4] | (static_cast<unsigned>(bytes[5]) << 8));
        const int h = static_cast<int>(bytes[6]);
        if (w <= 0 || h <= 0)
            return wxImage();

        wxImage image(w, h, true);
        if (!image.IsOk() || !image.GetData())
            return wxImage();
        image.InitAlpha();
        std::memset(image.GetData(), 0, static_cast<size_t>(w) * h * 3u);
        std::memset(image.GetAlpha(), 0, static_cast<size_t>(w) * h);

        size_t pos = 7;
        for (int y = 0; y < h; ++y)
        {
            int lineX = -xOfs;
            while (pos < bytes.size() && bytes[pos] != 0xFF)
            {
                if (pos + 2 > bytes.size())
                    return wxImage();
                lineX += bytes[pos++];
                const int count = bytes[pos++];
                if (pos + static_cast<size_t>(count) > bytes.size())
                    return wxImage();
                for (int i = 0; i < count; ++i)
                {
                    const int x = lineX + i;
                    if (x < 0 || x >= w)
                        continue;
                    const std::uint8_t raw = bytes[pos + static_cast<size_t>(i)];
                    const std::uint8_t idx = raw == 0 ? 254 : raw;
                    const auto& c = pal[idx];
                    image.SetRGB(x, y, c[0], c[1], c[2]);
                    image.SetAlpha(x, y, 255);
                }
                pos += static_cast<size_t>(count);
                lineX += count;
            }
            if (pos >= bytes.size())
                return wxImage();
            ++pos; // 0xFF end-of-line
        }
        return image;
    }

    bool OriginalBlitImage(wxImage& dst, const wxImage& src, int dx, int dy)
    {
        if (!dst.IsOk() || !src.IsOk() || !dst.GetData() || !src.GetData())
            return false;

        unsigned char* dd = dst.GetData();
        const unsigned char* sd = src.GetData();
        const unsigned char* sa = src.HasAlpha() ? src.GetAlpha() : nullptr;
        const int dw = dst.GetWidth(), dh = dst.GetHeight();
        const int sw = src.GetWidth(), sh = src.GetHeight();
        for (int y = 0; y < sh; ++y)
        {
            const int yy = dy + y;
            if (yy < 0 || yy >= dh) continue;
            for (int x = 0; x < sw; ++x)
            {
                const int xx = dx + x;
                if (xx < 0 || xx >= dw) continue;
                const size_t sp = static_cast<size_t>(y) * sw + x;
                if (sa && sa[sp] == 0) continue;
                const size_t si = sp * 3u;
                const size_t di = (static_cast<size_t>(yy) * dw + xx) * 3u;
                dd[di + 0] = sd[si + 0];
                dd[di + 1] = sd[si + 1];
                dd[di + 2] = sd[si + 2];
            }
        }
        return true;
    }

    wxImage OriginalLoadIcoLike(const StrategicOriginalRenderer::AssetLoader& load,
        const std::string& name, const OriginalUiPalette& pal)
    {
        std::vector<std::uint8_t> bytes;
        if (!load || !load(name, bytes))
            return wxImage();
        return OriginalDecodeIcoLike(bytes, pal);
    }

    // Retail CZ LE 0x34AFF/0x3A7A3/0x421B3: strength is a 27x3 palette-122
    // rectangle at cell+(26,-1) (hierarchy) or cell+(22,-1) (units/buy).
    // It is a native drawing primitive, not a missing bitmap. Status symbols
    // are the four real UF_*.ICO sparse images, including their native offsets.
    void OriginalDrawUnitIndicators(wxImage& image,
        const StrategicOriginalRenderer::AssetLoader& load, const OriginalUiPalette& pal,
        int cellX, int cellY, int health, const char* statusAsset, bool hierarchy)
    {
        const int width = 27 * std::clamp(health, 0, 100) / 100;
        const int barX = cellX + (hierarchy ? 26 : 22);
        const auto& colour = pal[122];
        for (int y = cellY - 1; y < cellY + 2; ++y)
            for (int x = barX; x < barX + width; ++x)
                if (x >= 0 && y >= 0 && x < image.GetWidth() && y < image.GetHeight())
                {
                    auto* pixel = image.GetData() + (static_cast<size_t>(y) * image.GetWidth() + x) * 3u;
                    pixel[0] = colour[0]; pixel[1] = colour[1]; pixel[2] = colour[2];
                }
        if (!statusAsset) return;
        std::vector<std::uint8_t> bytes;
        if (!load || !load(statusAsset, bytes) || bytes.size() < 7) return;
        const wxImage icon = OriginalDecodeIcoLike(bytes, pal);
        if (!icon.IsOk()) return;
        const int xOfs = bytes[2] | (static_cast<unsigned>(bytes[3]) << 8);
        const int yOfs = static_cast<int16_t>(bytes[0] | (static_cast<unsigned>(bytes[1]) << 8));
        OriginalBlitImage(image, icon, cellX + 1 + xOfs, cellY + 1 + yOfs);
    }

    wxImage OriginalLoadRawIndexed(const StrategicOriginalRenderer::AssetLoader& load,
        const std::string& name, int w, int h, const OriginalUiPalette& pal)
    {
        std::vector<std::uint8_t> bytes;
        if (!load || !load(name, bytes))
            return wxImage();
        const size_t expected = static_cast<size_t>(w) * h;
        if (bytes.size() < expected && !bytes.empty())
        {
            LZWexpand delz(static_cast<int>(std::max<size_t>(expected + 64u, 4096u)));
            auto& decoded = delz.Decode(bytes.data(), bytes.data() + bytes.size());
            if (!decoded.empty())
                bytes.assign(decoded.begin(), decoded.end());
        }
        if (bytes.size() < expected)
            return wxImage();

        wxImage image(w, h, true);
        if (!image.IsOk() || !image.GetData())
            return wxImage();
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const auto& c = pal[bytes[static_cast<size_t>(y) * w + x]];
                image.SetRGB(x, y, c[0], c[1], c[2]);
            }
        }
        return image;
    }

    wxImage OriginalLoadRawIndexedTransparentZero(
        const StrategicOriginalRenderer::AssetLoader& load,
        const std::string& name, int w, int h, const OriginalUiPalette& pal)
    {
        std::vector<std::uint8_t> bytes;
        if (!load || !load(name, bytes))
            return wxImage();
        const size_t expected = static_cast<size_t>(w) * h;
        if (bytes.size() < expected && !bytes.empty())
        {
            LZWexpand delz(static_cast<int>(std::max<size_t>(expected + 64u, 4096u)));
            auto& decoded = delz.Decode(bytes.data(), bytes.data() + bytes.size());
            if (!decoded.empty())
                bytes.assign(decoded.begin(), decoded.end());
        }
        if (bytes.size() < expected)
            return wxImage();

        wxImage image(w, h, true);
        if (!image.IsOk() || !image.GetData())
            return wxImage();
        image.InitAlpha();
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const size_t q = static_cast<size_t>(y) * w + x;
                const std::uint8_t idx = bytes[q];
                if (idx == 0)
                {
                    image.SetRGB(x, y, 0, 0, 0);
                    image.SetAlpha(x, y, 0);
                }
                else
                {
                    const auto& c = pal[idx];
                    image.SetRGB(x, y, c[0], c[1], c[2]);
                    image.SetAlpha(x, y, 255);
                }
            }
        }
        return image;
    }

    std::vector<OriginalHierarchyHitSlot> OriginalHierarchySlotsForPage(int brigadeIndex)
    {
        brigadeIndex = std::clamp(brigadeIndex, 1, 2);
        const auto page = spellcross_strategy::HierarchyPage(brigadeIndex);
        constexpr int xUnits = 12;
        constexpr int xBattCmd = 165;
        constexpr int xRegCmd = 217;
        constexpr int xBrig = 261;
        constexpr int unitW = 146;
        constexpr int cmdW = 132;
        constexpr int brigW = 132;
        constexpr int slotH = 16;
        constexpr int gapY = 7;
        constexpr int pairGap = 1;
        constexpr int regTopY = 25;
        constexpr int regBlockH = 208;
        constexpr int regCmdOffY = 76;
        constexpr int battalionPairGapY = 104;
        constexpr int brigadeY = 207;

        std::vector<OriginalHierarchyHitSlot> out;
        out.reserve(4 * 6 + 2 * 2 + 2);
        const int battalionBase = page.first_battalion - 1;
        auto battalionTopY = [=](int local)
        {
            const int regLocal = local / 2;
            const int inReg = local % 2;
            return regTopY + regLocal * regBlockH + inReg * battalionPairGapY;
        };
        for (int bLocal = 0; bLocal < 4; ++bLocal)
        {
            const int b = battalionBase + bLocal + 1;
            const int y0 = battalionTopY(bLocal);
            for (int u = 0; u < 4; ++u)
            {
                out.push_back({wxRect(xUnits, y0 + u * (slotH + gapY), unitW, slotH),
                    "battalion_" + std::to_string(b) + "_unit_" + std::to_string(u + 1), false});
            }
            const int yc = y0 + 26;
            out.push_back({wxRect(xBattCmd, yc, cmdW, slotH),
                "battalion_" + std::to_string(b) + "_commander", true});
            out.push_back({wxRect(xBattCmd, yc + slotH + pairGap, cmdW, slotH),
                "battalion_" + std::to_string(b) + "_commander_unit", false});
        }
        for (int rLocal = 0; rLocal < 2; ++rLocal)
        {
            const int r = page.first_regiment + rLocal;
            const int y = regTopY + rLocal * regBlockH + regCmdOffY;
            out.push_back({wxRect(xRegCmd, y, cmdW, slotH),
                "regiment_" + std::to_string(r) + "_commander", true});
            out.push_back({wxRect(xRegCmd, y + slotH + pairGap, cmdW, slotH),
                "regiment_" + std::to_string(r) + "_unit", false});
        }
        out.push_back({wxRect(xBrig, brigadeY, brigW, slotH),
            "brigade_" + std::to_string(page.brigade) + "_commander", true});
        out.push_back({wxRect(xBrig, brigadeY + slotH + pairGap, brigW, slotH),
            "brigade_" + std::to_string(page.brigade) + "_unit", false});
        return out;
    }

    void OriginalSetPixel(wxImage& image, int x, int y, const wxColour& color)
    {
        if (!image.IsOk() || x < 0 || y < 0 || x >= image.GetWidth() || y >= image.GetHeight())
            return;
        unsigned char* data = image.GetData();
        if (!data)
            return;
        const size_t q = (static_cast<size_t>(y) * image.GetWidth() + x) * 3u;
        data[q + 0] = color.Red();
        data[q + 1] = color.Green();
        data[q + 2] = color.Blue();
    }

    void OriginalFillRect(wxImage& image, int x, int y, int w, int h, const wxColour& color)
    {
        if (!image.IsOk() || w <= 0 || h <= 0)
            return;
        const int x0 = std::max(0, x);
        const int y0 = std::max(0, y);
        const int x1 = std::min(image.GetWidth(), x + w);
        const int y1 = std::min(image.GetHeight(), y + h);
        unsigned char* data = image.GetData();
        if (!data)
            return;
        for (int yy = y0; yy < y1; ++yy)
        {
            for (int xx = x0; xx < x1; ++xx)
            {
                const size_t q = (static_cast<size_t>(yy) * image.GetWidth() + xx) * 3u;
                data[q + 0] = color.Red();
                data[q + 1] = color.Green();
                data[q + 2] = color.Blue();
            }
        }
    }

    void OriginalHLine(wxImage& image, int x0, int x1, int y, const wxColour& color)
    {
        if (x1 < x0) std::swap(x0, x1);
        for (int x = x0; x <= x1; ++x)
            OriginalSetPixel(image, x, y, color);
    }

    void OriginalVLine(wxImage& image, int x, int y0, int y1, const wxColour& color)
    {
        if (y1 < y0) std::swap(y0, y1);
        for (int y = y0; y <= y1; ++y)
            OriginalSetPixel(image, x, y, color);
    }

    int OriginalCenteredTextY(SpellFont* font, int y, int h)
    {
        const int fh = font ? std::max(1, font->GetHeight()) : 1;
        return y + std::max(0, (h - fh) / 2);
    }

    wxRect OriginalScrollbarThumb(const OriginalStrategicScrollbarGeometry& g,
        int position, int maxScroll, int visibleRows)
    {
        const int full = g.trackH();
        const int thumbH = maxScroll > 0
            ? std::clamp(static_cast<int>(std::lround(
                static_cast<double>(full) * visibleRows / (maxScroll + visibleRows))), 20, full)
            : full;
        const int travel = full - thumbH;
        const int offset = maxScroll > 0
            ? static_cast<int>(std::lround(static_cast<double>(
                std::clamp(position, 0, maxScroll)) * travel / maxScroll))
            : 0;
        return wxRect(g.x + 3, g.trackY() + offset, 16, thumbH);
    }

    void OriginalDrawScrollbarThumb(wxImage& image,
        const OriginalStrategicScrollbarGeometry& g, int position, int maxScroll, int visibleRows)
    {
        if (!image.IsOk() || g.x + 19 > image.GetWidth() || g.downY() > image.GetHeight())
            return;
        // The original SB_BAR artwork is a *full track* (16px wide); darken
        // its shaft and restore a proportional native-textured thumb on top.
        // Previously the bright shaft occupied 100% of the track regardless
        // of the contents, making it look like an immovable scrollbar.
        const wxRect thumb = OriginalScrollbarThumb(g, position, maxScroll, visibleRows);
        const int y0 = g.trackY();
        const int h = g.trackH();
        std::vector<wxColour> original;
        original.reserve(static_cast<size_t>(h * 16));
        for (int y = y0; y < y0 + h; ++y)
            for (int x = g.x + 3; x < g.x + 19; ++x)
            {
                const wxColour clr(image.GetRed(x, y), image.GetGreen(x, y), image.GetBlue(x, y));
                original.push_back(clr);
                image.SetRGB(x, y, static_cast<unsigned char>(clr.Red() * 0.35),
                    static_cast<unsigned char>(clr.Green() * 0.35),
                    static_cast<unsigned char>(clr.Blue() * 0.35));
            }
        for (int y = thumb.y; y < thumb.y + thumb.height; ++y)
            for (int x = thumb.x; x < thumb.x + thumb.width; ++x)
            {
                const wxColour& src = original[static_cast<size_t>((y - y0) * 16 + (x - (g.x + 3)))];
                image.SetRGB(x, y, src.Red(), src.Green(), src.Blue());
            }
    }

    int OriginalScrollbarArrowDelta(const OriginalStrategicScrollbarGeometry& g, int px, int py)
    {
        if (g.HitUp(px, py)) return -1;
        if (g.HitDown(px, py)) return 1;
        return 0;
    }

    int OriginalTextWidth(SpellFont* font, const wxString& text)
    {
        if (!font || text.empty())
            return 0;
        std::string encoded = wstring2stringCP895(text.ToStdWstring());
        return font->GetTextWidth(encoded);
    }

    void OriginalDrawSpellText(wxImage& image, SpellFont* font, const wxString& text,
        int x, int y, const wxColour& fg, int boxWidth, bool centered,
        SpellFont::FontAlign align)
    {
        if (!image.IsOk() || !font || text.empty())
            return;

        int tx = x;
        if (centered && boxWidth > 0)
            tx = x + std::max(0, (boxWidth - OriginalTextWidth(font, text)) / 2);

        std::vector<uint8_t> mask(static_cast<size_t>(image.GetWidth()) * image.GetHeight(), 0);
        font->Render(mask.data(), mask.data() + mask.size(), image.GetWidth(), tx, y,
            text.ToStdWstring(), 2, 1, SpellFont::RIGHT_DOWN, align);

        unsigned char* rgb = image.GetData();
        if (!rgb)
            return;
        const int fh = std::max(1, font->GetHeight());
        const int y0 = std::max(0, y - 1);
        const int y1 = std::min(image.GetHeight(), y + fh + 2);
        // boxWidth also acts as an explicit clip rectangle. This matters for
        // long unit names: they must never paint into the original scrollbar.
        const int x0 = std::max(0, boxWidth > 0 ? x : tx - 2);
        const int x1 = std::min(image.GetWidth(), boxWidth > 0
            ? x + boxWidth
            : tx + std::max(8, OriginalTextWidth(font, text)) + 4);
        for (int yy = y0; yy < y1; ++yy)
        {
            for (int xx = x0; xx < x1; ++xx)
            {
                const uint8_t m = mask[static_cast<size_t>(yy) * image.GetWidth() + xx];
                if (!m)
                    continue;
                const size_t q = (static_cast<size_t>(yy) * image.GetWidth() + xx) * 3u;
                if (m == 1)
                {
                    rgb[q + 0] = 0;
                    rgb[q + 1] = 0;
                    rgb[q + 2] = 0;
                }
                else
                {
                    rgb[q + 0] = fg.Red();
                    rgb[q + 1] = fg.Green();
                    rgb[q + 2] = fg.Blue();
                }
            }
        }
    }

    void OriginalDrawSpellTextClipped(wxImage& image, SpellFont* font, const wxString& text,
        int x, int y, const wxColour& fg, const wxRect& clipRect,
        int boxWidth, bool centered,
        SpellFont::FontAlign align)
    {
        if (!image.IsOk() || !font || text.empty() || clipRect.width <= 0 || clipRect.height <= 0)
            return;

        int tx = x;
        if (centered && boxWidth > 0)
            tx = x + std::max(0, (boxWidth - OriginalTextWidth(font, text)) / 2);

        std::vector<uint8_t> mask(static_cast<size_t>(image.GetWidth()) * image.GetHeight(), 0);
        font->Render(mask.data(), mask.data() + mask.size(), image.GetWidth(), tx, y,
            text.ToStdWstring(), 2, 1, SpellFont::RIGHT_DOWN, align);

        unsigned char* rgb = image.GetData();
        if (!rgb)
            return;

        const int fh = std::max(1, font->GetHeight());
        const int textX0 = boxWidth > 0 ? x : tx - 2;
        const int textX1 = boxWidth > 0 ? x + boxWidth
            : tx + std::max(8, OriginalTextWidth(font, text)) + 4;
        const int clipX0 = std::max(0, clipRect.x);
        const int clipY0 = std::max(0, clipRect.y);
        const int clipX1 = std::min(image.GetWidth(), clipRect.x + clipRect.width);
        const int clipY1 = std::min(image.GetHeight(), clipRect.y + clipRect.height);
        const int x0 = std::max(clipX0, textX0);
        const int x1 = std::min(clipX1, textX1);
        const int y0 = std::max(clipY0, y - 1);
        const int y1 = std::min(clipY1, y + fh + 2);

        for (int yy = y0; yy < y1; ++yy)
        {
            for (int xx = x0; xx < x1; ++xx)
            {
                const uint8_t m = mask[static_cast<size_t>(yy) * image.GetWidth() + xx];
                if (!m)
                    continue;
                const size_t q = (static_cast<size_t>(yy) * image.GetWidth() + xx) * 3u;
                if (m == 1)
                {
                    rgb[q + 0] = 0;
                    rgb[q + 1] = 0;
                    rgb[q + 2] = 0;
                }
                else
                {
                    rgb[q + 0] = fg.Red();
                    rgb[q + 1] = fg.Green();
                    rgb[q + 2] = fg.Blue();
                }
            }
        }
    }

    int OriginalStrategicListVisibleRows(SpellFont* font, const wxRect& viewport,
        int firstTextY, int rowH)
    {
        if (!font || rowH <= 0 || viewport.height <= 0)
            return 0;
        const int glyphBottomPad = 2;
        const int textH = std::max(1, font->GetHeight()) + glyphBottomPad;
        const int bottom = viewport.y + viewport.height;
        int rows = 0;
        for (int y = firstTextY; y + textH <= bottom; y += rowH)
            ++rows;
        return std::max(0, rows);
    }

    wxString OriginalCleanBriefing(wxString text)
    {
        // Retail files may use CR-only or CRLF. Removing CR outright glued
        // consecutive words together; normalize boundaries before wrapping.
        text.Replace("\r\n", "\n");
        text.Replace("\r", "\n");
        wxArrayString lines = wxSplit(text, '\n', '\0');
        wxString out;
        for (const auto& raw : lines)
        {
            wxString line = raw;
            line.Trim(true).Trim(false);
            if (line.CmpNoCase("Briefing") == 0 ||
                line.CmpNoCase("Counter-Attack Briefing") == 0 ||
                line.StartsWith("---"))
                continue;
            if (!out.empty() && !line.empty())
                out += " ";
            if (!line.empty())
                out += line;
        }
        return out;
    }

    std::vector<wxString> OriginalWrapText(SpellFont* font, const wxString& text, int maxWidth, int maxLines)
    {
        std::vector<wxString> lines;
        if (!font || maxWidth <= 0 || maxLines <= 0)
            return lines;

        std::wistringstream in(text.ToStdWstring());
        std::wstring word;
        wxString current;
        while (in >> word)
        {
            const wxString w(word.c_str());
            const wxString candidate = current.empty() ? w : current + " " + w;
            if (!current.empty() && OriginalTextWidth(font, candidate) > maxWidth)
            {
                lines.push_back(current);
                current = w;
                if (static_cast<int>(lines.size()) >= maxLines)
                    break;
            }
            else
            {
                current = candidate;
            }
        }
        if (static_cast<int>(lines.size()) < maxLines && !current.empty())
            lines.push_back(current);
        return lines;
    }

    const OriginalStrategicTextColours& OriginalStrategicTextPalette()
    {
        static const OriginalStrategicTextColours colours;
        return colours;
    }

    void OriginalDrawStrategicStatus(wxImage& image, SpellFont* font,
        int money, int research, int turn, bool english)
    {
        const auto& colours = OriginalStrategicTextPalette();
        const wxColour& white = colours.usable;
        const wxColour& green = colours.active;
        const wxColour& grey = colours.statusValue;
        OriginalDrawSpellText(image, font, (english ? L"Money" : L"Peníze"), 578, 17, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", money), 578, 31, grey, 61, true);
        OriginalDrawSpellText(image, font, (english ? L"Research" : L"Výzkum"), 578, 47, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", research), 578, 61, grey, 61, true);
        OriginalDrawSpellText(image, font, (english ? L"Turn" : L"Kolo"), 578, 77, green, 61, true);
        OriginalDrawSpellText(image, font, wxString::Format("%d", turn), 578, 91, grey, 61, true);
        OriginalDrawSpellText(image, font, (english ? L"Turn" : L"Kolo"), 579, 436, white, 60, true);
        OriginalDrawSpellText(image, font, wxString::Format("%02d", turn), 579, 452, white, 60, true);
    }

    void OriginalDrawActionButton(wxImage& image, SpellFont* font,
        const StrategicOriginalRenderer::AssetLoader& load, const OriginalUiPalette& pal,
        int x, int y, const wxString& label, bool enabled, bool hovered)
    {
        // BIGMB__*.BTN is the actual 70x28 DOS strategic action button.
        // Never synthesize the frame/grid: only the caption is dynamic.
        const char* asset = !enabled ? "BIGMB__D.BTN"
            : (hovered ? "BIGMB__A.BTN" : "BIGMB__N.BTN");
        const wxImage plate = OriginalLoadIcoLike(load, asset, pal);
        if (!plate.IsOk() || !OriginalBlitImage(image, plate, x, y))
            return;
        if (font)
        {
            const wxColour fg = enabled ? OriginalStrategicTextPalette().active : wxColour(90, 112, 90);
            OriginalDrawSpellText(image, font, label, x, y + 7, fg, 70, true);
        }
    }

    void OriginalDrawOptionsButton(wxImage& image, SpellFont* font,
        const StrategicOriginalRenderer::AssetLoader& load, const OriginalUiPalette& pal,
        const OriginalUiRect& r, const wxString& label, bool enabled)
    {
        // The save/load columns are 75 px wide wells; the original button is
        // BIGMB 70x28 centred inside them. Exit is a 71x29 well and uses the
        // same original sprite.
        const int x = r.x + std::max(0, (r.w - 70) / 2);
        const int y = r.y + std::max(0, (r.h - 28) / 2);
        OriginalDrawActionButton(image, font, load, pal, x, y, label, enabled);
    }

    bool OriginalDrawUnitPortrait(wxImage& image, SpellGraphicItem* glyph,
        int boxX, int boxY, int boxW, int boxH)
    {
        if (!image.IsOk() || !image.GetData() || !glyph || glyph->x_size <= 0 ||
            glyph->y_size <= 0 || glyph->pixels.empty() || !glyph->pal)
            return false;

        const int gw = glyph->x_size;
        const int gh = glyph->y_size;
        wxImage src(gw, gh, true);
        src.InitAlpha();
        unsigned char* sd = src.GetData();
        unsigned char* sa = src.GetAlpha();
        if (!sd || !sa)
            return false;

        for (int y = 0; y < gh; ++y)
        {
            for (int x = 0; x < gw; ++x)
            {
                const size_t p = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);
                const std::uint8_t ci = glyph->pixels[p];
                sd[p * 3u + 0u] = glyph->pal[ci][0];
                sd[p * 3u + 1u] = glyph->pal[ci][1];
                sd[p * 3u + 2u] = glyph->pal[ci][2];
                sa[p] = ci ? 255u : 0u;
            }
        }

        OriginalFillRect(image, boxX, boxY, boxW, boxH, wxColour(4, 28, 4));
        for (int gx = boxX + 1; gx < boxX + boxW; gx += 12)
            OriginalVLine(image, gx, boxY + 1, boxY + boxH - 2, wxColour(16, 62, 16));
        for (int gy = boxY + 1; gy < boxY + boxH; gy += 12)
            OriginalHLine(image, boxX + 1, boxX + boxW - 2, gy, wxColour(16, 62, 16));

        const int innerW = boxW - 4;
        const int innerH = boxH - 4;
        if (src.GetWidth() > innerW || src.GetHeight() > innerH)
        {
            const double scale = std::min(
                static_cast<double>(innerW) / std::max(1, src.GetWidth()),
                static_cast<double>(innerH) / std::max(1, src.GetHeight()));
            const int nw = std::max(1, static_cast<int>(std::floor(src.GetWidth() * scale)));
            const int nh = std::max(1, static_cast<int>(std::floor(src.GetHeight() * scale)));
            src = src.Scale(nw, nh, wxIMAGE_QUALITY_NEAREST);
        }

        const int sw = src.GetWidth();
        const int sh = src.GetHeight();
        const int x0 = boxX + 2 + (innerW - sw) / 2;
        const int y0 = boxY + 2 + (innerH - sh) / 2;
        unsigned char* dst = image.GetData();
        const unsigned char* pix = src.GetData();
        const unsigned char* alpha = src.HasAlpha() ? src.GetAlpha() : nullptr;
        const int iw = image.GetWidth();
        const int ih = image.GetHeight();
        for (int sy = 0; sy < sh; ++sy)
        {
            for (int sx = 0; sx < sw; ++sx)
            {
                const size_t sp = static_cast<size_t>(sy) * static_cast<size_t>(sw) + static_cast<size_t>(sx);
                if (alpha && alpha[sp] == 0)
                    continue;
                const int dx = x0 + sx;
                const int dy = y0 + sy;
                if (dx < 0 || dx >= iw || dy < 0 || dy >= ih)
                    continue;
                const size_t dp = (static_cast<size_t>(dy) * static_cast<size_t>(iw) + static_cast<size_t>(dx)) * 3u;
                dst[dp + 0] = pix[sp * 3u + 0u];
                dst[dp + 1] = pix[sp * 3u + 1u];
                dst[dp + 2] = pix[sp * 3u + 2u];
            }
        }
        return true;
    }

    wxBitmap OriginalDesaturateBitmap(const wxBitmap& source)
    {
        if (!source.IsOk())
            return wxBitmap();
        wxImage img = source.ConvertToImage();
        if (!img.IsOk() || !img.GetData())
            return source;
        unsigned char* data = img.GetData();
        const size_t pixels = static_cast<size_t>(img.GetWidth()) * img.GetHeight();
        for (size_t i = 0; i < pixels; ++i)
        {
            const size_t q = i * 3u;
            const int gray = (static_cast<int>(data[q + 0]) + data[q + 1] + data[q + 2]) / 3;
            const unsigned char v = static_cast<unsigned char>(std::clamp(gray + 28, 0, 255));
            data[q + 0] = v;
            data[q + 1] = v;
            data[q + 2] = v;
        }
        return wxBitmap(img);
    }
}
