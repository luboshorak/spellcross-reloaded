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
#include "../../LZ_spell.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using spellcross_level_detail::kStrategicScreenW;
using spellcross_level_detail::kStrategicScreenH;
using spellcross_level_detail::kMapChromeW;
using spellcross_level_detail::kMapChromeH;
using spellcross_level_detail::to_upper;
using spellcross_level_detail::to_lower;

static bool g_bakeStrategicBorders = true;

static bool LoadFileBytes(const std::filesystem::path& p, std::vector<unsigned char>& out)
{
    out.clear();
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamsize n = f.tellg();
    f.seekg(0, std::ios::beg);
    if (n <= 0) return false;
    out.resize((size_t)n);
    return (bool)f.read((char*)out.data(), n);
}

// --- Strategic background decoding (LEVEL_0X.bin + HMLA__0X.bin + LEVEL_0X.PAL + LEVEL_0X.CLK) ---
// Ported from spellcross_level_tool_v5.py (Pillow/Numpy) into C++/wxWidgets.

static std::filesystem::path FindFileCaseInsensitive(const std::filesystem::path& dir, const std::string& wanted)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec))
        return {};

    const std::string w = to_lower(wanted);
    for (const auto& de : fs::directory_iterator(dir, ec))
    {
        if (ec) break;
        if (!de.is_regular_file(ec))
            continue;
        const std::string fn = to_lower(de.path().filename().string());
        if (fn == w)
            return de.path();
    }
    return {};
}

static bool LoadSSDAdjacency(const std::filesystem::path& folder, int levelNum, int territoryMaxId, std::vector<uint32_t>& outAdj)
{
    outAdj.assign(std::max(territoryMaxId + 1, 1), 0u);

    namespace fs = std::filesystem;
    const std::string ssdName = wxString::Format("LEVEL_%02d.SSD", levelNum).ToStdString();

    fs::path pSsd = FindFileCaseInsensitive(folder, ssdName);
    if (pSsd.empty())
        return false;

    std::vector<unsigned char> bytes;
    if (!LoadFileBytes(pSsd, bytes))
        return false;

    // SSD is typically 32 DWORDs (128 bytes). Be tolerant if bigger: read first 128.
    if (bytes.size() < 128)
        return false;

    const int count = 32;
    for (int t = 1; t <= territoryMaxId && t < count; ++t)
    {
        const size_t o = (size_t)t * 4;
        uint32_t v =
            (uint32_t)bytes[o + 0] |
            ((uint32_t)bytes[o + 1] << 8) |
            ((uint32_t)bytes[o + 2] << 16) |
            ((uint32_t)bytes[o + 3] << 24);

        outAdj[t] = v;
    }
    return true;
}

static bool LoadSSDAdjacencyFromArchive(SpellData* spellData, int levelNum,
    int territoryMaxId, std::vector<uint32_t>& outAdj)
{
    outAdj.assign(std::max(territoryMaxId + 1, 1), 0u);
    if (!spellData || !spellData->GetCommonFS())
        return false;

    const std::string ssdName = wxString::Format("LEVEL_%02d.SSD", levelNum).ToStdString();
    uint8_t* raw = nullptr;
    int rawSize = 0;
    if (spellData->GetCommonFS()->GetFile(ssdName.c_str(), &raw, &rawSize) ||
        !raw || rawSize < 128)
        return false;

    constexpr int count = 32;
    for (int t = 1; t <= territoryMaxId && t < count; ++t)
    {
        const size_t o = (size_t)t * 4;
        outAdj[t] =
            (uint32_t)raw[o + 0] |
            ((uint32_t)raw[o + 1] << 8) |
            ((uint32_t)raw[o + 2] << 16) |
            ((uint32_t)raw[o + 3] << 24);
    }
    return true;
}


static bool ExpandPaletteTo256(const std::vector<unsigned char>& palBytes, std::array<unsigned char, 256 * 3>& pal256)
{
    pal256.fill(0);
    if (palBytes.size() < 3)
        return false;

    const size_t colors = palBytes.size() / 3;
    if (colors != 32 && colors != 64 && colors != 256)
        return false;

    // Detect VGA 6-bit (0..63) values and scale to 0..255.
    unsigned char maxv = 0;
    for (size_t i = 0; i < colors * 3; ++i)
        maxv = std::max(maxv, palBytes[i]);

    const bool is_vga6 = (maxv <= 63);
    auto to8 = [&](unsigned char v) -> unsigned char {
        return is_vga6 ? (unsigned char)std::min(255, (int)v * 4) : v;
        };

    // Python tool repeats palette to fill 256 entries.
    for (size_t i = 0; i < 256; ++i)
    {
        const size_t src = (i % colors) * 3;
        pal256[i * 3 + 0] = to8(palBytes[src + 0]);
        pal256[i * 3 + 1] = to8(palBytes[src + 1]);
        pal256[i * 3 + 2] = to8(palBytes[src + 2]);
    }
    return true;
}

static bool DecodeCLK(const std::vector<unsigned char>& clkBytes, int& outW, int& outH, std::vector<unsigned char>& values)
{
    outW = 0;
    outH = 0;
    values.clear();

    if (clkBytes.size() < 4)
        return false;

    auto rd16 = [&](size_t off) -> unsigned {
        if (off + 1 >= clkBytes.size()) return 0;
        return (unsigned)clkBytes[off] | ((unsigned)clkBytes[off + 1] << 8);
        };

    // NOTE: format observed in python tool: uint16 H, uint16 W
    const unsigned H = rd16(0);
    const unsigned W = rd16(2);
    if (W == 0 || H == 0)
        return false;

    const size_t offsets_off = 4;
    const size_t offsets_size = (size_t)H * 2;
    if (offsets_off + offsets_size > clkBytes.size())
        return false;

    std::vector<unsigned> offsets;
    offsets.reserve(H);
    for (unsigned y = 0; y < H; ++y)
        offsets.push_back(rd16(offsets_off + (size_t)y * 2));

    values.assign((size_t)W * H, 0);

    for (unsigned y = 0; y < H; ++y)
    {
        const unsigned start = offsets[y];
        const unsigned end = (y + 1 < H) ? offsets[y + 1] : (unsigned)clkBytes.size();
        if (start >= clkBytes.size() || end > clkBytes.size() || end <= start)
            continue;

        size_t x = 0;
        for (unsigned i = start; i + 1 < end && x < W; i += 2)
        {
            const unsigned run_len = clkBytes[i];
            const unsigned val = clkBytes[i + 1];
            if (run_len == 0)
                continue;
            const size_t x2 = std::min((size_t)W, x + (size_t)run_len);
            std::fill(values.begin() + (size_t)y * W + x, values.begin() + (size_t)y * W + x2, (unsigned char)val);
            x = x2;
        }
    }

    outW = (int)W;
    outH = (int)H;

    return true;
}

static bool NormalizeIndexedBuffer(const std::vector<unsigned char>& src, size_t need,
    const std::vector<unsigned char>& clkValues,
    std::vector<unsigned char>& out)
{
    out.clear();
    if (src.size() == need)
    {
        out = src;
        return true;
    }
    if (src.size() == need + 1)
    {
        // Choose whether to drop first or last byte by comparing how well the outside area
        // compresses to a single key color (matches python tool behavior).
        auto score_drop = [&](bool drop_first) -> size_t
            {
                const unsigned char* p = src.data() + (drop_first ? 1 : 0);
                // count most frequent color on outside (clk==0)
                std::array<size_t, 256> counts{};
                for (size_t i = 0; i < need; ++i)
                {
                    if (i < clkValues.size() && clkValues[i] == 0)
                        counts[p[i]]++;
                }
                return *std::max_element(counts.begin(), counts.end());
            };

        size_t s1 = score_drop(true);
        size_t s2 = score_drop(false); // dropping last means using first need bytes
        bool drop_first = (s1 >= s2);

        out.assign(src.begin() + (drop_first ? 1 : 0), src.begin() + (drop_first ? 1 : 0) + (ptrdiff_t)need);
        return true;
    }

    // Larger buffers: take the last 'need' bytes as a best-effort (some assets contain a small header).
    if (src.size() > need)
    {
        out.assign(src.end() - (ptrdiff_t)need, src.end());
        return true;
    }
    return false;
}

static bool MaybeDecompressSpellLZ(const std::vector<unsigned char>& in, std::vector<unsigned char>& out)
{
    out.clear();
    if (in.empty()) return false;

    // Zkus Spellcross LZW decode. Když to není LZ stream, většinou to vrátí prázdno nebo nesmyslnou délku.
    LZWexpand delz(1024 * 1024); // 1MB buffer, strategic mapy jsou typicky do ~300k
    std::vector<uint8_t>& dec = delz.Decode((uint8_t*)in.data(), (uint8_t*)in.data() + in.size());
    if (dec.empty())
        return false;

    out.assign(dec.begin(), dec.end());
    return true;
}

static void StripWHHeaderIfMatches(std::vector<unsigned char>& buf, int W, int H)
{
    if (buf.size() < 4) return;
    const unsigned w = (unsigned)buf[0] | ((unsigned)buf[1] << 8);
    const unsigned h = (unsigned)buf[2] | ((unsigned)buf[3] << 8);
    if ((int)w == W && (int)h == H)
        buf.erase(buf.begin(), buf.begin() + 4);
}

static bool LoadFileBytesMaybeExpandLZ(const std::filesystem::path& path,
    size_t need,
    std::vector<unsigned char>& out)
{
    out.clear();
    if (!LoadFileBytes(path, out))
        return false;

    // Když už to je dost velké, necháme být (raw .bin typicky need nebo need+1).
    if (out.size() >= need)
        return true;

    // Pokud je to menší než need, velmi pravděpodobně je to LZ stream -> zkus expand.
    LZWexpand delz((int)std::max<size_t>(1024 * 1024, need + 64));
    std::vector<uint8_t> decoded = delz.Decode((uint8_t*)out.data(), (uint8_t*)out.data() + out.size());

    if (decoded.empty())
        return false;

    // Po dekompresi čekáme aspoň need (nebo need+něco – header/extra byte).
    if (decoded.size() < need)
        return false;

    out.assign(decoded.begin(), decoded.end());
    return true;
}

static bool BuildStrategicCompositeFromFolder(const std::filesystem::path& folder, int levelNum, wxBitmap& outBmp,
    int* outW = nullptr, int* outH = nullptr, std::vector<unsigned char>* outClk = nullptr,
    bool bakeBorders = true)

{
    namespace fs = std::filesystem;
    outBmp = wxBitmap();
    if (levelNum < 0 || levelNum > 99)
        return false;

    const std::string lvlBIN = wxString::Format("LEVEL_%02d.BIN", levelNum).ToStdString();
    const std::string fogBIN = wxString::Format("HMLA__%02d.BIN", levelNum).ToStdString();

    const std::string lvlLZ = wxString::Format("LEVEL_%02d.LZ", levelNum).ToStdString();
    const std::string fogLZ = wxString::Format("HMLA__%02d.LZ", levelNum).ToStdString();

    const std::string lvlLZ0 = wxString::Format("LEVEL_%02d.LZ0", levelNum).ToStdString();
    const std::string fogLZ0 = wxString::Format("HMLA__%02d.LZ0", levelNum).ToStdString();

    const std::string pal = wxString::Format("LEVEL_%02d.PAL", levelNum).ToStdString();
    const std::string clk = wxString::Format("LEVEL_%02d.CLK", levelNum).ToStdString();

    fs::path pLevel = FindFileCaseInsensitive(folder, lvlBIN);
    if (pLevel.empty()) pLevel = FindFileCaseInsensitive(folder, lvlLZ);
    if (pLevel.empty()) pLevel = FindFileCaseInsensitive(folder, lvlLZ0);

    fs::path pFog = FindFileCaseInsensitive(folder, fogBIN);
    if (pFog.empty()) pFog = FindFileCaseInsensitive(folder, fogLZ);
    if (pFog.empty()) pFog = FindFileCaseInsensitive(folder, fogLZ0);

    fs::path pPal = FindFileCaseInsensitive(folder, pal);
    fs::path pClk = FindFileCaseInsensitive(folder, clk);

    if (pLevel.empty() || pFog.empty() || pPal.empty() || pClk.empty())
        return false;

    std::vector<unsigned char> palBytes, clkBytes;
    if (!LoadFileBytes(pPal, palBytes) || !LoadFileBytes(pClk, clkBytes))
        return false;

    int W = 0, H = 0;
    std::vector<unsigned char> clkValues;
    if (!DecodeCLK(clkBytes, W, H, clkValues))
        return false;

    const size_t need = (size_t)W * (size_t)H;

    // teď teprve načti LEVEL/HMLA – když budou LZ, expandnou se
    std::vector<unsigned char> levelBytes, fogBytes;
    if (!LoadFileBytesMaybeExpandLZ(pLevel, need, levelBytes))
        return false;
    if (!LoadFileBytesMaybeExpandLZ(pFog, need, fogBytes))
        return false;

    std::vector<unsigned char> levelPix, fogPix;
    if (!NormalizeIndexedBuffer(levelBytes, need, clkValues, levelPix))
        return false;
    if (!NormalizeIndexedBuffer(fogBytes, need, clkValues, fogPix))
        return false;

    // 1) LEVEL
    if (!NormalizeIndexedBuffer(levelBytes, need, clkValues, levelPix))
    {
        std::vector<unsigned char> dec;
        if (!MaybeDecompressSpellLZ(levelBytes, dec))
            return false;

        StripWHHeaderIfMatches(dec, W, H);

        if (!NormalizeIndexedBuffer(dec, need, clkValues, levelPix))
            return false;
    }

    // 2) HMLA
    if (!NormalizeIndexedBuffer(fogBytes, need, clkValues, fogPix))
    {
        std::vector<unsigned char> dec;
        if (!MaybeDecompressSpellLZ(fogBytes, dec))
            return false;

        StripWHHeaderIfMatches(dec, W, H);

        if (!NormalizeIndexedBuffer(dec, need, clkValues, fogPix))
            return false;
    }

    std::array<unsigned char, 256 * 3> pal256;
    if (!ExpandPaletteTo256(palBytes, pal256))
        return false;

    // Compose like python tool:
    //  out = fog (darkened), then LEVEL where (clk==0), plus optional region outline.
    const float fog_darken = 0.82f;

    wxImage img(W, H, true);
    img.InitAlpha();

    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const size_t i = (size_t)y * W + (size_t)x;
            const bool inside = (clkValues[i] != 0);
            const unsigned char idx = inside ? levelPix[i] : fogPix[i];

            unsigned char r = pal256[(size_t)idx * 3 + 0];
            unsigned char g = pal256[(size_t)idx * 3 + 1];
            unsigned char b = pal256[(size_t)idx * 3 + 2];

            if (!inside)
            {
                r = (unsigned char)std::clamp((int)std::lround((double)r * fog_darken), 0, 255);
                g = (unsigned char)std::clamp((int)std::lround((double)g * fog_darken), 0, 255);
                b = (unsigned char)std::clamp((int)std::lround((double)b * fog_darken), 0, 255);
            }

            img.SetRGB(x, y, r, g, b);
            img.SetAlpha(x, y, 255);
        }

    // Outline (black) where neighboring CLK values differ, limited to inside area.
    // IMPORTANT: Do NOT bake borders into the composite in game mode,
    // because undiscovered territories must not reveal their shapes.
    if (bakeBorders)
    {
        // Outline (black) where neighboring CLK values differ, limited to inside area.
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const size_t i = (size_t)y * W + (size_t)x;
                if (clkValues[i] == 0)
                    continue;

                bool edge = false;
                if (x > 0 && clkValues[i - 1] != 0 && clkValues[i] != clkValues[i - 1]) edge = true;
                if (y > 0 && clkValues[i - (size_t)W] != 0 && clkValues[i] != clkValues[i - (size_t)W]) edge = true;
                if (edge)
                {
                    img.SetRGB(x, y, 20, 20, 20);
                    img.SetAlpha(x, y, 255);
                }
            }
    }

    outBmp = wxBitmap(img);
    if (outW) *outW = W;
    if (outH) *outH = H;
    if (outClk) *outClk = std::move(clkValues);
    return outBmp.IsOk();
}

static bool BuildStrategicScreenBitmap(SpellData* spellData, const char* resourceName, wxBitmap& outBmp)
{
    outBmp = wxBitmap();
    if (!spellData || !spellData->GetCommonFS() || !resourceName || !*resourceName)
        return false;

    uint8_t* raw = nullptr;
    int rawSize = 0;
    if (spellData->GetCommonFS()->GetFile(resourceName, &raw, &rawSize) ||
        !raw || rawSize < kStrategicScreenW * kStrategicScreenH)
        return false;

    wxImage img(kStrategicScreenW, kStrategicScreenH, true);
    img.InitAlpha();
    for (int y = 0; y < kStrategicScreenH; ++y)
    {
        for (int x = 0; x < kStrategicScreenW; ++x)
        {
            const uint8_t idx = raw[(size_t)y * kStrategicScreenW + (size_t)x];
            img.SetRGB(x, y,
                spellData->strategy_pal[idx][0],
                spellData->strategy_pal[idx][1],
                spellData->strategy_pal[idx][2]);
            img.SetAlpha(x, y, 255);
        }
    }

    // VM*_FULL contains the outer 575x480 silhouette.  The original game then
    // blitted one or more screen-specific raw layers into that silhouette.  In
    // particular, these are the detailed green grids, pipework and lower
    // frames visible in the DOS version; treating *_FULL as a complete screen
    // leaves most of the interface black.
    auto blitLayer = [&](const char* layerName, int layerW, int layerH,
        int destX, int destY) -> bool
        {
            uint8_t* pixels = nullptr;
            int pixelCount = 0;
            if (spellData->GetCommonFS()->GetFile(layerName, &pixels, &pixelCount) ||
                !pixels || pixelCount < layerW * layerH)
                return false;

            for (int y = 0; y < layerH; ++y)
            {
                const int outY = destY + y;
                if (outY < 0 || outY >= kStrategicScreenH)
                    continue;
                for (int x = 0; x < layerW; ++x)
                {
                    const int outX = destX + x;
                    if (outX < 0 || outX >= kStrategicScreenW)
                        continue;

                    const uint8_t idx = pixels[(size_t)y * layerW + x];
                    img.SetRGB(outX, outY,
                        spellData->strategy_pal[idx][0],
                        spellData->strategy_pal[idx][1],
                        spellData->strategy_pal[idx][2]);
                    img.SetAlpha(outX, outY, 255);
                }
            }
            return true;
        };

    const std::string screenName(resourceName);
    if (screenName == "VMM_FULL.LZ")
    {
        // Exact matches in the original 640x480 screen: the briefing frame
        // starts at 6,298 and the bottom action strip at 412,434.
        blitLayer("VMM_LST2.LZ", 406, 174, 6, 298);
        blitLayer("VMM_LST1.LZ", 163, 41, 412, 434);
    }
    else if (screenName == "VMH_FULL.LZ")
    {
        blitLayer("HIERARCH.LZ", 406, 464, 6, 8);
    }
    else if (screenName == "VMU_FULL.LZ")
    {
        blitLayer("UNITS.LZ", 406, 464, 6, 8);
        // Positions measured by matching the original layers against a native
        // 640x480 screenshot (not guessed from neighbouring frames).
        blitLayer("VMU_LST2.LZ", 241, 141, 334, 292);
        blitLayer("VMU_LST1.LZ", 154, 41, 421, 434);
    }
    else if (screenName == "VMB_FULL.LZ")
    {
        blitLayer("BUY.LZ", 406, 464, 6, 8);
        blitLayer("VMB_LST2.LZ", 241, 141, 334, 292);
        blitLayer("VMB_LST1.LZ", 163, 41, 412, 434);
    }
    else if (screenName == "VMR_FULL.LZ")
    {
        blitLayer("RSRCH_BG.LZ", 406, 464, 6, 8);
        blitLayer("VMR_LST1.LZ", 120, 40, 277, 431);
    }
    else if (screenName == "VMI_FULL.LZ")
    {
        blitLayer("INFO.LZ", 412, 464, 0, 8);
    }
    else if (screenName == "VMF_FULL.LZ")
    {
        blitLayer("FACTORY.LZ", 569, 464, 6, 8);
    }
    else if (screenName == "VMS_FULL.LZ")
    {
        blitLayer("STATS.LZ", 569, 464, 6, 8);
    }
    else if (screenName == "VMO_FULL.LZ")
    {
        blitLayer("OPTIONS.LZ", 569, 464, 6, 8);
    }

    outBmp = wxBitmap(img);
    return outBmp.IsOk();
}

bool spellcross_level_detail::BindStrategicScreenSlice(wxPanel* panel, SpellData* spellData,
    const char* resourceName, const wxRect& sourceRect)
{
    // The wx strategic branch uses themed controls without sliced game artwork.
    // Original game artwork is rendered only by m_originalStrategicPanel.
    (void)panel;
    (void)spellData;
    (void)resourceName;
    (void)sourceRect;
    return false;
}

static bool BuildStrategicMapChrome(SpellData* spellData, wxBitmap& outBmp)
{
    wxBitmap full;
    if (!BuildStrategicScreenBitmap(spellData, "VMM_FULL.LZ", full))
    {
        outBmp = wxBitmap();
        return false;
    }

    outBmp = wxBitmap(full.ConvertToImage().GetSubImage(
        wxRect(0, 0, kMapChromeW, kMapChromeH)));
    return outBmp.IsOk();
}

static bool BuildLegacyLZBackgroundFromDef(const std::filesystem::path& defPath, wxBitmap& outBmp)
{
    namespace fs = std::filesystem;
    outBmp = wxBitmap();

    fs::path base = defPath;
    base.replace_extension();

    fs::path lz = base;  lz.replace_extension(".LZ");
    fs::path pal = base; pal.replace_extension(".PAL");

    std::vector<unsigned char> lzBytes, palBytes;
    if (!LoadFileBytes(lz, lzBytes) || !LoadFileBytes(pal, palBytes))
        return false;

    if (lzBytes.size() < 4)
        return false;

    // Best-effort:
    //  - Some .LZ are already raw (header w/h + pixels)
    //  - Some .LZ are compressed with Spellcross LZW; for those, first deLZ then read header
    const uint8_t* src = (const uint8_t*)lzBytes.data();
    size_t srcLen = lzBytes.size();

    auto rd16 = [&](const uint8_t* p, size_t off) -> unsigned {
        return (unsigned)p[off] | ((unsigned)p[off + 1] << 8);
        };

    unsigned w = 0, h = 0;
    const uint8_t* pix = nullptr;
    std::vector<uint8_t> raw;

    auto try_parse_raw = [&](const uint8_t* p, size_t len) -> bool {
        if (len < 4) return false;
        unsigned tw = rd16(p, 0);
        unsigned th = rd16(p, 2);
        if (tw == 0 || th == 0) return false;
        const size_t need = 4ull + (size_t)tw * (size_t)th;
        if (need > len) return false;
        w = tw; h = th;
        pix = p + 4;
        return true;
        };

    if (!try_parse_raw(src, srcLen))
    {
        LZWexpand delz(256 * 1024);
        raw = delz.Decode((uint8_t*)src, (uint8_t*)src + srcLen);
        if (raw.empty() || !try_parse_raw(raw.data(), raw.size()))
            return false;
    }

    std::array<unsigned char, 256 * 3> pal256;
    if (!ExpandPaletteTo256(palBytes, pal256))
        return false;

    wxImage img((int)w, (int)h, true);
    img.InitAlpha();
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x)
        {
            const unsigned char idx = pix[(size_t)y * w + x];
            img.SetRGB((int)x, (int)y,
                pal256[(size_t)idx * 3 + 0],
                pal256[(size_t)idx * 3 + 1],
                pal256[(size_t)idx * 3 + 2]);
            img.SetAlpha((int)x, (int)y, 255);
        }

    outBmp = wxBitmap(img);
    return outBmp.IsOk();
}

void StrategicLevelFrame::TryLoadBackground()
{
    g_bakeStrategicBorders = !m_gameModeEnabled;

    m_hasBg = false;
    m_bgBitmap = wxBitmap();
    m_bgBitmapScaled = wxBitmap();
    m_bgScaledW = -1;
    m_bgScaledH = -1;

    m_mapChromeBitmap = wxBitmap();
    m_mapChromeBitmapScaled = wxBitmap();
    m_mapChromeScaledW = -1;
    m_mapChromeScaledH = -1;
    BuildStrategicMapChrome(m_spellData, m_mapChromeBitmap);

    m_hasClk = false;
    m_clkValues.clear();
    m_clkW = m_clkH = 0;
    m_compositeFolder.clear();

    namespace fs = std::filesystem;

    const fs::path defPath = fs::path(m_level.source_path);
    const std::string fnU = to_upper(defPath.filename().string());

    // Extract level number from "LEVEL_0X.DEF" (or similar) case-insensitively.
    int levelNum = -1;
    {
        std::smatch m;
        std::regex re("LEVEL[_-]?(\\d{1,2})", std::regex_constants::icase);
        if (std::regex_search(fnU, m, re) && m.size() >= 2)
            levelNum = std::stoi(m[1].str());
    }

    wxBitmap bmp;

    // If we can build the composite (LEVEL + HMLA + PAL + CLK), keep CLK for click-detection.
    bool composite_ok = false;
    int cw = 0, ch = 0;
    std::vector<unsigned char> cclk;

    if (levelNum >= 0)
    {
        // Search in reasonable places: folder of DEF, and a few parents with common subfolders.
        std::vector<fs::path> dirs;
        std::error_code ec;

        // Prefer the configured game-data roots.  LEVEL_XX.DEF can be opened
        // from anywhere, while the original LEVEL/HMLA/PAL/CLK files normally
        // live in DATA\COMMON; do not depend on a project-local temp export.
        if (m_spellData)
        {
            const fs::path dataRoot = m_spellData->data_path;
            const fs::path cdRoot = m_spellData->cd_data_path;
            dirs.push_back(dataRoot / "COMMON");
            dirs.push_back(dataRoot / "common");
            dirs.push_back(dataRoot);
            dirs.push_back(cdRoot / "COMMON");
            dirs.push_back(cdRoot / "common");
            dirs.push_back(cdRoot);
        }

        fs::path base = defPath.parent_path();
        for (int depth = 0; depth < 8 && !base.empty(); ++depth)
        {
            dirs.push_back(base);
            dirs.push_back(base / "DATA");
            dirs.push_back(base / "DATA" / "LEVEL");
            dirs.push_back(base / "DATA" / "LEVELS");
            dirs.push_back(base / "LEVEL");
            dirs.push_back(base / "LEVELS");
            dirs.push_back(base / "MAPS");
            dirs.push_back(base / "DATA" / "MAPS");
            base = base.parent_path();
        }

        // De-dup while preserving order.
        std::vector<fs::path> uniq;
        uniq.reserve(dirs.size());
        for (const auto& d : dirs)
        {
            if (d.empty()) continue;
            if (!fs::exists(d, ec) || !fs::is_directory(d, ec)) continue;
            bool seen = false;
            for (const auto& u : uniq)
                if (u == d) { seen = true; break; }
            if (!seen) uniq.push_back(d);
        }

        for (const auto& folder : uniq)
        {
            const bool bakeBorders = !m_gameModeEnabled; // debug/editor: true, game mode: false
            if (BuildStrategicCompositeFromFolder(folder, levelNum, bmp, &cw, &ch, &cclk, bakeBorders))
            {
                composite_ok = true;
                m_compositeFolder = folder.string();
                break;
            }
        }
    }

    // Fallback: older simple LZ background (no CLK).
    if (!bmp.IsOk())
        BuildLegacyLZBackgroundFromDef(defPath, bmp);

    if (bmp.IsOk())
    {
        m_bgBitmap = bmp;
        m_hasBg = true;

        if (composite_ok && !cclk.empty() && cw > 0 && ch > 0)
        {
            m_clkValues = std::move(cclk);
            m_clkW = cw;
            m_clkH = ch;
            m_hasClk = ((size_t)m_clkW * (size_t)m_clkH == m_clkValues.size());

            // Hide the territory button grid when region click-detection is available.
            if (m_territoryButtonsPanel)
            {
                m_territoryButtonsPanel->Show(!m_hasClk);
                if (m_mapPanel) m_mapPanel->Layout();
            }


            // Precompute centroid positions for labels / selection marker.
            RebuildTerritoryCentroids();

            // Load SSD adjacency (for game mode visible-neighbors logic)
            int maxId = 0;
            for (const auto& t : m_level.territories) maxId = std::max(maxId, t.id);
            bool adjacencyLoaded = false;
            if (!m_compositeFolder.empty())
                adjacencyLoaded = LoadSSDAdjacency(std::filesystem::path(m_compositeFolder),
                    levelNum, maxId, m_territoryAdjMask);
            if (!adjacencyLoaded)
                LoadSSDAdjacencyFromArchive(m_spellData, levelNum, maxId, m_territoryAdjMask);

            ApplyTerritoryVisibility();
            MarkOverlayDirty();
        }
    }

    // A failed/partial asset lookup must remain usable: restore the explicit
    // territory buttons whenever CLK hit-testing is unavailable.  Previously
    // a successful load followed by a failed reload left this fallback hidden.
    if (m_territoryButtonsPanel)
    {
        m_territoryButtonsPanel->Show(!m_hasClk);
        if (m_mapPanel)
            m_mapPanel->Layout();
    }

    if (m_mapCanvas)
        m_mapCanvas->Refresh();
    else if (m_mapPanel)
        m_mapPanel->Refresh();
}


void StrategicLevelFrame::RebuildTerritoryCentroids()
{
    m_territoryCentroids.clear();

    if (!m_hasClk || m_clkValues.empty() || m_clkW <= 0 || m_clkH <= 0)
        return;

    // Accumulate pixel sums per territory id.
    struct Acc { long long sx = 0; long long sy = 0; long long n = 0; };
    std::unordered_map<int, Acc> acc;
    acc.reserve(std::max<size_t>(16, m_level.territories.size() * 2));

    for (int y = 0; y < m_clkH; ++y)
    {
        const unsigned char* row = &m_clkValues[(size_t)y * (size_t)m_clkW];
        for (int x = 0; x < m_clkW; ++x)
        {
            const int tid = row[x] >= 129 ? (int)row[x] - 128 : (int)row[x];
            if (tid == 0)
                continue;

            auto& a = acc[tid];
            a.sx += x;
            a.sy += y;
            a.n += 1;
        }
    }

    for (const auto& kv : acc)
    {
        if (kv.second.n <= 0)
            continue;

        const int cx = (int)std::lround((double)kv.second.sx / (double)kv.second.n);
        const int cy = (int)std::lround((double)kv.second.sy / (double)kv.second.n);
        m_territoryCentroids[kv.first] = wxPoint(cx, cy);
    }
}

