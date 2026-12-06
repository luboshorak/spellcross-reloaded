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

// Original provenance and historical license notice:
//=============================================================================
// Top level functions, wxWidgets GUI.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

// 
// For compilers that support precompilation, includes "wx/wx.h".
//#define wxMSVC_VERSION_ABI_COMPAT
#include <wx/wxprec.h>
//#include <wx/msw/wx.rc>
#ifndef WX_PRECOMP
#include <wx/wx.h>
#endif

#include <wx/dcgraph.h>
#include <wx/dcbuffer.h>
#include <wx/rawbmp.h>
#include <wx/timer.h>
#include <wx/filedlg.h>
#include <wx/dirdlg.h>
#include <wx/choicdlg.h>
#include <wx/progdlg.h>
#include <wx/richmsgdlg.h>
#ifdef _WIN32
#include <windows.h>
#include <wininet.h>
#pragma comment(lib, "wininet.lib")
#endif
#include "iso9660_import.h"
#include "game_menu_bar.h"
#include "menu_video_names.h"
#include "game_controls.h"
#include "game_autodeploy.h"
#include "game_audio_settings.h"
#include "tactical_movement_presentation.h"
#include "game_dialogs.h"
#include "mission_debrief_layout.h"
#include <wx/slider.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>
#include <wx/event.h>

#include <filesystem>
#include <algorithm>
#include <codecvt>
#include <tuple>
#include <string>
#include <chrono>
#include <cmath>
#include <cctype>
#include <future>
#include <thread>
#include <memory>
#include <map>

#include "resource.h"
#include "app_identity.h"
#include "release_update.h"
#include "main.h"
#include "application/main_startup_internal.h"
#include "tactical_replay.h"
#include "tactical_range_input.h"
#include "tactical_cursor_rules.h"
#include "tactical_quick_unit_category.h"
#include "campaign_company_identity.h"
#include "unit_health_display.h"
#include "other.h"
#include "simpleini.h"
#include "spellcross.h"
#include "spell_ui_locale.h"
#include "display_settings.h"
#include "render_perf.h"
#include "map.h"
#include "runtime_diagnostics.h"
#include "strategic_generated_spawn_rules.h"
#include "strategic_battle_recovery_rules.h"
#include "portable_level_def_path.h"

#include "level.h"
#include <wx/filedlg.h>
#include <wx/msgdlg.h>
#include <wx/busyinfo.h>
#include "forms/form_level.h"
#include "forms/tactical_unit_info.h"

#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>
#include <fstream>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <initializer_list>
#include <limits>

namespace
{

    // Keep the already-painted fullscreen menu above the destination while
    // Win32 creates/resizes its native child HWNDs. Merely keeping the menu
    // alive is insufficient: Show()/Raise() expose the destination over it.
    class ContinuePresentationCover
    {
#ifdef _WIN32
        HWND window = nullptr;
        bool promoted = false;
#endif
    public:
        explicit ContinuePresentationCover(wxFrame* frame)
        {
#ifdef _WIN32
            if (frame && frame->IsShown() && frame->IsFullScreen())
            {
                window = reinterpret_cast<HWND>(frame->GetHandle());
                if (window && !(::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST))
                    promoted = ::SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE;
            }
#else
            (void)frame;
#endif
        }
        ~ContinuePresentationCover()
        {
#ifdef _WIN32
            if (promoted && ::IsWindow(window))
                ::SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
#endif
        }
        ContinuePresentationCover(const ContinuePresentationCover&) = delete;
        ContinuePresentationCover& operator=(const ContinuePresentationCover&) = delete;
    };

    // Prepare the actual destination once, at its first show, while the
    // old menu still covers it. Do not recursively repaint unrelated native
    // children or re-apply window mode after the transition has completed.
    static void ShowGameDestination(wxFrame* destination,wxFrame* menu)
    {
        ContinuePresentationCover cover(menu);
        destination->Show();
        if (menu)
        {
            spellcross_window::Apply(destination);
            destination->Layout();
            destination->Refresh(false);
            destination->Update();
#ifdef _WIN32
            ::RedrawWindow(reinterpret_cast<HWND>(destination->GetHandle()),
                nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
#endif
        }
        destination->Raise();
        spellcross_diag::Log(spellcross_diag::Level::Info,"WINDOW",
            "Game destination shown fullscreen=%d menu_cover=%d",
            int(destination->IsFullScreen()),int(menu!=nullptr));
    }

    struct TacticalCampaignContext
    {
        bool present = false;
        std::string level_def_path;
        std::string strategic_state_json;
        bool pending_valid = false;
        int territory_id = -1;
        int counter_attack_id = 0;
        std::string mission_token;
        std::vector<std::uint64_t> sent_unit_indices;
        std::vector<std::uint32_t> sent_unit_uids;
        SpellMap::MissionLossStats mission_losses;
        std::int32_t tactical_round = 0;
        bool has_camera = false;
        std::int32_t camera_x = 0;
        std::int32_t camera_y = 0;
    };

    static wxBitmap MakeSpellTextBitmap(SpellFont* font, const wxString& text,
        const wxColour& fg, int boxWidth, bool centered)
    {
        if (!font || text.empty() || boxWidth <= 0)
            return wxBitmap();
        const int h = std::max(1, font->GetHeight()) + 4;
        std::vector<uint8_t> mask(static_cast<size_t>(boxWidth) * static_cast<size_t>(h), 0);
        std::string encoded = wstring2stringCP895(text.ToStdWstring());
        const int tw = font->GetTextWidth(encoded);
        const int x = centered ? std::max(0, (boxWidth - tw) / 2) : 0;
        font->Render(mask.data(), mask.data() + mask.size(), boxWidth, x, 1,
            text.ToStdWstring(), 2, 1, SpellFont::RIGHT_DOWN, SpellFont::LEFT);

        wxImage img(boxWidth, h, true);
        img.InitAlpha();
        unsigned char* rgb = img.GetData();
        unsigned char* alpha = img.GetAlpha();
        if (!rgb || !alpha)
            return wxBitmap();
        for (size_t i = 0; i < mask.size(); ++i)
        {
            if (mask[i] == 0)
            {
                alpha[i] = 0;
                continue;
            }
            alpha[i] = 255;
            if (mask[i] == 1)
            {
                rgb[i * 3 + 0] = 0; rgb[i * 3 + 1] = 0; rgb[i * 3 + 2] = 0;
            }
            else
            {
                rgb[i * 3 + 0] = fg.Red();
                rgb[i * 3 + 1] = fg.Green();
                rgb[i * 3 + 2] = fg.Blue();
            }
        }
        return wxBitmap(img);
    }

    static wxBitmap ScaleNearest(const wxBitmap& bmp, double scale)
    {
        if (!bmp.IsOk() || scale <= 0.0 || std::abs(scale - 1.0) < 0.001)
            return bmp;
        wxImage img = bmp.ConvertToImage();
        return wxBitmap(img.Scale(std::max(1, (int)std::lround(img.GetWidth() * scale)),
            std::max(1, (int)std::lround(img.GetHeight() * scale)), wxIMAGE_QUALITY_NEAREST));
    }

    static constexpr char kTacticalContextMarker[] = "\n--SPELLCROSS-STRATEGIC-CONTEXT-V1--\n";
    static constexpr std::uint32_t kTacticalContextMagic = 0x31584353u; // SCX1
    static constexpr std::uint32_t kTacticalContextVersion = 5u;
    // Optional, tagged tail to the v5 context. Earlier readers stop at camera_y.
    static constexpr std::uint32_t kTacticalRoundMarker = 0x31444E52u; // RND1

    template <typename T>
    static bool WriteCtxPod(std::ostream& os, const T& v)
    {
        os.write(reinterpret_cast<const char*>(&v), sizeof(T));
        return static_cast<bool>(os);
    }

    template <typename T>
    static bool ReadCtxPod(std::istream& is, T& v)
    {
        is.read(reinterpret_cast<char*>(&v), sizeof(T));
        return static_cast<bool>(is);
    }

    static bool WriteCtxString(std::ostream& os, const std::string& v)
    {
        const std::uint64_t n = static_cast<std::uint64_t>(v.size());
        if (!WriteCtxPod(os, n)) return false;
        if (n) os.write(v.data(), static_cast<std::streamsize>(n));
        return static_cast<bool>(os);
    }

    static bool ReadCtxString(std::istream& is, std::string& v)
    {
        std::uint64_t n = 0;
        if (!ReadCtxPod(is, n)) return false;
        constexpr std::uint64_t kMaxBlob = 64ull * 1024ull * 1024ull;
        if (n > kMaxBlob) return false;
        v.resize(static_cast<size_t>(n));
        if (n) is.read(v.data(), static_cast<std::streamsize>(n));
        return static_cast<bool>(is);
    }

    static bool AppendTacticalCampaignContext(const std::wstring& path, const TacticalCampaignContext& ctx)
    {
        std::ofstream os(std::filesystem::path(path), std::ios::binary | std::ios::app);
        if (!os) return false;
        os.write(kTacticalContextMarker, sizeof(kTacticalContextMarker) - 1);
        if (!WriteCtxPod(os, kTacticalContextMagic) || !WriteCtxPod(os, kTacticalContextVersion)) return false;
        if (!WriteCtxString(os, ctx.level_def_path)) return false;
        if (!WriteCtxString(os, ctx.strategic_state_json)) return false;
        const std::uint8_t pv = ctx.pending_valid ? 1u : 0u;
        if (!WriteCtxPod(os, pv)) return false;
        const std::int32_t terr = static_cast<std::int32_t>(ctx.territory_id);
        if (!WriteCtxPod(os, terr)) return false;
        if (!WriteCtxString(os, ctx.mission_token)) return false;
        const std::uint64_t count = static_cast<std::uint64_t>(ctx.sent_unit_indices.size());
        if (!WriteCtxPod(os, count)) return false;
        for (std::uint64_t idx : ctx.sent_unit_indices)
            if (!WriteCtxPod(os, idx)) return false;
        const std::uint64_t uidCount = static_cast<std::uint64_t>(ctx.sent_unit_uids.size());
        if (!WriteCtxPod(os, uidCount)) return false;
        for (std::uint32_t uid : ctx.sent_unit_uids)
            if (!WriteCtxPod(os, uid)) return false;
        const int losses[8] = {
            ctx.mission_losses.alliance_light, ctx.mission_losses.alliance_heavy,
            ctx.mission_losses.alliance_air, ctx.mission_losses.alliance_commanders,
            ctx.mission_losses.enemy_light, ctx.mission_losses.enemy_heavy,
            ctx.mission_losses.enemy_air, ctx.mission_losses.enemy_commanders };
        for (int v : losses)
        {
            const std::int32_t x = static_cast<std::int32_t>(v);
            if (!WriteCtxPod(os, x)) return false;
        }
        const std::int32_t attackId = static_cast<std::int32_t>(ctx.counter_attack_id);
        if (!WriteCtxPod(os, attackId)) return false;
        if (!WriteCtxPod(os, ctx.camera_x) || !WriteCtxPod(os, ctx.camera_y)) return false;
        if (!WriteCtxPod(os, kTacticalRoundMarker) || !WriteCtxPod(os, ctx.tactical_round)) return false;
        os.close();
        return !os.fail();
    }

    static bool ReadTacticalCampaignContext(const std::wstring& path, TacticalCampaignContext& ctx)
    {
        ctx = {};
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (!f) return false;
        std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const std::string marker(kTacticalContextMarker, sizeof(kTacticalContextMarker) - 1);
        const size_t pos = all.rfind(marker);
        if (pos == std::string::npos) return false;
        std::istringstream is(all.substr(pos + marker.size()), std::ios::binary);
        std::uint32_t magic = 0, ver = 0;
        if (!ReadCtxPod(is, magic) || !ReadCtxPod(is, ver) ||
            magic != kTacticalContextMagic || ver < 1u || ver > kTacticalContextVersion)
            return false;
        if (!ReadCtxString(is, ctx.level_def_path)) return false;
        if (!ReadCtxString(is, ctx.strategic_state_json)) return false;
        std::uint8_t pv = 0;
        std::int32_t terr = -1;
        if (!ReadCtxPod(is, pv) || !ReadCtxPod(is, terr)) return false;
        ctx.pending_valid = pv != 0;
        ctx.territory_id = static_cast<int>(terr);
        if (!ReadCtxString(is, ctx.mission_token)) return false;
        std::uint64_t count = 0;
        if (!ReadCtxPod(is, count) || count > 100000ull) return false;
        ctx.sent_unit_indices.resize(static_cast<size_t>(count));
        for (std::uint64_t& idx : ctx.sent_unit_indices)
            if (!ReadCtxPod(is, idx)) return false;
        if (ver >= 2u)
        {
            std::uint64_t uidCount = 0;
            if (!ReadCtxPod(is, uidCount) || uidCount > 100000ull) return false;
            ctx.sent_unit_uids.resize(static_cast<size_t>(uidCount));
            for (std::uint32_t& uid : ctx.sent_unit_uids)
                if (!ReadCtxPod(is, uid)) return false;
        }
        if (ver >= 3u)
        {
            std::int32_t losses[8]{};
            for (auto& v : losses)
                if (!ReadCtxPod(is, v)) return false;
            ctx.mission_losses.alliance_light = losses[0];
            ctx.mission_losses.alliance_heavy = losses[1];
            ctx.mission_losses.alliance_air = losses[2];
            ctx.mission_losses.alliance_commanders = losses[3];
            ctx.mission_losses.enemy_light = losses[4];
            ctx.mission_losses.enemy_heavy = losses[5];
            ctx.mission_losses.enemy_air = losses[6];
            ctx.mission_losses.enemy_commanders = losses[7];
        }
        if (ver >= 4u)
        {
            std::int32_t attackId = 0;
            if (!ReadCtxPod(is, attackId) || attackId < 0) return false;
            ctx.counter_attack_id = attackId;
        }
        if (ver >= 5u)
        {
            if (!ReadCtxPod(is, ctx.camera_x) || !ReadCtxPod(is, ctx.camera_y)) return false;
            ctx.has_camera = true;
            // Old saves end here. Unknown rounds remain unknown instead of
            // reporting a fictitious round 1 after loading mid-battle.
            std::uint32_t roundMarker = 0;
            std::int32_t round = 0;
            if (ReadCtxPod(is, roundMarker) && roundMarker == kTacticalRoundMarker &&
                ReadCtxPod(is, round) && round != 0 && round >= -2147483647)
                ctx.tactical_round = round;
        }
        ctx.present = true;
        return true;
    }

} // namespace

using spellcross_main_detail::to_lower;
using spellcross_main_detail::FindSpellDataFile;

static std::string ReadStrategicSaveJsonString(const std::filesystem::path& path, const char* key)
{
    if (!key || !*key)
        return {};

    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    const std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = data.find(needle);
    if (pos == std::string::npos)
        return {};
    pos = data.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return {};
    ++pos;
    while (pos < data.size() && std::isspace(static_cast<unsigned char>(data[pos])))
        ++pos;
    if (pos >= data.size() || data[pos] != '"')
        return {};
    ++pos;

    std::string out;
    bool esc = false;
    for (; pos < data.size(); ++pos)
    {
        const char c = data[pos];
        if (esc)
        {
            switch (c)
            {
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case '\\': out.push_back('\\'); break;
            case '"': out.push_back('"'); break;
            default: out.push_back(c); break;
            }
            esc = false;
        }
        else if (c == '\\')
        {
            esc = true;
        }
        else if (c == '"')
        {
            break;
        }
        else
        {
            out.push_back(c);
        }
    }
    return out;
}

static std::filesystem::path ResolveStrategicLevelDefForSave(
    const std::filesystem::path& savePath, const SpellData* spellData)
{
    namespace fs = std::filesystem;
    std::error_code ec;

    const std::string savedDef = ReadStrategicSaveJsonString(savePath, "level_def");
    if (!savedDef.empty())
    {
        const fs::path exact(savedDef);
        if (fs::exists(exact, ec) && fs::is_regular_file(exact, ec))
            return exact;
        ec.clear();

        const std::string filename = spellcross_save::PortableFileName(savedDef);
        if (!filename.empty())
        {
            const fs::path root = spellData ? fs::path(spellData->spell_data_root) : fs::path();
            const fs::path found = FindSpellDataFile(root, filename);
            if (!found.empty())
                return found;
        }
    }

    // Current strategic slots live in save/strategic/level_XX/slot_YY.json.
    // Older saves may not carry level_def, so the stable directory name itself
    // is enough to recover LEVEL_XX.DEF from the configured Spellcross data.
    std::string levelKey = to_lower(savePath.parent_path().filename().string());
    if (levelKey.rfind("level_", 0) == 0 || levelKey.rfind("level-", 0) == 0)
    {
        std::replace(levelKey.begin(), levelKey.end(), '-', '_');
        std::string candidate = levelKey + ".def";
        const fs::path root = spellData ? fs::path(spellData->spell_data_root) : fs::path();
        const fs::path found = FindSpellDataFile(root, candidate);
        if (!found.empty())
            return found;
    }

    // Compatibility with the old development layout where JSON and LEVEL DEF
    // were kept next to each other.
    const fs::path dir = savePath.parent_path();
    if (!dir.empty() && fs::exists(dir, ec) && fs::is_directory(dir, ec))
    {
        std::vector<fs::path> defs;
        for (const auto& de : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
        {
            if (ec) { ec.clear(); break; }
            if (!de.is_regular_file(ec) || ec) { ec.clear(); continue; }
            if (to_lower(de.path().extension().string()) == ".def")
                defs.push_back(de.path());
        }
        if (!defs.empty())
        {
            std::sort(defs.begin(), defs.end());
            auto it = std::find_if(defs.begin(), defs.end(), [](const fs::path& pp)
            {
                return to_lower(pp.filename().string()).find("level") != std::string::npos;
            });
            return it != defs.end() ? *it : defs.front();
        }
    }

    return {};
}

static bool OpenStrategicSaveFromPath(MainFrame* main, const std::filesystem::path& savePath, wxWindow* dialogOwner = nullptr,wxFrame* menu = nullptr)
{
    if (!main)
        return false;

    if (!dialogOwner) dialogOwner = main;
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(savePath, ec) || !fs::is_regular_file(savePath, ec))
    {
        wxMessageBox("The selected strategic save does not exist.", "Load game",
            wxOK | wxICON_ERROR, dialogOwner);
        return false;
    }

    const bool originalBigMap =
        to_lower(savePath.extension().string()) == ".sav";

    fs::path defPath;
    if (originalBigMap)
    {
        int levelNumber = -1;
        std::string importError;
        if (!StrategicLevelFrame::PeekOriginalBigMapLevel(savePath, levelNumber, &importError))
        {
            wxMessageBox(
                "The selected file is not a valid original BIG_MAP.SAV.\n\n" +
                wxString::FromUTF8(importError),
                "Load original strategic game", wxOK | wxICON_ERROR, dialogOwner);
            return false;
        }

        char levelDefName[32] = {};
        std::snprintf(levelDefName, sizeof(levelDefName), "LEVEL_%02d.DEF", levelNumber);
        const fs::path root = main->spell_data
            ? fs::path(main->spell_data->spell_data_root) : fs::path();
        defPath = FindSpellDataFile(root, levelDefName);
        if (defPath.empty())
        {
            wxMessageBox(
                wxString::Format(
                    "BIG_MAP.SAV is from strategic level %d, but %s could not be located in the configured Spellcross data.",
                    levelNumber, wxString::FromUTF8(levelDefName).c_str()),
                "Load original strategic game", wxOK | wxICON_ERROR, dialogOwner);
            return false;
        }
    }
    else
    {
        defPath = ResolveStrategicLevelDefForSave(savePath, main->spell_data);
        if (defPath.empty())
        {
            wxMessageBox(
                "The strategic save was found, but its LEVEL_XX.DEF could not be located.\n\n"
                "The loader checked the level_def stored in the save, the configured Spellcross data, "
                "the save/strategic/level_XX directory name and the save folder itself.",
                "Load strategic game", wxOK | wxICON_ERROR, dialogOwner);
            return false;
        }
    }

    LevelData lvl;
    std::string err;
    LevelLoader loader;
    if (!loader.LoadLevelDef(defPath.string(), lvl, &err))
    {
        wxMessageBox("Failed to load strategic LEVEL DEF:\n" + err,
            "Load strategic game", wxOK | wxICON_ERROR, dialogOwner);
        return false;
    }

    // skipAutosave=true is essential: the explicitly selected save is the
    // authoritative state. Do not let the constructor silently substitute the
    // level autosave before we apply it.
    auto* win = new StrategicLevelFrame(main, lvl, /*skipAutosave=*/true);
    std::string importWarning;
    const bool loaded = originalBigMap
        ? win->LoadOriginalBigMapSaveFromPath(savePath, &importWarning)
        : win->LoadStrategicStateFromPath(savePath);
    if (!loaded)
    {
        win->Destroy();
        wxMessageBox(
            originalBigMap
                ? "The selected BIG_MAP.SAV could not be imported for the resolved LEVEL DEF."
                : "The selected file is not a valid strategic save for the resolved LEVEL DEF.",
            "Load strategic game", wxOK | wxICON_ERROR, dialogOwner);
        return false;
    }

    win->TryLoadBackground();
    win->CheckTimeouts();
    win->RefreshUI();
    win->SetOriginalStrategicUi(true);

    StrategicLevelFrame* old = main->m_strategicLevel;
    main->m_strategicLevel = win;
    if (old && old != win)
        old->Destroy();

    main->HideTacticalWindow();
    ShowGameDestination(win,menu);

    if (originalBigMap && !importWarning.empty())
    {
        wxMessageBox(wxString::FromUTF8(importWarning),
            "Original save imported", wxOK | wxICON_INFORMATION, win);
    }
    return true;
}


static wxString BuildSpellcrossWindowTitle(SpellMap* map);

bool MainFrame::LoadMapFromDefPath(const std::wstring& def_path, const std::vector<LevelData::PlayerUnitAdd>& player_units)
{
    CloseTacticalUnitInfo();
    const auto map_name = std::filesystem::path(def_path).filename().string();
    spellcross_diag::Log(spellcross_diag::Level::Info, "MAP",
        "Loading mission=%s deployed_companies=%llu", map_name.c_str(),
        static_cast<unsigned long long>(player_units.size()));
    if (!spell_map || !spell_data)
        return false;

    // A newly loaded battle owns a new result lifecycle.
    ResetDeploymentUI();
    m_mission_earned_units.clear();

    wstring path = def_path;
    if (spell_map->Load(path, spell_data))
    {
        spellcross_diag::Log(spellcross_diag::Level::Error, "MAP",
            "Loading failed mission=%s reason=%s", map_name.c_str(), spell_map->GetLastError().c_str());
        wxMessageBox(string_format("Loading Spellcross map file failed with error:\n%s", spell_map->GetLastError().c_str()), "Error", wxOK | wxICON_ERROR, this);
        return false;
    }

    SetTitle(BuildSpellcrossWindowTitle(spell_map));
    spell_map->SetGamma(spellcross_display::Current().gamma);

    wxCommandEvent dummy;
    OnViewLayer(dummy);

    Refresh();

    if (player_units.empty())
        return true;

    if (spell_map->start.empty())
    {
        wxMessageBox("No start positions found (layer 6).", "Launch", wxOK | wxICON_WARNING, this);
        return true;
    }

    size_t start_idx = 0;
    MapUnit* first_deployed_player_unit = nullptr;
    for (const auto& entry : player_units)
    {
        int count = std::max(0, entry.count);
        for (int i = 0; i < count; ++i)
        {
            SpellUnitRec* unit_rec = spell_data->units ? spell_data->units->GetUnit(entry.unit_id) : nullptr;
            if (!unit_rec)
                continue;

            MapUnit* unit = new MapUnit(spell_map);
            unit->unit = unit_rec;
            unit->coor = spell_map->start[start_idx % spell_map->start.size()];
            spellcross_company::ApplyTacticalIdentity(*unit, entry);
            unit->behave = MapUnitType::NormalUnit;
            unit->is_enemy = 0;
            unit->experience = std::max(0, entry.experience);
            unit->experience_level = std::clamp(entry.experience_level, 1, 12);
            unit->experience_init = unit->experience_level;

            // Preserve strategic hierarchy identity in the tactical battle.
            // The original HUD shrinks the unit status plate for formation
            // members, prints the one-digit formation number, marks the unit
            // carrying a commander, and shows WM_FORM0/1/2 in unit info.
            unit->strategic_uid = entry.strategic_uid;
            unit->formation_id = entry.formation_id;
            unit->formation_commander_mask = entry.formation_commander_mask;
            unit->commander_id = entry.formation_level > 0 ? entry.formation_id : 0;
            unit->is_commander = entry.formation_commander_mask != 0 ? 1 : (entry.carries_commander ? 1 : 0);
            unit->formation_level = entry.formation_level;
            unit->formation_attack_bonus = entry.formation_attack_bonus;
            unit->formation_defence_bonus = entry.formation_defence_bonus;
            unit->upgrade_move_bonus = entry.upgrade_move_bonus;
            unit->upgrade_defence_bonus = entry.upgrade_defence_bonus;
            unit->upgrade_attack_bonus = entry.upgrade_attack_bonus;
            unit->upgrade_attack_count_bonus = entry.upgrade_attack_count_bonus;
            unit->upgrade_range_bonus = entry.upgrade_range_bonus;
            unit->ResetAP();
            // entry.health is percentage (0-100), convert to actual man count based on unit_rec->cnt
            if (entry.health > 0 && entry.health <= 100)
            {
                if (unit_rec->isSingleMan())
                {
                    unit->man = 1;
                    unit->damage_remainder = std::clamp((100 - entry.health) * 10, 0, 999);
                }
                else
                {
                    unit->man = std::max(1, (unit_rec->cnt * entry.health + 50) / 100);
                    unit->damage_remainder = 0;
                }
            }
            else
            {
                unit->man = unit_rec->cnt;
                unit->damage_remainder = 0;
            }
            unit->wounded = 0;

            // The DOS player placed these companies one at a time. Keep
            // this unit OFF the tactical map until the player picks a START
            // square, so it cannot render, count as vision, or block a tile.
            m_deployment_units.push_back(unit);
            m_deployment_placed.push_back(false);
            m_deployment_requested = true;
            if (!first_deployed_player_unit)
                first_deployed_player_unit = unit;
            start_idx++;
        }
    }

    spell_map->SortUnits();
    spell_map->RecalculateTacticalFormations();
    spell_map->InvalidateUnitsView();

    // A strategic attack should open on the deployed Alliance force, not on
    // the map origin or an enemy that happened to be first in the DEF unit list.
    // Camera will move to the densest START cluster after ShowTacticalWindow.

    return true;
}


bool MainFrame::LoadGeneratedStrategicBattleFromDtaPath(const std::wstring& dta_path,
    const std::vector<LevelData::PlayerUnitAdd>& player_units,
    const std::vector<int>& enemy_unit_ids, int enemy_level_min, int enemy_level_max)
{
    CloseTacticalUnitInfo();
    if (!spell_map || !spell_data || dta_path.empty())
        return false;

    ResetDeploymentUI();
    m_mission_earned_units.clear();

    // Starting/recaptured territories in the original campaign intentionally
    // have only Mxx_yy.DTA.  Their defence/recapture battle was generated by
    // the DOS strategic layer, so looking for Mxx_yy.DEF is wrong.  Load the
    // base battlefield and reconstruct the small amount of runtime mission
    // data the tactical engine needs: deployment squares, occupiers and the
    // DestroyAllUnits objective.
    std::wstring path = dta_path;
    if (spell_map->Load(path, spell_data))
    {
        wxMessageBox(string_format("Loading Spellcross map DTA file failed with error:\n%s",
            spell_map->GetLastError().c_str()), "Launch", wxOK | wxICON_ERROR, this);
        return false;
    }

    if (spell_map->x_size <= 0 || spell_map->y_size <= 0)
        return false;

    SetTitle(BuildSpellcrossWindowTitle(spell_map));
    spell_map->SetGamma(spellcross_display::Current().gamma);

    wxCommandEvent dummy;
    OnViewLayer(dummy);

    Refresh();

    // DOS random/counter-attack battles use the deployment crosses authored
    // in the battlefield DTA's L6 (Alliance counter-attack positions).
    // Do not synthesize deployment squares from terrain: a sparse passable
    // band can expose fewer crosses than the campaign roster and deadlock
    // FinishDeployment(), while scattered crosses alter the original layout.
    if (spell_map->counter_attack_post_player.empty())
    {
        wxMessageBox("This battlefield has no authored Alliance counter-attack "
                     "deployment positions (DTA layer L6).",
                     "Launch", wxOK | wxICON_ERROR, this);
        return false;
    }
    spell_map->start = spell_map->counter_attack_post_player;

    auto tile_ok = [&](int x, int y, bool strict) -> bool
    {
        // The battle is constructed before game_mode is enabled. Apply
        // the *same* navigation rules now that the runtime pathfinder uses
        // once tactical combat starts (including retail map margins).
        if (!spell_map->IsTacticalMovementTile(MapXY(x, y), true))
            return false;
        const uint8_t flags = spell_map->tiles[static_cast<size_t>(y * spell_map->x_size + x)].flags;
        if (strict)
            return flags == 0x00;
        // 0x60/0x90 are the two special terrain cases accepted by some land
        // movement classes. PlaceUnit() still performs the authoritative check
        // for the concrete unit and searches nearby when necessary.
        return flags == 0x00 || flags == 0x60 || flags == 0x90;
    };

    auto collect_band = [&](bool playerSide, bool strict) -> std::vector<MapXY>
    {
        std::vector<MapXY> out;
        const int yMargin = std::max(1, spell_map->y_size / 20);
        const int xMargin = std::max(1, spell_map->x_size / 12);
        const int band = std::max(4, spell_map->y_size / 4);
        const int yBegin = playerSide
            ? std::max(yMargin, spell_map->y_size - yMargin - band)
            : yMargin;
        const int yEnd = playerSide
            ? std::max(yBegin + 1, spell_map->y_size - yMargin)
            : std::min(spell_map->y_size - yMargin, yMargin + band);

        for (int y = yBegin; y < yEnd; ++y)
        {
            for (int x = xMargin; x < spell_map->x_size - xMargin; ++x)
            {
                if (tile_ok(x, y, strict))
                    out.emplace_back(x, y);
            }
        }
        return out;
    };

    auto spread_pick = [](const std::vector<MapXY>& candidates, size_t wanted) -> std::vector<MapXY>
    {
        std::vector<MapXY> out;
        if (candidates.empty() || wanted == 0)
            return out;
        wanted = std::min(wanted, candidates.size());
        out.reserve(wanted);
        for (size_t i = 0; i < wanted; ++i)
        {
            const size_t idx = ((i + 1) * candidates.size()) / (wanted + 1);
            out.push_back(candidates[std::min(idx, candidates.size() - 1)]);
        }
        return out;
    };

    // Enemy L5 posts are authored per DTA battlefield. In M08_17/M08_18
    // the Alliance L6 deployment is in the NORTH, while in M08_04 it is
    // on the EAST; a blanket "spawn enemies in the north" can put both
    // armies on the same side and break contact/response (#163).
    // Custom maps without L5 still get an opposite-side fallback.
    double playerMeanY = spell_map->y_size / 2.0;
    if (!spell_map->start.empty())
    {
        double sumY = 0.0;
        for (const MapXY& startPos : spell_map->start)
            sumY += startPos.y;
        playerMeanY = sumY / static_cast<double>(spell_map->start.size());
    }
    const bool fallbackEnemiesAtBottom = playerMeanY < spell_map->y_size / 2.0;
    std::vector<MapXY> fallbackCandidates = collect_band(fallbackEnemiesAtBottom, true);
    if (fallbackCandidates.empty())
        fallbackCandidates = collect_band(fallbackEnemiesAtBottom, false);
    const auto fallbackSeeds = spread_pick(fallbackCandidates,
        std::max<size_t>(1, enemy_unit_ids.size()));
    const std::vector<MapXY> enemySeeds = spellcross_strategy::ChooseGeneratedEnemySeeds(
        spell_map->counter_attack_post_enemy, fallbackSeeds,
        [&](const MapXY& seed)
        {
            return seed.IsSelected() && seed.x >= 0 && seed.y >= 0 &&
                seed.x < spell_map->x_size && seed.y < spell_map->y_size &&
                spell_map->IsTacticalMovementTile(seed, true);
        });

    if (enemySeeds.empty())
    {
        wxMessageBox("This DTA battlefield has neither usable authored Other Side "
                     "posts (L5) nor a legal fallback deployment area.",
                     "Launch", wxOK | wxICON_ERROR, this);
        return false;
    }

    // Recreate the random/counter-attack mission objective used by the DOS
    // generated battle: destroy every Other Side company on the map.
    if (spell_map->events)
    {
        auto* objective = new SpellMapEventRec(spell_map);
        objective->SetType(SpellMapEventRec::EvtTypes::EVT_DESTROY_ALL);
        objective->is_objective = true;
        objective->probability = 100;
        objective->label = L"Destroy all enemies";
        spell_map->events->AddEvent(objective);
    }

    // Place Other Side occupiers first, well away from the Alliance deployment
    // band. PlaceUnit() is deliberately used instead of trusting a raw tile: it
    // resolves local terrain restrictions for walkers, hover units and air units.
    size_t enemySeedIndex = 0;
    // DOS FUN_00085550: AttackFlags arguments 3/4 bound the shared base
    // rank and each company's additional random 0..2 levels.
    enemy_level_min = std::clamp(enemy_level_min, 1, 12);
    enemy_level_max = std::clamp(enemy_level_max, enemy_level_min, 12);
    const int baseEnemyLevel = std::max(enemy_level_min,
        enemy_level_min + std::rand() % (enemy_level_max - enemy_level_min + 1) - 1);
    for (int unitId : enemy_unit_ids)
    {
        SpellUnitRec* unitRec = spell_data->units ? spell_data->units->GetUnit(unitId) : nullptr;
        if (!unitRec)
            continue;

        MapUnit* unit = new MapUnit(spell_map);
        unit->unit = unitRec;
        unit->coor = enemySeeds[enemySeedIndex % enemySeeds.size()];
        unit->spec_type = MapUnitType::EnemyUnit;
        unit->behave = MapUnitType::NormalUnit;
        unit->is_enemy = 1;
        unit->is_active = 1;
        unit->InitExperience(std::min(enemy_level_max, baseEnemyLevel + std::rand() % 3));
        unit->man = std::max(1, unitRec->cnt);
        unit->wounded = 0;
        unit->morale = 100.0;
        unit->ResetAP();

        // PlaceUnit may shift an occupied seed: its search must remain within
        // the very same navigable area, or a new unit can become stranded.
        if (spell_map->PlaceUnit(unit, true))
        {
            delete unit;
            continue;
        }
        spell_map->AssignUnitID(unit);
        ++enemySeedIndex;
    }

    if (enemySeedIndex == 0)
    {
        wxMessageBox("No valid Other Side units could be created for this generated battle.",
            "Launch", wxOK | wxICON_ERROR, this);
        return false;
    }

    // Deploy the selected permanent Alliance companies exactly the same way as
    // normal DEF missions, including strategic UID / formation / upgrade data.
    size_t start_idx = 0;
    MapUnit* first_deployed_player_unit = nullptr;
    for (const auto& entry : player_units)
    {
        const int count = std::max(0, entry.count);
        for (int i = 0; i < count; ++i)
        {
            SpellUnitRec* unit_rec = spell_data->units ? spell_data->units->GetUnit(entry.unit_id) : nullptr;
            if (!unit_rec)
                continue;

            MapUnit* unit = new MapUnit(spell_map);
            unit->unit = unit_rec;
            unit->coor = spell_map->start[start_idx % spell_map->start.size()];
            spellcross_company::ApplyTacticalIdentity(*unit, entry);
            unit->behave = MapUnitType::NormalUnit;
            unit->is_enemy = 0;
            unit->experience = std::max(0, entry.experience);
            unit->experience_level = std::clamp(entry.experience_level, 1, 12);
            unit->experience_init = unit->experience_level;
            unit->strategic_uid = entry.strategic_uid;
            unit->formation_id = entry.formation_id;
            unit->formation_commander_mask = entry.formation_commander_mask;
            unit->commander_id = entry.formation_level > 0 ? entry.formation_id : 0;
            unit->is_commander = entry.formation_commander_mask != 0 ? 1 : (entry.carries_commander ? 1 : 0);
            unit->formation_level = entry.formation_level;
            unit->formation_attack_bonus = entry.formation_attack_bonus;
            unit->formation_defence_bonus = entry.formation_defence_bonus;
            unit->upgrade_move_bonus = entry.upgrade_move_bonus;
            unit->upgrade_defence_bonus = entry.upgrade_defence_bonus;
            unit->upgrade_attack_bonus = entry.upgrade_attack_bonus;
            unit->upgrade_attack_count_bonus = entry.upgrade_attack_count_bonus;
            unit->upgrade_range_bonus = entry.upgrade_range_bonus;
            unit->ResetAP();
            if (entry.health > 0 && entry.health <= 100)
            {
                if (unit_rec->isSingleMan())
                {
                    unit->man = 1;
                    unit->damage_remainder = std::clamp((100 - entry.health) * 10, 0, 999);
                }
                else
                {
                    unit->man = std::max(1, (unit_rec->cnt * entry.health + 50) / 100);
                    unit->damage_remainder = 0;
                }
            }
            else
            {
                unit->man = unit_rec->cnt;
                unit->damage_remainder = 0;
            }
            unit->wounded = 0;

            // The DOS player placed these companies one at a time. Keep
            // this unit OFF the tactical map until the player picks a START
            // square, so it cannot render, count as vision, or block a tile.
            m_deployment_units.push_back(unit);
            m_deployment_placed.push_back(false);
            m_deployment_requested = true;
            if (!first_deployed_player_unit)
                first_deployed_player_unit = unit;
            ++start_idx;
        }
    }

    if (spell_map->events)
        spell_map->events->ResetEvents();
    spell_map->SortUnits();
    spell_map->RecalculateTacticalFormations();
    spell_map->InvalidateUnitsView();

    // Camera will move to the densest START cluster after ShowTacticalWindow.

    return first_deployed_player_unit != nullptr;
}

// File > Load custom map: treat a user-provided DEF as a standalone tactical
// mission (not a strategic LEVEL_XX.DEF). The normal mission loader resolves
// its referenced DTA, scripts, event units and sidecar resources.
void MainFrame::OnLoadCustomMap(wxCommandEvent&)
{
    namespace fs = std::filesystem;
    if (!spell_map || !spell_data)
        return;

    fs::path start = fs::current_path() / "temp";
    std::error_code ec;
    if (spell_map->IsLoaded())
    {
        const fs::path previous(spell_map->GetTopPath());
        if (!previous.empty() && fs::is_directory(previous.parent_path(), ec))
            start = previous.parent_path();
    }
    ec.clear();
    if (!fs::is_directory(start, ec))
        start = fs::current_path();

    wxFileDialog dialog(this, "Load custom Spellcross tactical mission",
        wxString(start.wstring()), wxEmptyString,
        "Spellcross tactical mission (*.def)|*.def",
        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK)
        return;

    const fs::path path(dialog.GetPath().ToStdWstring());
    if (!fs::is_regular_file(path, ec) || ec ||
        to_lower(path.extension().string()) != ".def")
    {
        wxMessageBox("Please select a valid tactical mission .DEF file.",
            "Load custom map", wxOK | wxICON_WARNING, this);
        return;
    }

    if (spell_map->IsLoaded() && spell_map->isGameMode())
    {
        wxMessageDialog confirm(this,
            "Replace the current tactical battle with the selected custom map?\n\n"
            "Unsaved progress in the current battle will be lost.\n"
            "Would you like to save it first?",
            "Load custom map", wxYES_NO | wxCANCEL | wxICON_QUESTION);
        confirm.SetYesNoCancelLabels("Save and load", "Load without saving", "Cancel");
        const int choice = confirm.ShowModal();
        if (choice != wxID_YES && choice != wxID_NO)
            return;
        if (choice == wxID_YES && !ShowUnifiedSaveGameDialog(this))
            return;
    }

    // Loading the custom map intentionally detaches from the campaign.
    // Destroy its strategic frame only after the new DEF is accepted.
    if (!LoadMapFromDefPath(path.wstring(), {}))
        return;

    if (m_strategicLevel)
    {
        auto* old = m_strategicLevel;
        m_strategicLevel = nullptr;
        old->Hide();
        old->Destroy();
    }

    m_mission_end_flow = false;
    m_mission_result_pending_show = false;
    m_mission_result_visible = false;
    m_mission_result_stage = MissionResultStage::None;
    m_mission_end_req = SpellMap::MissionEndRequest();
    m_mainMenuReturnToTactical = false;

    StartTacticalGame(); // mission start events, HUD and view ranges
    ShowTacticalWindow();
}




wxIMPLEMENT_APP(MyApp);
// Main tactical/game window title. Keep the application identity clean and,
// when a map is loaded, show the current mission/map name instead of the old
// editor-era title.
static wxString BuildSpellcrossWindowTitle(SpellMap* map)
{
    wxString title = "Spellcross v" SPELLCROSS_RELEASE_LABEL;
    if (!map || !map->IsLoaded())
        return title;

    const std::filesystem::path topPath = map->GetTopPath();
    if (topPath.empty())
        return title;

    const std::wstring stem = topPath.stem().wstring();
    if (!stem.empty())
        title += " - " + wxString(stem.c_str());
    return title;
}

MainFrame::~MainFrame()
{
    ReleaseTacticalCursorClip();
}

// Main panel init
MainFrame::MainFrame(SpellMap* map, SpellData* spelldata):wxFrame(NULL, wxID_ANY, "Spellcross", wxDefaultPosition, wxSize(1600,1000))
{
    spellcross_app::ApplyWindowIcon(this);
    // store local reference to initial map and data
    spell_map = map;
    spell_data = spelldata;
    // Reassert the language before building the tactical menu bar. The
    // independent main-menu window uses the same catalog and source edition.
    spellcross_ui_locale::SetLanguageFromEdition(
        spell_data && spell_data->units && spell_data->units->IsEnglish());
    SetTitle(BuildSpellcrossWindowTitle(spell_map));

    // subforms
    form_unit_opts = NULL;
    form_message = NULL;
    form_video_box = NULL;
    form_map_options = NULL;
    form_midi = NULL;
    form_minimap = NULL;
    form_units_list = NULL;
    form_mmenu = NULL;
        
    wxMenu* menuFile = new wxMenu;
    menuFile->Append(ID_LoadCustomMap, spellcross_ui_locale::Tr("menu.load_custom_map", "Load &custom map...\tCtrl+Alt+O"));
    menuFile->Append(ID_MainMenu, spellcross_ui_locale::Tr("menu.main", "Main &menu\tCtrl+M"));
    menuFile->AppendSeparator();
    wxMenuItem* miLoadStrategic = menuFile->Append(wxID_ANY, spellcross_ui_locale::Tr("menu.load_strategic", "Load &strategic game...\tCtrl+Alt+L"));
    menuFile->Append(wxID_EXIT, spellcross_ui_locale::Tr("menu.exit", "E&xit"));
    wxMenu* menuGame = new wxMenu;
    menuGame->Append(ID_mmSaveGameState, spellcross_ui_locale::Tr("menu.save_game", "Save game state...\tCtrl+Shift+S"));
    menuGame->Append(ID_mmLoadGameState, spellcross_ui_locale::Tr("menu.load_game", "Load game state...\tCtrl+Shift+L"));
    menuGame->Append(ID_mmOpenMapEditor, spellcross_ui_locale::Tr("menu.open_editor", "Open mission in Map Editor..."));
    menuGame->AppendSeparator();
    menuGame->Append(ID_mmResetViewMap, spellcross_ui_locale::Tr("menu.reset_view", "Reset view map"));
    menuGame->Append(ID_mmUnitViewMode, spellcross_ui_locale::Tr("menu.range", "View unit move/attack range (Space)"));

    menuGame->AppendCheckItem(ID_TacticalInfoPanel,
        spellcross_ui_locale::Tr("menu.tactical_info", "Tactical information (I)"));
    menuGame->Check(ID_TacticalInfoPanel, m_tacticalInfoVisible);
    // The top-level tactical menu exposes the same commands as the compact
    // panel, even when the panel is hidden.
    auto* menuUnits = new wxMenu;
    menuUnits->AppendCheckItem(ID_QuickUnitPanel,
        spellcross_ui_locale::Tr("menu.quick_units", "Quick unit selection") + "\tCtrl+U");
    menuUnits->Check(ID_QuickUnitPanel, m_quickUnitPanelVisible);
    menuUnits->AppendSeparator();
    const wxString quickCommands[] = {
        spellcross_ui_locale::Tr("quick_units.menu.infantry", "Infantry"),
        spellcross_ui_locale::Tr("quick_units.menu.apc", "Armored personnel carriers"),
        spellcross_ui_locale::Tr("quick_units.menu.tanks", "Tanks"),
        spellcross_ui_locale::Tr("quick_units.menu.artillery", "Artillery"),
        spellcross_ui_locale::Tr("quick_units.menu.aa", "Anti-air units"),
        spellcross_ui_locale::Tr("quick_units.menu.radar", "Radars"),
        spellcross_ui_locale::Tr("quick_units.menu.air", "Air units"),
        spellcross_ui_locale::Tr("quick_units.menu.other", "Other units"),
        spellcross_ui_locale::Tr("quick_units.menu.all", "All units"),
        spellcross_ui_locale::Tr("quick_units.menu.same", "Same type as selected unit"),
        spellcross_ui_locale::Tr("quick_units.menu.scout", "Scout")
    };
    static_assert(sizeof(quickCommands) / sizeof(quickCommands[0]) ==
        spellcross_tactical::QuickSelectionCount, "Quick command menu size");
    static_assert(ID_QuickSelectLast - ID_QuickSelectFirst + 1 ==
        spellcross_tactical::QuickSelectionCount, "Quick command ID range");
    for (int i = 0; i < spellcross_tactical::QuickSelectionCount; ++i)
    {
        if (i == 8) menuUnits->AppendSeparator();
        menuUnits->Append(ID_QuickSelectFirst + i, quickCommands[i]);
    }

    menuUnits->Append(ID_QuickHeal,
        spellcross_ui_locale::Tr("quick_units.menu.heal", "Heal selected units"));

    auto* menuGroupActions = new wxMenu;
    const wxString groupActions[] = {
        spellcross_ui_locale::Tr("quick_units.action.deploy", "Deploy"),
        spellcross_ui_locale::Tr("quick_units.action.undeploy", "Undeploy"),
        spellcross_ui_locale::Tr("quick_units.action.takeoff", "Take off"),
        spellcross_ui_locale::Tr("quick_units.action.land", "Land"),
        spellcross_ui_locale::Tr("quick_units.action.radar_on", "Radar on"),
        spellcross_ui_locale::Tr("quick_units.action.radar_off", "Radar off"),
        spellcross_ui_locale::Tr("quick_units.action.turret_up", "Turret up"),
        spellcross_ui_locale::Tr("quick_units.action.turret_down", "Turret down")
    };
    for (int i = 0; i < 8; ++i)
        menuGroupActions->Append(ID_QuickActionFirst + i, groupActions[i]);
    menuUnits->AppendSeparator();
    menuUnits->AppendSubMenu(menuGroupActions,
        spellcross_ui_locale::Tr("quick_units.actions", "Group actions"));

    // Help menu
    wxMenu* menuHelp = spellcross_help::BuildMenu();

    // Options menu (accessible in game mode too)
    wxMenu* menuOptions = new wxMenu;
    menuOptions->Append(ID_OptionsAudio, spellcross_ui_locale::Tr("menu.audio", "&Audio..."), spellcross_ui_locale::Tr("menu.audio_help", "Audio volume settings"));
    menuOptions->Append(ID_OptionsScreen, spellcross_ui_locale::Tr("menu.screen", "&Screen..."), spellcross_ui_locale::Tr("menu.screen_help", "Brightness settings"));
    auto* menuDifficulty = new wxMenu;
    const bool englishDifficultyMenu = spell_data && spell_data->units && spell_data->units->IsEnglish();
    // Original Czech UI: Easy / Normal / Hard.  Original English UI contains
    // only two DIFF entries; its selector maps them to engine modes 1/2, i.e.
    // Normal / Hard.
    if(!englishDifficultyMenu)
        menuDifficulty->AppendRadioItem(ID_OptionsDifficultyEasy, spellcross_ui_locale::Tr("menu.easy", "&Easy"));
    menuDifficulty->AppendRadioItem(ID_OptionsDifficultyNormal, spellcross_ui_locale::Tr("menu.normal", "&Normal"));
    menuDifficulty->AppendRadioItem(ID_OptionsDifficultyHard, spellcross_ui_locale::Tr("menu.hard", "&Hard"));
    menuOptions->AppendSubMenu(menuDifficulty, spellcross_ui_locale::Tr("menu.difficulty", "Game &Difficulty"));
    auto* menuReaction = new wxMenu;
    menuReaction->AppendRadioItem(ID_OptionsReactionOriginal,
        spellcross_ui_locale::Tr("menu.reaction_original", "&Original"));
    menuReaction->AppendRadioItem(ID_OptionsReactionEnhanced,
        spellcross_ui_locale::Tr("menu.reaction_enhanced", "&Enhanced"));
    menuOptions->AppendSubMenu(menuReaction,
        spellcross_ui_locale::Tr("menu.reaction_fire", "Defensive &fire"),
        spellcross_ui_locale::Tr("menu.reaction_fire_help",
            "Original: first shared contact. Enhanced: one initiative chance per eligible shooter when the target first enters legal firing range."));
	menuOptions->AppendCheckItem(ID_OptionsBoxSelection,
		spellcross_ui_locale::Tr("menu.box_selection", "Drag-select unit &groups"),
		spellcross_ui_locale::Tr("menu.box_selection_help", "Enable temporary unit groups selected by dragging the left mouse button"));
	menuOptions->Check(ID_OptionsBoxSelection, spell_map && spell_map->IsBoxSelectionEnabled());
    menuOptions->AppendCheckItem(ID_OptionsConfineCursor,
        spellcross_ui_locale::Tr("menu.confine_cursor", "Keep cursor inside game window") + "\tCtrl+X",
        spellcross_ui_locale::Tr("menu.confine_cursor_help", "Restrict the pointer to the active tactical game window; Alt+Tab releases it"));
    menuOptions->Check(ID_OptionsConfineCursor, m_confineTacticalCursor);
    menuOptions->AppendCheckItem(ID_OptionsAutoDeploy,
        spellcross_ui_locale::Tr("menu.autodeploy", "&Autodeploy"),
        spellcross_ui_locale::Tr("menu.autodeploy_help",
            "Automatically place companies on legal START squares at mission start"));
    menuOptions->Check(ID_OptionsAutoDeploy, spellcross_autodeploy::Enabled());

    spellcross_window::AddFullscreen(menuOptions);

    // Main menu
    wxMenuBar* menuBar = new wxMenuBar;    
    menuBar->Append(menuFile, spellcross_ui_locale::Tr("menu.file", "&File"));
    menuBar->Append(menuGame, spellcross_ui_locale::Tr("menu.game", "&Game"));
    menuBar->Append(menuOptions, spellcross_ui_locale::Tr("menu.options", "&Options"));
    menuBar->Append(menuUnits, spellcross_ui_locale::Tr("menu.quick_unit_commands", "Units"));
    menuBar->Append(menuHelp, spellcross_ui_locale::Tr("menu.help", "&Help"));
    spellcross_menu::Install(this, menuBar);
    spellcross_help::BindControls(this);
    SetBackgroundColour(spellcross_menu::Background());
    
    CreateStatusBar(8);
    const int ss_w[] = {45,45,45,60,100,100,100,-1};
    SetStatusWidths(8,ss_w);
    SetStatusText("");
      
    // tick timer
    m_timer.SetOwner(this);
    this->Connect(wxEVT_TIMER,wxTimerEventHandler(MainFrame::OnTimer),NULL,this);
    m_timer.Start(10);

    // main sizer 
    sizer = new wxBoxSizer(wxVERTICAL); 
    this->SetSizeHints(wxDefaultSize,wxDefaultSize);

    // make and attach render canvas
    canvas = new wxPanel(this,ID_Canvas,wxDefaultPosition,wxDefaultSize,wxTAB_TRAVERSAL | wxBORDER_NONE);
    canvas->SetBackgroundColour(spellcross_menu::Background());
    sizer->Add(canvas,1,wxEXPAND|wxALL,1);
    canvas->SetBackgroundStyle(wxBG_STYLE_PAINT);
    canvas->SetDoubleBuffered(true);
    

    canvas->Bind(wxEVT_CLOSE_WINDOW,&MainFrame::OnClose,this);
    canvas->Bind(wxEVT_PAINT,&MainFrame::OnPaintCanvas,this);
    canvas->Bind(wxEVT_RIGHT_DOWN,&MainFrame::OnCanvasRMouse,this);
    canvas->Bind(wxEVT_RIGHT_UP,&MainFrame::OnCanvasRMouse,this);
    
    

    canvas->Bind(wxEVT_MOTION,&MainFrame::OnCanvasMouseMove,this);
    canvas->Bind(wxEVT_LEAVE_WINDOW,&MainFrame::OnCanvasMouseLeave,this);
    canvas->Bind(wxEVT_ENTER_WINDOW,&MainFrame::OnCanvasMouseEnter,this);
    canvas->Bind(wxEVT_MOUSEWHEEL,&MainFrame::OnCanvasMouseWheel,this);
	canvas->Bind(wxEVT_MOUSE_CAPTURE_LOST,&MainFrame::OnCanvasMouseCaptureLost,this);
    // Fullscreen/window transitions may drop mouse-up messages. Clean up
    // transient gestures, not the player's selection or turn state.
    canvas->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
        ResetTransientTacticalPointerState("canvas-focus-lost");
        ResetTemporaryRangeKeys();
        event.Skip();
    });
    canvas->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        ResetTransientTacticalPointerState("canvas-resized");
        // This Info page is a child of the map canvas, not a modal frame.
        // Follow fullscreen/window changes without covering the menu toolbar.
        if (m_unitInfoDialog)
            m_unitInfoDialog->SetSize(canvas->GetClientRect());
        event.Skip();
    });
    canvas->Bind(wxEVT_KEY_DOWN,&MainFrame::OnCanvasKeyDown,this);
    canvas->Bind(wxEVT_KEY_UP,&MainFrame::OnCanvasKeyUp,this);
    canvas->Bind(wxEVT_LEFT_DOWN,&MainFrame::OnCanvasLMouseDown,this);
	canvas->Bind(wxEVT_LEFT_UP,&MainFrame::OnCanvasLMouseUp,this);
    //canvas->Bind(wxEVT_LEFT_DCLICK,&MainFrame::OnCanvasLMouseDown,this);
    canvas->Bind(wxEVT_THREAD,&MainFrame::OnThreadCanvas,this);
    Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& event) {
        if (!event.GetActive())
        {
            ResetTransientTacticalPointerState("frame-deactivated");
            ResetTemporaryRangeKeys();
            ReleaseTacticalCursorClip();
            m_edgePan.Reset();
            m_lastEdgePanTick = {};
        }
        event.Skip();
    });
    // A native drop-down may extend beyond the frame, so temporarily
    // relinquish the system cursor clip while the menu is visible.
    Bind(wxEVT_MENU_OPEN, [this](wxMenuEvent& event) {
        m_nativeMenuOpen = true;
        ReleaseTacticalCursorClip();
        event.Skip();
    });
    Bind(wxEVT_MENU_CLOSE, [this](wxMenuEvent& event) {
        m_nativeMenuOpen = false;
        event.Skip();
    });
    

    this->SetSizer(sizer);    
    this->SetAutoLayout(true);
    this->Layout();

    Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnClose, this);
    
    Bind(wxEVT_MENU,&MainFrame::OnLoadCustomMap,this,ID_LoadCustomMap);
    Bind(wxEVT_MENU,&MainFrame::OnOpenMainMenu,this,ID_MainMenu);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        // Both a menu click and an accelerator toggle the same source of truth.
        m_confineTacticalCursor = !m_confineTacticalCursor;
        if (auto* bar = spellcross_menu::Model(this))
            bar->Check(ID_OptionsConfineCursor, m_confineTacticalCursor);
        if (!m_confineTacticalCursor)
            ReleaseTacticalCursorClip();
        else
            UpdateTacticalCursorClip();
    }, ID_OptionsConfineCursor);

// Load a remake strategic JSON save or an original BIG_MAP.SAV.
// JSON identifies its DEF; BIG_MAP.SAV carries the original level number.
Bind(wxEVT_MENU, [this](wxCommandEvent&)
{
    namespace fs = std::filesystem;
    fs::path startDir = fs::current_path() / "save" / "strategic";
    std::error_code ec;
    if (!fs::exists(startDir, ec))
        startDir = fs::current_path() / "temp";

    wxFileDialog dlg(
        this,
        "Load strategic game",
        wxString::FromUTF8(startDir.string()),
        "",
        "Strategic saves (*.json;*.sav)|*.json;*.sav|Remake strategic save (*.json)|*.json|Original Spellcross save (*.sav)|*.sav|All files|*.*",
        wxFD_OPEN | wxFD_FILE_MUST_EXIST
    );

    if (dlg.ShowModal() != wxID_OK)
        return;

    (void)OpenStrategicSaveFromPath(this, fs::path(dlg.GetPath().ToStdWstring()));
}, miLoadStrategic->GetId());

    Bind(wxEVT_MENU,&MainFrame::OnAbout, this, wxID_ABOUT);
    Bind(wxEVT_MENU,&MainFrame::OnExit, this, wxID_EXIT);

    Bind(wxEVT_MENU,&MainFrame::OnSaveGameState,this,ID_mmSaveGameState);
	Bind(wxEVT_MENU,&MainFrame::OnLoadGameState,this,ID_mmLoadGameState);
    Bind(wxEVT_MENU,&MainFrame::OnOpenMapEditorFromBattle,this,ID_mmOpenMapEditor);
    Bind(wxEVT_MENU,&MainFrame::OnResetUnitView,this,ID_mmResetViewMap);
    Bind(wxEVT_MENU,&MainFrame::OnSelectUnitView,this,ID_mmUnitViewMode);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ToggleTacticalInfoPanel(); }, ID_TacticalInfoPanel);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ToggleQuickUnitPanel(); }, ID_QuickUnitPanel);
    Bind(wxEVT_MENU, [this](wxCommandEvent& event) {
        SelectQuickUnits(event.GetId() - ID_QuickSelectFirst);
    }, ID_QuickSelectFirst, ID_QuickSelectLast);
    Bind(wxEVT_MENU, [this](wxCommandEvent& event) {
        RunQuickAction(event.GetId() - ID_QuickActionFirst);
    }, ID_QuickActionFirst, ID_QuickActionLast);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { HealQuickSelection(); }, ID_QuickHeal);

    Bind(wxEVT_MENU,&MainFrame::OnViewLayer,this,ID_HighlighObj);

    Bind(wxEVT_MENU,&MainFrame::OnViewMiniMap,this,ID_ViewMiniMap);
    
    Bind(wxEVT_MENU,&MainFrame::OnOptionsAudio,this,ID_OptionsAudio);
    Bind(wxEVT_MENU,&MainFrame::OnOptionsScreen,this,ID_OptionsScreen);
    Bind(wxEVT_MENU,&MainFrame::OnOptionsDifficulty,this,ID_OptionsDifficultyEasy,ID_OptionsDifficultyHard);
    Bind(wxEVT_MENU,&MainFrame::OnOptionsReactionFire,this,
        ID_OptionsReactionOriginal, ID_OptionsReactionEnhanced);
    SyncReactionFireModeMenu();
    Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& event) {
        if (event.GetActive()) SyncReactionFireModeMenu();
        event.Skip();
    });
	Bind(wxEVT_MENU,&MainFrame::OnOptionsBoxSelection,this,ID_OptionsBoxSelection);
    Bind(wxEVT_MENU, [this](wxCommandEvent& ev) {
        spellcross_autodeploy::SetEnabled(ev.IsChecked());
        if (auto* bar = spellcross_menu::Model(this))
            bar->Check(ID_OptionsAutoDeploy, spellcross_autodeploy::Enabled());
    }, ID_OptionsAutoDeploy);
    SyncDifficultyMenu();

    spell_map->SetMessageInterface(bind(&MainFrame::ShowMessage,this,placeholders::_1,placeholders::_2,placeholders::_3), bind(&MainFrame::CheckMessageState,this));    
    
    spell_map->commander_death_names = [this](uint32_t uid) {
        return m_strategicLevel ? m_strategicLevel->GetHostedCommanderNames(uid)
                                : std::vector<std::string>{};
    };

    // main sizer 
    /*auto sizer2 = new wxBoxSizer(wxVERTICAL);

    wxButton *btnOk = new wxButton(canvas,wxID_ANY,wxT("TEST"),wxDefaultPosition,wxDefaultSize,0);
    sizer2->Add(btnOk,0,wxALL,5);

    canvas->SetSizer(sizer2);
    canvas->SetAutoLayout(true);
    canvas->Layout();*/

    //SetCursor(spelldata->gres.GetResource("DOJAZD.CUR")->Render(true)->ConvertToImage());
    
    //SetCursor(*spelldata->gres.ico_attack_up_down);

    /*SpellTextRec text("Experimental text message", SpellLang::CZE);
    ShowMessage(&text,true);*/

    // Start with gameplay UI; no embedded editor unlock.

    // ESC handler via CHAR_HOOK — fires BEFORE menu accelerators,
    // so ESC is not consumed by the disabled Edit > Clear buffer accelerator.
    Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& event) {
        // Fullscreen/menu controls can own focus instead of the canvas. Handle
        // the console before dispatching focus-dependent child key events.
        const int consoleKey = event.GetKeyCode();
        if(consoleKey==WXK_F10 && event.ControlDown() && event.ShiftDown() && !event.AltDown() &&
            spell_map && spell_map->IsLoaded() && spell_map->isGameMode() && !inSubForm())
        {
            if(!event.IsAutoRepeat())
            {
                spellcross_perf::Current().Toggle();
                if(canvas) canvas->Refresh(false);
            }
            return;
        }
        if (!inSubForm() && (consoleKey == '`' || consoleKey == '~' ||
            event.GetRawKeyCode() == 0xC0))
        {
            if (!event.IsAutoRepeat())
                OnMapConsoleCommand();
            return;
        }

        if (event.ControlDown() && !event.AltDown() && !event.ShiftDown() &&
            (consoleKey == 'X' || consoleKey == 'x' || consoleKey == 24) &&
            spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
            !inSubForm() && !m_mission_result_visible && !m_mission_end_flow)
        {
            if (!event.IsAutoRepeat())
            {
                wxCommandEvent toggle(wxEVT_MENU, ID_OptionsConfineCursor);
                ProcessWindowEvent(toggle);
            }
            return;
        }

        if (event.ControlDown() && !event.AltDown() && !event.ShiftDown() &&
            (consoleKey == 'U' || consoleKey == 'u' || consoleKey == 21) &&
            QuickUnitPanelAvailable())
        {
            if (!event.IsAutoRepeat())
                ToggleQuickUnitPanel();
            return;
        }

        // SPACE belongs to the tactical frame, even when the fullscreen
        // toolbar or a native HUD child owns keyboard focus. Consume one
        // physical press here before the focus-dependent canvas handler.
        if (consoleKey == WXK_SPACE && !event.ControlDown() &&
            !event.AltDown() && !event.ShiftDown() && CanCycleTacticalRangeView())
        {
            if (!event.IsAutoRepeat())
                CycleTacticalRangeView();
            return;
        }

        // The new overlay is display-only. Shift+I preserves the retail
        // graphic markers above units; the original HUD icon still works.
        if (spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
            !inSubForm() && !m_mission_result_visible && !m_mission_end_flow &&
            !event.ControlDown() && !event.AltDown() &&
            (consoleKey == 'I' || consoleKey == 'i'))
        {
            if (!event.IsAutoRepeat())
            {
                if (event.ShiftDown())
                {
                    spell_map->OnHUDswitchUnitHUD();
                    if (canvas) canvas->Refresh(false);
                }
                else
                    ToggleTacticalInfoPanel();
            }
            return;
        }

        // EN group slots must be handled at frame level.  wxPanel key events
        // are focus-dependent and keyboard layouts (notably Czech) may not
        // report the top number row as ASCII '1'..'8'.  Accept the logical
        // key, numpad key and raw Windows VK code.
        if (spell_map && spell_map->isGameMode() && !inSubForm() &&
            !spell_map->IsEnemyTurnRunning())
        {
            int group_slot = 0;
            const int key = event.GetKeyCode();
            const int raw = (int)event.GetRawKeyCode();

            if (key >= '1' && key <= '8')
                group_slot = key - '0';
            else if (key >= WXK_NUMPAD1 && key <= WXK_NUMPAD8)
                group_slot = key - WXK_NUMPAD0;
            else if (raw >= 0x31 && raw <= 0x38) // Windows VK_1 .. VK_8
                group_slot = raw - 0x30;

            if (group_slot != 0)
            {
                spell_map->SetActiveGroup(group_slot);
                if (canvas)
                {
                    canvas->SetFocus();
                    canvas->Refresh();
                }
                return;
            }
        }

        // ALT+A is an EN group shortcut and on Windows would otherwise be
        // eligible for menu mnemonic handling before the canvas sees it.
        if (spell_map && spell_map->isGameMode() && spell_map->IsGroupMode() &&
            event.AltDown() && (event.GetKeyCode() == 'A' || event.GetKeyCode() == 'a'))
        {
            spell_map->AddAllUnitsToActiveGroup();
            if (canvas) canvas->Refresh();
            return;
        }

        if (event.GetKeyCode() == WXK_ESCAPE && !form_mmenu)
        {
            // Tactical HUD overlays sit on/over the map. ESC must close the
            // top-level overlay first instead of falling through to main menu.
            auto queueOverlayClose = [this](int id)
            {
                if (canvas)
                    wxQueueEvent(canvas, new wxCloseEvent(wxEVT_CLOSE_WINDOW, id));
            };

            if (form_map_options) { queueOverlayClose(ID_MAP_OPT_WIN); return; }
            if (form_units_list)  { queueOverlayClose(ID_MAP_UNITS_WIN); return; }
            if (form_minimap)     { queueOverlayClose(ID_MINIMAP_WIN); return; }

            // These forms already own their keyboard/close flow; let them
            // consume ESC rather than opening the game menu underneath them.
            if (form_unit_opts || form_message || form_video_box)
            {
                event.Skip();
                return;
            }

            if (spell_map && spell_map->isGameMode() && spell_map->IsGroupMode())
            {
                // EN executable: ESC cancels movement and unselects the group.
                spell_map->SetActiveGroup(0);
                if (canvas) canvas->Refresh();
                return;
            }

            wxCommandEvent evt;
            OnOpenMainMenu(evt);
            return;
        }
        event.Skip();
    });

    // auto-open main menu at startup
    CallAfter([this]() {
        wxCommandEvent evt;
        OnOpenMainMenu(evt);
    });

}

void MainFrame::OnSaveGameState(wxCommandEvent& event)
{
    (void)ShowUnifiedSaveGameDialog(this);
}

void MainFrame::SyncDifficultyMenu()
{
    if(!spell_map || !spellcross_menu::Model(this))
        return;
    const int d = (int)spell_map->GetGameDifficulty();
    if(spellcross_menu::Model(this)->FindItem(ID_OptionsDifficultyEasy))
        spellcross_menu::Model(this)->Check(ID_OptionsDifficultyEasy, d == (int)SpellMap::GameDifficulty::EASY);
    if(spellcross_menu::Model(this)->FindItem(ID_OptionsDifficultyNormal))
        spellcross_menu::Model(this)->Check(ID_OptionsDifficultyNormal, d == (int)SpellMap::GameDifficulty::NORMAL);
    if(spellcross_menu::Model(this)->FindItem(ID_OptionsDifficultyHard))
        spellcross_menu::Model(this)->Check(ID_OptionsDifficultyHard, d == (int)SpellMap::GameDifficulty::HARD);
}

void MainFrame::SetGameDifficulty(SpellMap::GameDifficulty difficulty)
{
    if(!spell_map)
        return;
    if(spell_data && spell_data->units && spell_data->units->IsEnglish() &&
       difficulty == SpellMap::GameDifficulty::EASY)
        difficulty = SpellMap::GameDifficulty::NORMAL;
    spell_map->SetGameDifficulty(difficulty);
    SyncDifficultyMenu();
    if(m_strategicLevel && spellcross_menu::Model(m_strategicLevel))
        m_strategicLevel->SyncDifficultyMenu();
}

void MainFrame::OnOptionsDifficulty(wxCommandEvent& event)
{
    SpellMap::GameDifficulty d = SpellMap::GameDifficulty::NORMAL;
    if(event.GetId() == ID_OptionsDifficultyEasy) d = SpellMap::GameDifficulty::EASY;
    else if(event.GetId() == ID_OptionsDifficultyHard) d = SpellMap::GameDifficulty::HARD;
    SetGameDifficulty(d);
}

void MainFrame::SyncReactionFireModeMenu()
{
    if (!spell_map)
        return;
    if (auto* menu = spellcross_menu::Model(this))
    {
        menu->Check(ID_OptionsReactionOriginal,
            spell_map->GetReactionFireMode() == spellcross_tactical::ReactionFireMode::Original);
        menu->Check(ID_OptionsReactionEnhanced,
            spell_map->GetReactionFireMode() == spellcross_tactical::ReactionFireMode::Enhanced);
    }
}

void MainFrame::SetReactionFireMode(spellcross_tactical::ReactionFireMode mode)
{
    if (!spell_map)
        return;
    spell_map->SetReactionFireMode(mode);
    SyncReactionFireModeMenu();
    spellcross_diag::Log(spellcross_diag::Level::Info, "OPTIONS",
        "Reaction fire mode=%s", mode == spellcross_tactical::ReactionFireMode::Enhanced ?
        "Enhanced" : "Original");
}

void MainFrame::OnOptionsReactionFire(wxCommandEvent& event)
{
    SetReactionFireMode(event.GetId() == ID_OptionsReactionEnhanced ?
        spellcross_tactical::ReactionFireMode::Enhanced :
        spellcross_tactical::ReactionFireMode::Original);
}

void MainFrame::OnOptionsBoxSelection(wxCommandEvent& event)
{
	if (!spell_map)
		return;

	spell_map->SetBoxSelectionEnabled(event.IsChecked());
	ResetBoxSelectionGesture();
	if (auto* menu = spellcross_menu::Model(this))
		menu->Check(ID_OptionsBoxSelection, spell_map->IsBoxSelectionEnabled());
	if (canvas)
		canvas->Refresh();
}

void MainFrame::OnOptionsAudio(wxCommandEvent& event)
{
    spellcross_audio_ui::ShowDialog(this, spell_data);
}

void MainFrame::OnOptionsScreen(wxCommandEvent& event)
{
    spellcross_display::ShowScreenDialog(this, [this]() {
        if (spell_map)
            spell_map->SetGamma(spellcross_display::Current().gamma);
        if (canvas)
        {
            const auto size = TacticalMapSize(canvas->GetClientSize());
            if (spell_map)
                spell_map->scroller.SetSurface(size.x, size.y);
            canvas->Refresh();
        }
        // The Info overlay caches its resized frame. Repaint it when the
        // player switches between the sharp and smoothed scaling presets.
        if (m_unitInfoDialog)
            m_unitInfoDialog->Refresh(false);
        if (m_strategicLevel)
            m_strategicLevel->Refresh();
    });
}

static std::filesystem::path ContinueSavePath()
{
    return std::filesystem::current_path() / "save" / "continue.dat";
}

bool MainFrame::SaveContinueGame()
{
    namespace fs = std::filesystem;
    const bool strategic = m_strategicLevel && m_strategicLevel->IsShown();
    const bool tactical = (IsShown() || m_mainMenuReturnToTactical) &&
        spell_map && spell_map->IsLoaded() && spell_map->isGameMode() && !m_mission_end_flow;
    if (!strategic && !tactical)
        return true;

    const fs::path path = ContinueSavePath();
    fs::path temporary = path;
    temporary += "." + std::to_string(GetCurrentProcessId()) + ".tmp";
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec)
        return false;

    const bool saved = strategic
        ? m_strategicLevel->SaveStrategicGameToPath(temporary, false)
        : SaveTacticalGameWithCampaignContext(temporary.wstring());
    if (saved && MoveFileExW(temporary.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE",
            "Continue snapshot committed; mode=%s", strategic ? "strategic" : "tactical");
        return true;
    }

    spellcross_diag::Log(spellcross_diag::Level::Error, "SAVE",
        "Could not commit Continue snapshot; mode=%s error=%lu",
        strategic ? "strategic" : "tactical", static_cast<unsigned long>(GetLastError()));
    fs::remove(temporary, ec);
    return false;
}

bool MainFrame::LoadContinueGame()
{
    const auto path = ContinueSavePath();
    spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE", "Continue requested");
    std::ifstream input(path, std::ios::binary);
    std::string opening, format;
    if (!std::getline(input, opening) || !std::getline(input, format))
        return false;
    input.close();

    if (format.find("spellcross_map_editor_save") == std::string::npos)
    {
        const bool ok = OpenStrategicSaveGame(path);
        spellcross_diag::Log(ok ? spellcross_diag::Level::Info : spellcross_diag::Level::Error,
            "SAVE", "Continue strategic load success=%d", static_cast<int>(ok));
        return ok;
    }
    if (!LoadTacticalGameWithCampaignContext(path.wstring()))
    {
        spellcross_diag::Log(spellcross_diag::Level::Error, "SAVE",
            "Continue tactical load failed");
        return false;
    }

    spellcross_diag::Log(spellcross_diag::Level::Info, "SAVE", "Continue tactical load succeeded");
    ShowTacticalWindow();
    return true;
}

// on form close
void MainFrame::RequestApplicationExit(const char* source)
{
    ReleaseTacticalCursorClip();
    // Native close/menu callbacks may re-enter while a wx modal dialog is
    // pumping messages. Do not stack identical dialogs or exit requests.
    if (m_applicationExitInProgress || m_exitDialogOpen)
        return;

    const bool activeBattle = (IsShown() || m_mainMenuReturnToTactical) &&
        spell_map && spell_map->IsLoaded() && spell_map->isGameMode() && !m_mission_end_flow;
    const bool placementBusy = activeBattle && m_deployment_active;
    const bool messageBusy = activeBattle && CheckMessageState();
    const bool simulationBusy = activeBattle && !spell_map->CanSavePausedBattle();
    bool quitWithoutSaving = false;

    if (placementBusy || messageBusy || simulationBusy)
    {
        // Saving a running animation/AI/reaction queue into a paused-battle
        // snapshot would be invalid. But an unending state must never trap
        // the player in the game. Offer an EXPLICIT exit without saving.
        int blocked_unit = -1;
        int move_state = -1, attack_state = -1, action_state = -1;
        if (spell_map)
        {
            for (const auto* u : spell_map->units)
            {
                if (u && (u->move_state != MapUnit::MOVE_STATE::IDLE ||
                    u->attack_state != MapUnit::ATTACK_STATE::IDLE ||
                    u->action_state != MapUnit::ACTION_STATE::IDLE))
                {
                    blocked_unit = u->id;
                    move_state = static_cast<int>(u->move_state);
                    attack_state = static_cast<int>(u->attack_state);
                    action_state = static_cast<int>(u->action_state);
                    break;
                }
            }
        }
        spellcross_diag::Log(spellcross_diag::Level::Warning, "SHUTDOWN",
            "Exit requires user choice source=%s deployment=%d message=%d simulation_busy=%d"
            " phase=%s group_moving=%d blocked_unit=%d move=%d attack=%d action=%d",
            source ? source : "unknown", static_cast<int>(placementBusy),
            static_cast<int>(messageBusy), static_cast<int>(simulationBusy),
            spell_map ? spell_map->GetTacticalInputBlockReason() : "none",
            spell_map ? static_cast<int>(spell_map->IsActiveGroupMoving()) : 0,
            blocked_unit, move_state, attack_state, action_state);

        wxString question = spellcross_ui_locale::Tr("resume.battle_busy_confirm",
            "The current battle action has not finished and a new Continue save cannot be made. "
            "Return to the game, or exit without saving your current progress? "
            "Existing saved games will not be changed.");
        // Catalogs use literal backslash-n because .lang is line-oriented.
        question.Replace("\\n", "\n");
        m_exitDialogOpen = true;
        const int choice = spellcross_dialog_ui::Confirm(
            IsShown() ? static_cast<wxWindow*>(this) : nullptr,
            "Spellcross", question,
            spellcross_ui_locale::Tr("resume.quit_without_save", "Exit without saving"),
            spellcross_ui_locale::Tr("resume.return_to_game", "Return to game"));
        m_exitDialogOpen = false;
        if (choice != wxID_YES)
        {
            if (m_mainMenuReturnToTactical && !form_mmenu)
            {
                m_mainMenuReturnToTactical = false;
                ShowTacticalWindow();
            }
            return;
        }
        quitWithoutSaving = true;
        spellcross_diag::Log(spellcross_diag::Level::Warning, "SHUTDOWN",
            "User confirmed exit without a new Continue snapshot; previous saves preserved");
    }

    if (!quitWithoutSaving && !SaveContinueGame())
    {
        wxMessageBox(spellcross_ui_locale::Tr("resume.save_failed",
            "Could not save the current game. The game is still running."),
            "Spellcross", wxOK | wxICON_ERROR, this);
        if (!IsShown() && (!m_strategicLevel || !m_strategicLevel->IsShown()))
        {
            if (m_mainMenuReturnToTactical)
                ShowTacticalWindow();
            else
                ShowMainMenuWindow();
        }
        return;
    }

    m_applicationExitInProgress = true;
    // No tactical animation may advance during teardown, especially when
    // user explicitly exits an unfinished combat/action without saving.
    m_timer.Stop();
    spellcross_diag::Log(spellcross_diag::Level::Info, "SHUTDOWN",
        "Normal exit requested, Continue snapshot %s",
        quitWithoutSaving ? "intentionally skipped by user" : "completed");
    wxLogDebug("[SHUTDOWN] beginning application shutdown");

    // The restored main menu and strategic screen intentionally live as
    // independent top-level frames (their wx parent is nullptr).  Destroying
    // only MainFrame therefore does NOT guarantee that wxWidgets leaves the
    // event loop.  Tear the independent layers down explicitly first.
    if (form_mmenu)
    {
        delete form_mmenu;
        form_mmenu = nullptr;
    }

    if (m_strategicLevel)
    {
        StrategicLevelFrame* strategic = m_strategicLevel;
        m_strategicLevel = nullptr;
        strategic->Hide();
        strategic->Destroy();
    }

    // A video wrapper owns Media Foundation / audio playback objects which are
    // not wx children themselves.  Release those before the canvas disappears.
    if (form_video_box)
    {
        delete form_video_box;
        form_video_box = nullptr;
    }

    if (spell_data && spell_data->midi)
        spell_data->midi->Stop();

    // Delete still-unplaced strategic units before SpellMap is closed.
    // Placed companies belong to the map and will be freed by Close().
    ResetDeploymentUI();

    if (spell_map)
    {
        wxLogDebug("[SHUTDOWN] stopping tactical map/workers");
        spell_map->Close();
        wxLogDebug("[SHUTDOWN] tactical map/workers stopped");
    }

    // Safety net: should another independent top-level helper ever be added,
    // do not leave it keeping the process alive after every visible window has
    // gone.  Copy the list first because Destroy() mutates wxTopLevelWindows.
    std::vector<wxWindow*> strayTopLevels;
    for (wxWindowList::compatibility_iterator node = wxTopLevelWindows.GetFirst();
         node; node = node->GetNext())
    {
        wxWindow* win = node->GetData();
        if (win && win != this)
            strayTopLevels.push_back(win);
    }
    for (wxWindow* win : strayTopLevels)
    {
        if (!win || win->IsBeingDeleted())
            continue;
        wxLogDebug("[SHUTDOWN] destroying stray top-level window: %s", win->GetName().c_str());
        win->Hide();
        win->Destroy();
    }

    // Destroy rather than Close(): this is the terminal path and must not
    // re-enter OnClose or reopen the main menu from a child close handler.
    Hide();
    Destroy();

    // Do not rely solely on wxWidgets' "last top-level window" heuristic.
    // The restoration uses several independently-owned top-level frames and a
    // deferred Destroy() can otherwise leave the GUI loop alive with no visible
    // window.  Explicitly end the loop after all teardown requests are queued.
    if (wxTheApp)
        wxTheApp->ExitMainLoop();
}

void MainFrame::OnExit(wxCommandEvent& event)
{
    RequestApplicationExit("menu-exit");
}
// about message
void MainFrame::OnAbout(wxCommandEvent& event)
{
    auto form = new FormAbout(this);
    if(form->ShowModal() == wxID_OK)
    {
        // --- confirmed
    }
    delete form;
}
// callback function to write status messages from within the spellcross routines:
// usage: make and pass callback pointer using: bind(&MainFrame::StatusStringCallback,this,placeholders::_1)
// spellcross function example:
// void whatever_function(std::function<void(std::string)> status_cb)
// {
//   status_cb("Some message");
// }
void MainFrame::StatusStringCallback(std::string info)
{
    SetStatusText(info,7);
}

void MainFrame::OnClose(wxCloseEvent& ev)
{
    if(ev.GetId() == ID_MINIMAP_WIN)
    {
        delete form_minimap;
        form_minimap = NULL;
    }
    else if(ev.GetId() == ID_UNIT_MODE_WIN)
    {
        // unit multi-action menu
        form_unit_opts->ResultCallback(); // exec result callback (calling it from here to have in this thread)
        delete form_unit_opts;
        form_unit_opts = NULL;
    }
    else if(ev.GetId() == ID_MSG_WIN && form_message)
    {
        // unit multi-action menu
        form_message->ResultCallback(); // exec result callback (calling it from here to have in this thread)
        delete form_message;
        form_message = NULL;

        // If the mission ended while this message was visible, reveal the
        // mission-result page only after wxWidgets has finished closing the
        // child window.  This guarantees a repaint instead of waiting for a
        // seemingly unrelated click/move on the battlefield.
        if (m_mission_result_pending_show)
        {
            CallAfter([this]() {
                if (m_mission_result_pending_show && !CheckMessageState())
                    ShowMissionResultOverlay();
            });
        }
    }
    else if(ev.GetId() == ID_VIDEO_BOX_WIN && form_video_box)
    {
        delete form_video_box;
        form_video_box = NULL;
        if (m_reopen_mmenu_after_video)
        {
            m_reopen_mmenu_after_video = false;
            CallAfter([this]() {
                wxCommandEvent evt;
                OnOpenMainMenu(evt);
            });
        }
    }
    else if(ev.GetId() == ID_MAP_OPT_WIN && form_map_options)
    {
        // unit multi-action menu
        //form_map_options->ResultCallback(); // exec result callback (calling it from here to have in this thread)
        delete form_map_options;
        form_map_options = NULL;
    }
    else if(ev.GetId() == ID_MAP_UNITS_WIN && form_units_list)
    {
        // map unit list selection        
        auto *unit = form_units_list->GetSelectedUnit();
        if(unit)
            spell_map->SelectUnit(unit,true);
        
        delete form_units_list;
        form_units_list = NULL;
    }
    else if(ev.GetId() == ID_MMENU_WIN)
    {
        // Menu may already be deleted by OnMainMenuAction CallAfter;
        // guard against double-free.
        if(form_mmenu)
        {
            delete form_mmenu;
            form_mmenu = NULL;
        }

        if (m_mainMenuReturnToTactical)
        {
            m_mainMenuReturnToTactical = false;
            ShowTacticalWindow();
        }
        else
        {
            // Closing the startup/strategic-return menu must never expose the
            // stale tactical map behind it. Treat the window close like Exit.
            RequestApplicationExit("main-menu-close");
        }
    }
    else
    {
        // This handler is bound both to MainFrame and to the tactical canvas,
        // because several overlay wrappers forward close notifications through
        // the canvas.  Only an actual MainFrame close means application exit.
        const bool mainFrameClose = ev.GetEventObject() == this || ev.GetId() == GetId();
        if (!mainFrameClose)
        {
            ev.Skip();
            return;
        }

        // Native close of MainFrame is an application exit.  Route it through
        // the same idempotent cleanup as menu/strategic Exit so independent
        // top-level frames cannot survive invisibly in the background.
        if (m_applicationExitInProgress)
        {
            ev.Skip();
        }
        else
        {
            if (ev.CanVeto())
                ev.Veto();
            CallAfter([this]() { RequestApplicationExit("native-window-close"); });
        }
    }
}


// on switch game mode


void MainFrame::OnLoadGameState(wxCommandEvent& event)
{
    (void)ShowUnifiedLoadGameDialog(this);
}

bool MainFrame::LoadGameStateFromDialog()
{
    wstring temp_dir = (std::filesystem::current_path() / L"temp").wstring();
    wxFileDialog openFileDialog(
        this,
        "Load game state",
        temp_dir,
        "",
        "Spellcross save (*.scsave)|*.scsave",
        wxFD_OPEN | wxFD_FILE_MUST_EXIST
    );

    if (openFileDialog.ShowModal() == wxID_CANCEL)
        return false;

    wxString path = openFileDialog.GetPath();
    std::wstring wpath = path.ToStdWstring();

    if (!LoadTacticalGameWithCampaignContext(wpath))
    {
        const std::string reason = spell_map ? spell_map->GetLastError() : std::string();
        const wxString detail = reason.empty()
            ? wxString("The tactical save loader failed without a diagnostic.")
            : wxString::FromUTF8(reason.c_str());
        wxMessageBox(wxString("Load failed:\n") + detail,
            "Load error", wxICON_ERROR | wxOK, this);
        return false;
    }

    return true;
}


bool MainFrame::ShowUnifiedSaveGameDialog(wxWindow* owner)
{
    // If the strategic layer is the active game screen, save the campaign
    // state rather than the hidden/stale tactical map behind it.  This is the
    // exact same entry point used by Strategic -> File -> Save game.
    if (m_strategicLevel && m_strategicLevel->IsShown())
        return m_strategicLevel->PromptStrategicSaveFile(false);

    if (!spell_map || !spell_map->IsLoaded())
        return false;

    const std::filesystem::path startDir = std::filesystem::current_path() / "temp";
    wxWindow* dialogOwner = owner ? owner : static_cast<wxWindow*>(this);
    wxFileDialog dlg(
        dialogOwner,
        "Save game",
        wxString::FromUTF8(startDir.string()),
        "",
        "Spellcross save (*.scsave)|*.scsave|All files (*.*)|*.*",
        wxFD_SAVE | wxFD_OVERWRITE_PROMPT
    );

    if (dlg.ShowModal() != wxID_OK)
        return false;

    std::filesystem::path savePath(dlg.GetPath().ToStdWstring());
    if (savePath.extension().empty())
        savePath.replace_extension(".scsave");

    if (!SaveTacticalGameWithCampaignContext(savePath.wstring()))
    {
        wxMessageBox("Save game state failed!", "Save error", wxICON_ERROR | wxOK, dialogOwner);
        return false;
    }

    return true;
}

bool MainFrame::OpenStrategicSaveGame(const std::filesystem::path& path)
{
    auto* menu=form_mmenu?form_mmenu->GetWindow():nullptr;
    return OpenStrategicSaveFromPath(this,path,menu,menu);
}

bool MainFrame::ShowUnifiedLoadGameDialog(wxWindow* owner)
{
    namespace fs = std::filesystem;

    fs::path loadStart = fs::current_path() / "save" / "strategic";
    std::error_code ec;
    if (!fs::exists(loadStart, ec))
        loadStart = fs::current_path() / "temp";

    wxWindow* dialogOwner = owner ? owner : static_cast<wxWindow*>(this);
    fs::path loadPath;
    {
        wxFileDialog dlg(
            dialogOwner,
            "Load game",
        wxString::FromUTF8(loadStart.string()),
        "",
        "All saves (*.scsave;*.json;*.sav)|*.scsave;*.json;*.sav|Tactical save (*.scsave)|*.scsave|Remake strategic state (*.json)|*.json|Original BIG_MAP.SAV (*.sav)|*.sav",
        wxFD_OPEN | wxFD_FILE_MUST_EXIST
    );

    if (dlg.ShowModal() != wxID_OK)
        return false;

        loadPath = fs::path(dlg.GetPath().ToStdWstring());
    } // Destroy the native picker before changing fullscreen windows.

    const std::string extLower = to_lower(loadPath.extension().string());

    if (extLower == ".json" || extLower == ".sav")
        return OpenStrategicSaveFromPath(this,loadPath,dialogOwner,
            form_mmenu && dialogOwner==form_mmenu->GetWindow()?form_mmenu->GetWindow():nullptr);

    if (!LoadTacticalGameWithCampaignContext(loadPath.wstring()))
    {
        // wxString::Format("%s", std::string) can silently lose the diagnostic.
        // Convert explicitly and never show a blank "Load failed:" dialog.
        const std::string reason = spell_map ? spell_map->GetLastError() : std::string();
        const wxString detail = reason.empty()
            ? wxString("The tactical save loader failed without a diagnostic.")
            : wxString::FromUTF8(reason.c_str());
        wxMessageBox(wxString("Load failed:\n") + detail,
            "Load error", wxICON_ERROR | wxOK, dialogOwner);
        return false;
    }

    // Loading an old/standalone tactical save may not contain campaign context,
    // in which case LoadTacticalGameWithCampaignContext intentionally cannot
    // know that a currently visible strategic window must go away.
    if (m_strategicLevel && m_strategicLevel->IsShown())
    {
        StrategicLevelFrame* old = m_strategicLevel;
        m_strategicLevel = nullptr;
        old->Destroy();
    }

    ShowTacticalWindow();
    return true;
}

void MainFrame::CenterDeploymentOnStartSquares()
{
    const bool manual = m_deployment_camera_pending && m_deployment_active;
    const bool automatic = m_autoDeploymentCameraPending && !m_deployment_active;
    if ((!manual && !automatic) ||
        !spell_map || !spell_map->IsLoaded() || !canvas)
        return;
    const wxSize view = TacticalMapSize(canvas->GetClientSize());
    if (view.x <= 0 || view.y <= 0)
        return;

    // Camera geometry from the visible viewport, not from the old map.
    spell_map->scroller.SetSurface(view.x, view.y);
    if (spell_map->RenderPrepare(&spell_map->scroller) != 0)
        return;

    struct StartPoint { int x, y; };
    // Manual placement uses authored START crosses; automatic placement
    // focuses only on companies actually deployed by this operation.
    const std::vector<MapXY>& focusTiles =
        automatic ? m_autoDeploymentFocusTiles : spell_map->start;
    std::vector<StartPoint> starts;
    starts.reserve(focusTiles.size());
    for (MapXY tile : focusTiles)
    {
        if (tile.x < 0 || tile.y < 0 ||
            tile.x >= spell_map->x_size || tile.y >= spell_map->y_size)
            continue;
        const auto [x, y] = spell_map->GetSurfPos(tile);
        starts.push_back({x + 40, y});
    }
    if (starts.empty())
        return;

    // Find a screen-sized group containing the most deployment crosses.
    // DEF order is not spatial: the first START tile can be a distant outlier.
    const int halfW = std::max(80, view.x / 2 - 55);
    const int halfH = std::max(70, view.y / 2 - 105);
    size_t best = 0;
    int bestCount = -1;
    long long bestSpread = std::numeric_limits<long long>::max();
    for (size_t i = 0; i < starts.size(); ++i)
    {
        int count = 0;
        long long spread = 0;
        for (const auto& p : starts)
        {
            const int dx = std::abs(p.x - starts[i].x);
            const int dy = std::abs(p.y - starts[i].y);
            if (dx <= halfW && dy <= halfH)
            {
                ++count;
                spread += static_cast<long long>(dx) + dy;
            }
        }
        if (count > bestCount || (count == bestCount && spread < bestSpread))
        {
            bestCount = count;
            bestSpread = spread;
            best = i;
        }
    }

    // Direct world coordinates avoid stale surf_x_origin in ScrollToTile.
    spell_map->scroller.SetPos(starts[best].x - view.x / 2,
        starts[best].y - view.y / 2);
    if (spell_map->RenderPrepare(&spell_map->scroller) != 0)
        return;
    // Clear only after a successful scroll; a not-yet-sized canvas retries
    // on its first paint, rather than losing the pending camera request.
    m_deployment_camera_pending = false;
    m_autoDeploymentCameraPending = false;
    m_autoDeploymentFocusTiles.clear();
    canvas->Refresh();
}

static std::string FindLevelDefContainingMission(const std::string&, const SpellData*);
static std::string MissionFamilyToken(const std::string&);
static bool StrategicContextMatchesLoadedMission(const StrategicLevelFrame*, SpellMap*);

// Route using the actual mission stage, not the physical DTA terrain alone.
static std::string ResolveOriginalMissionMusic(const LevelData& level,
                                               const std::string& token,
                                               int territoryId)
{
    using namespace spellcross_original_music;
    const auto exact = Normalize(std::filesystem::path(token).stem().string());
    const LevelMission* mission = nullptr;
    for (const auto& candidate : level.missions)
        if (Normalize(candidate.name) == exact) { mission = &candidate; break; }
    if (!mission && exact == MissionFamilyToken(exact))
        for (const auto& candidate : level.missions)
            if (Normalize(candidate.name) == exact + "A") { mission = &candidate; break; }

    const LevelTerritory* territory = nullptr;
    for (const auto& candidate : level.territories) {
        if (territoryId >= 0 ? candidate.id == territoryId :
            (MissionFamilyToken(candidate.mission) == MissionFamilyToken(exact) ||
             MissionFamilyToken(candidate.intro_mission) == MissionFamilyToken(exact))) {
            territory = &candidate;
            break;
        }
    }
    return MissionAlias(mission ? mission->music : std::string(),
                        territory ? territory->music : std::string());
}

void MainFrame::UpdateTacticalMusic(bool restart)
{
    if (spell_data && spell_data->midi && spell_map && spell_map->IsLoaded() && spell_map->isGameMode()) {
        std::string token = std::filesystem::path(spell_map->map_path).stem().string();
        std::string alias;
        if (StrategicContextMatchesLoadedMission(m_strategicLevel, spell_map)) {
            const auto& pending = m_strategicLevel->m_pendingMission;
            token = pending.mission_token;
            alias = ResolveOriginalMissionMusic(m_strategicLevel->m_level, token, pending.territory_id);
        } else {
            auto path = FindLevelDefContainingMission(token, spell_data);
            if (path.empty())
                path = FindLevelDefContainingMission(token + "A", spell_data);
            LevelData level;
            LevelLoader loader;
            if (!path.empty() && loader.LoadLevelDef(path, level))
                alias = ResolveOriginalMissionMusic(level, token, -1);
        }
        if (restart) spell_data->midi->InvalidateOriginalContext();
        spell_data->midi->SetOriginalContext("battle:" + spellcross_original_music::Normalize(token), alias);
    }
}

void MainFrame::ShowTacticalWindow()
{
    UpdateTacticalMusic();
    ShowGameDestination(this,form_mmenu?form_mmenu->GetWindow():nullptr);
    if (auto* menu = spellcross_menu::Model(this))
        menu->Check(ID_OptionsAutoDeploy, spellcross_autodeploy::Enabled());
    if (m_deployment_camera_pending || m_autoDeploymentCameraPending)
        CenterDeploymentOnStartSquares();
    if (canvas)
        canvas->SetFocus();
}

void MainFrame::HideTacticalWindow()
{
    ReleaseTacticalCursorClip();
    m_edgePan.Reset();
    m_lastEdgePanTick = {};
    // Dispose the canvas overlay before any navigation to strategy, cutscenes
    // or the separate menu window, so it cannot retain old MapUnit pointers.
    CloseTacticalUnitInfo();
    // Hiding wxFrame does not stop MainFrame\'s timer or the asynchronous
    // RtAudio streams. Silence map ambience before showing menu/strategy.
    // The map and its sound/volume data remain loaded for a paused battle.
    if (spell_map && spell_map->sounds)
        spell_map->sounds->StopLoops();
    if (IsShown())
        Hide();
}

void MainFrame::ShowMainMenuWindow()
{
    wxCommandEvent evt;
    OnOpenMainMenu(evt);
}

void MainFrame::OnOpenMainMenu(wxCommandEvent& event)
{
    CloseTacticalUnitInfo();
    if(form_mmenu)
        return;

    if(!canvas)
        return;

    // A main menu opened from an active battle acts like a pause/menu layer and
    // may return to that battle when closed. At startup/after strategic there
    // is deliberately no tactical surface to fall back to.
    m_mainMenuReturnToTactical = IsShown() && spell_map && spell_map->IsLoaded() && spell_map->isGameMode();

    if (spell_data && spell_data->midi)
        spell_data->midi->SetOriginalContext("menu", "MUS00");

    form_mmenu = new FormMainMenu(canvas, ID_MMENU_WIN, spell_map, spell_data,
        [this](FormMainMenuAction action) { OnMainMenuAction(action); });

    m_inspectUnit = false;
    HideTacticalWindow();
}

static std::string FindLevelDefContainingMission(const std::string& missionStem,
    const SpellData* spellData);

// Tactical DEF names may carry an A/B/C mission-stage suffix while the loaded
// battlefield itself is Mxx_yy.DTA.  Reduce both forms to the same mission
// family before deciding whether a hidden strategic frame belongs to the
// battle that is currently running.
static std::string MissionFamilyToken(const std::string& raw)
{
    namespace fs = std::filesystem;
    std::string token = fs::path(raw).stem().string();
    for (char& c : token)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    // A DOS-generated R0502.MIS defence/recapture uses the original
    // M05_02.DTA terrain. Consider them the same battle when restoring the
    // strategic context from a tactical save or completing the mission.
    if (token.size() == 5 && token[0] == 'R' &&
        std::all_of(token.begin() + 1, token.end(),
            [](unsigned char c) { return std::isdigit(c) != 0; }))
        token = "M" + token.substr(1, 2) + "_" + token.substr(3, 2);

    // Original campaign mission families are MNN_NN with an optional stage
    // letter (M05_06A/M05_06B).  The DTA is simply M05_06.
    if (token.size() == 7 && token[0] == 'M' &&
        std::isdigit(static_cast<unsigned char>(token[1])) &&
        std::isdigit(static_cast<unsigned char>(token[2])) &&
        token[3] == '_' &&
        std::isdigit(static_cast<unsigned char>(token[4])) &&
        std::isdigit(static_cast<unsigned char>(token[5])) &&
        std::isalpha(static_cast<unsigned char>(token[6])))
    {
        token.pop_back();
    }
    return token;
}

static bool StrategicContextMatchesLoadedMission(const StrategicLevelFrame* strategic,
    SpellMap* map)
{
    if (!strategic || !map || !map->IsLoaded() || !strategic->m_pendingMission.valid)
        return false;

    const std::string pending = MissionFamilyToken(strategic->m_pendingMission.mission_token);
    const std::string loaded = MissionFamilyToken(
        std::filesystem::path(map->map_path).stem().string());
    return !pending.empty() && !loaded.empty() && pending == loaded;
}

void MainFrame::SyncUiAfterTacticalLoad()
{
    ResetDeploymentUI();
    m_inspectUnit = false;
    if (!spell_map || !spell_map->isGameMode()) return;
    UpdateTacticalMusic(true);
    SetTitle(BuildSpellcrossWindowTitle(spell_map));
    wxCommandEvent ignored;
    OnViewLayer(ignored);
    if (canvas) canvas->Refresh();
}

bool MainFrame::SaveTacticalGameWithCampaignContext(const std::wstring& path)
{
    if (m_deployment_active)
    {
        wxMessageBox("Confirm your initial unit placement before saving the battle.",
                     "Deployment", wxOK | wxICON_INFORMATION, this);
        return false;
    }
    if (!spell_map || !spell_map->IsLoaded())
        return false;

    const int rc = spell_map->SaveGameStateToFile(path);
    if (rc != 0)
        return false;

    // Persist the current mission casualty ledger even for the opening
    // tactical mission, which legitimately has no strategic frame yet. Dead
    // units have already been removed from the map and cannot be reconstructed
    // from the tactical unit list after loading.
    TacticalCampaignContext ctx;
    ctx.present = true;
    // Serialize only casualties already removed from the tactical unit list.
    // A zero-man unit still present in the base .scsave will be counted by
    // GetMissionLossStats() after load; storing that transient corpse here as
    // well would count it twice.
    ctx.mission_losses = spell_map->GetRecordedMissionLossStats();
    ctx.tactical_round = spell_map->GetTacticalRound();
    const auto [cameraX, cameraY] = spell_map->scroller.GetScroll();
    ctx.camera_x = cameraX;
    ctx.camera_y = cameraY;

    if (m_strategicLevel)
    {
        StrategicLevelFrame::PendingMissionResult pending;
        if (!m_strategicLevel->ExportBattleSaveContext(
                ctx.level_def_path, ctx.strategic_state_json, pending))
            return false;
        ctx.pending_valid = pending.valid;
        ctx.territory_id = pending.territory_id;
        ctx.mission_token = pending.mission_token;
        ctx.counter_attack_id = pending.counter_attack_id;
        ctx.sent_unit_indices.reserve(pending.sent_unit_indices.size());
        for (size_t idx : pending.sent_unit_indices)
            ctx.sent_unit_indices.push_back(static_cast<std::uint64_t>(idx));
        ctx.sent_unit_uids = pending.sent_unit_uids;
    }

    return AppendTacticalCampaignContext(path, ctx);
}

bool MainFrame::LoadTacticalGameWithCampaignContext(const std::wstring& path)
{
    CloseTacticalUnitInfo();
    if (!spell_map || !spell_data)
        return false;

    // On the main/strategic menu, no tactical map has been loaded yet.
    // SpellMap's constructor leaves spelldata null; supply the resources
    // before the tactical save loader initializes its map and save slots.
    spell_map->spelldata = spell_data;

    TacticalCampaignContext ctx;
    const bool hasEmbeddedContext = ReadTacticalCampaignContext(path, ctx);

    const int rc = spell_map->LoadGameStateFromFile(path);
    if (rc != 0)
        return false;
    if (hasEmbeddedContext && ctx.present)
        spell_map->SetMissionLossStats(ctx.mission_losses);
    spell_map->SetTacticalRound(hasEmbeddedContext && ctx.present ? ctx.tactical_round : 0);

    auto destroyOldStrategic = [this]()
    {
        if (m_strategicLevel)
        {
            StrategicLevelFrame* old = m_strategicLevel;
            m_strategicLevel = nullptr;
            old->Hide();
            old->Destroy();
        }
    };
    bool restoredStrategicContext = false;

    if (hasEmbeddedContext && ctx.present && !ctx.strategic_state_json.empty())
    {
        namespace fs = std::filesystem;
        // Always resolve the chapter in the CURRENT installation. The author
        // may have installed another version under a completely different
        // Windows/Linux directory. A generated R0303 mission is not listed in
        // LEVEL_03.DEF as a scripted mission, so the old mission-only scan fails.
        std::string mission = ctx.mission_token;
        if (mission.empty() && spell_map->IsLoaded())
            mission = spellcross_save::PortableStem(std::filesystem::path(spell_map->map_path).filename().string());
        const std::string expectedLevel = spellcross_save::ExpectedLevelDefName(
            ctx.level_def_path, mission);
        const fs::path dataRoot(spell_data->spell_data_root);
        fs::path levelDef;
        if (!expectedLevel.empty())
            levelDef = FindSpellDataFile(dataRoot, expectedLevel);
        if (levelDef.empty() && expectedLevel.empty() && !mission.empty())
        {
            // Compatibility for custom/legacy mission names without a
            // canonical chapter filename in the saved context.
            const std::string found = FindLevelDefContainingMission(mission, spell_data);
            if (!found.empty())
                levelDef = fs::path(found);
        }
        if (levelDef.empty())
        {
            const std::string wanted = expectedLevel.empty() ? "(unknown chapter)" : expectedLevel;
            wxLogWarning("Battle save contains strategic context, but %s could not be located in the current Spellcross data.",
                wxString::FromUTF8(wanted.c_str()));
            return false;
        }

        LevelData lvl;
        std::string err;
        LevelLoader loader;
        if (!levelDef.empty() && loader.LoadLevelDef(levelDef.string(), lvl, &err))
        {
            destroyOldStrategic();
            auto* win = new StrategicLevelFrame(this, lvl, true);
            m_strategicLevel = win;

            StrategicLevelFrame::PendingMissionResult pending;
            pending.valid = ctx.pending_valid;
            pending.territory_id = ctx.territory_id;
            pending.mission_token = ctx.mission_token;
            pending.counter_attack_id = ctx.counter_attack_id;
            pending.sent_unit_indices.reserve(ctx.sent_unit_indices.size());
            for (std::uint64_t idx : ctx.sent_unit_indices)
                pending.sent_unit_indices.push_back(static_cast<size_t>(idx));
            pending.sent_unit_uids = ctx.sent_unit_uids;

            if (!win->ImportBattleSaveContext(ctx.strategic_state_json, pending))
            {
                m_strategicLevel = nullptr;
                win->Destroy();
                return false;
            }
            win->Hide();
            restoredStrategicContext = true;
        }
        else
        {
            wxLogWarning("Battle save contains strategic context, but its LEVEL DEF could not be restored: %s",
                err.c_str());
            return false;
        }
    }
    else if (!hasEmbeddedContext || !ctx.present)
    {
        // Compatibility for old Stage/build saves: they did not embed strategic
        // context at all. If the matching strategic autosave still exists on the
        // same installation, reconnect it and reconstruct the pending mission.
        // A v3 context with an intentionally empty strategic JSON is the opening
        // standalone mission and must NOT be rebound to an unrelated autosave.
        // This is deliberately best-effort; new campaign saves are self-contained.
        namespace fs = std::filesystem;
        std::string missionStem;
        if (spell_map->IsLoaded())
            missionStem = fs::path(spell_map->map_path).stem().string();

        if (!missionStem.empty())
        {
            const std::string levelDefPath = FindLevelDefContainingMission(missionStem, spell_data);
            if (!levelDefPath.empty())
            {
                LevelData lvl;
                std::string err;
                LevelLoader loader;
                if (loader.LoadLevelDef(levelDefPath, lvl, &err))
                {
                    auto* candidate = new StrategicLevelFrame(this, lvl, true);
                    if (candidate->HasStrategicAutosave())
                    {
                        destroyOldStrategic();
                        m_strategicLevel = candidate;
                        candidate->LoadStrategicState();
                        candidate->RecoverPendingMissionFromLoadedBattle(missionStem);
                        candidate->Hide();
                        restoredStrategicContext = true;
                    }
                    else
                    {
                        candidate->Destroy();
                    }
                }
            }
        }
    }

    // A tactical save can intentionally have no strategic snapshot (the
    // campaign-opening mission is the important example).  Never leave an
    // unrelated hidden StrategicLevelFrame from an earlier load attached to
    // such a battle: mission completion would otherwise return to that stale
    // level instead of following the loaded mission's own campaign data.
    if (!restoredStrategicContext && m_strategicLevel)
        destroyOldStrategic();

    if (restoredStrategicContext && m_strategicLevel)
        m_strategicLevel->RestoreTacticalCompanyIdentities(*spell_map);

    SyncUiAfterTacticalLoad();
    if (hasEmbeddedContext && ctx.has_camera)
        spell_map->scroller.SetPos(ctx.camera_x, ctx.camera_y);
    return true;
}

// The packaged editor is a separate process. No live tactical state is sent.
bool MainFrame::LaunchStandaloneMapEditor(const std::filesystem::path& sourceMission)
{
    namespace fs = std::filesystem;
    wxWindow* dialogParent = IsShown() ? static_cast<wxWindow*>(this) : nullptr;
    const fs::path exeDir =
        fs::path(wxStandardPaths::Get().GetExecutablePath().ToStdWstring()).parent_path();

    // Portable: ./Editor/; development: ./external/map-editor/builds/x64/.
    fs::path editorExecutable;
    fs::path ancestor = exeDir;
    for (int depth = 0; depth < 8 && !ancestor.empty(); ++depth)
    {
        const std::vector<fs::path> candidates = {
            ancestor / "Editor" / "spellcross_map_editor.exe",
            ancestor / "external" / "map-editor" / "builds" / "x64" / "Release" / "spellcross_map_editor.exe",
            ancestor / "external" / "map-editor" / "builds" / "x64" / "Debug" / "spellcross_map_editor.exe"
        };
        for (const auto& candidate : candidates)
        {
            std::error_code ec;
            if (fs::is_regular_file(candidate, ec) && !ec)
            {
                editorExecutable = candidate;
                break;
            }
        }
        if (!editorExecutable.empty() || ancestor == ancestor.parent_path())
            break;
        ancestor = ancestor.parent_path();
    }

    if (editorExecutable.empty())
    {
        wxMessageBox("The Map Editor was not found.\n\n"
            "Expected Editor/spellcross_map_editor.exe beside Spellcross.exe.\n"
            "Please extract the complete combined Reloaded ZIP.",
            "Map Editor unavailable", wxOK | wxICON_ERROR, dialogParent);
        return false;
    }

    // Keep all argument strings alive until wxExecute has started the process.
    std::vector<std::wstring> args;
    args.push_back(editorExecutable.wstring());
    if (!sourceMission.empty())
    {
        fs::path missionPath = sourceMission;
        std::error_code ec;
        if (!fs::is_regular_file(missionPath, ec) || ec)
        {
            // Older saves may reference a moved DEF. Look up by original
            // filename; never pass the .scsave or the live tactical map.
            missionPath = spell_data
                ? FindSpellDataFile(fs::path(spell_data->spell_data_root),
                                   sourceMission.filename().string())
                : fs::path{};
        }
        ec.clear();
        if (missionPath.empty() || !fs::is_regular_file(missionPath, ec) || ec)
        {
            wxMessageBox(wxString("The original mission file was not found:\n") +
                wxString(sourceMission.wstring()) +
                "\n\nThe running game is unchanged.",
                "Missing mission", wxOK | wxICON_WARNING, dialogParent);
            return false;
        }
        args.emplace_back(L"--open-map");
        args.push_back(fs::absolute(missionPath).wstring());
    }

    // wxWidgets has no wxExecute(wxArrayString, ...) overload. Use its
    // documented, null-terminated wide-character argv form instead; this
    // also preserves paths containing spaces without manual quoting.
    std::vector<const wchar_t*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& arg : args)
        argv.push_back(arg.c_str());
    argv.push_back(nullptr);
    const long pid = wxExecute(argv.data(), wxEXEC_ASYNC);
    if (pid <= 0)
    {
        wxMessageBox("Could not launch the Map Editor.\n\n"
            "The running game has not been closed.",
            "Map Editor startup failed", wxOK | wxICON_ERROR, dialogParent);
        return false;
    }
    return true;
}

void MainFrame::OnOpenMapEditorFromBattle(wxCommandEvent&)
{
    namespace fs = std::filesystem;
    if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode())
    {
        wxMessageBox("Open a tactical mission first.",
            "Map Editor", wxOK | wxICON_INFORMATION, this);
        return;
    }
    const fs::path originalMission(spell_map->GetTopPath());
    if (originalMission.empty())
    {
        wxMessageBox("The original mission file could not be identified.",
            "Map Editor", wxOK | wxICON_WARNING, this);
        return;
    }

    wxMessageDialog prompt(this,
        "Exit the current battle and open its ORIGINAL mission in Map Editor?\n\n"
        "The editor will load the default mission from disk, not the "
        "units, damage or turns of your current game.\n\n"
        "Save your progress before leaving?",
        "Open current mission in Map Editor",
        wxYES_NO | wxCANCEL | wxICON_QUESTION);
    prompt.SetYesNoCancelLabels("Save and open", "Open without saving", "Cancel");
    const int answer = prompt.ShowModal();
    if (answer != wxID_YES && answer != wxID_NO)
        return;

    // Cancelling or failing the save does not leave the tactical game.
    if (answer == wxID_YES && !ShowUnifiedSaveGameDialog(this))
        return;

    // Only exit after the external editor process launched successfully.
    if (LaunchStandaloneMapEditor(originalMission))
        RequestApplicationExit("editor-launch");
}

// Launch the original English/Czech retail tutorial maps, not a fake
// demonstration of the campaign's first mission. Each stage is the matching
// TUT01..TUT04.DEF. TUT01.TUT contains additional scripted training gates
// not yet interpreted by the tactical engine.
bool MainFrame::StartTutorialStage(int stage)
{
    if (!spell_data || stage < 1 || stage > 4)
        return false;
    const wxString mission = wxString::Format("TUT%02d.DEF", stage);
    const auto path = FindSpellDataFile(std::filesystem::path(spell_data->spell_data_root),
                                       mission.ToStdString());
    if (path.empty())
    {
        wxMessageBox("Original tutorial resources are missing: " + mission,
                     "Tutorial", wxOK | wxICON_WARNING, this);
        return false;
    }
    if (m_strategicLevel)
    {
        auto* previous = m_strategicLevel;
        m_strategicLevel = nullptr;
        previous->Hide();
        previous->Destroy();
    }
    m_mission_end_flow = false;
    m_mission_result_pending_show = false;
    m_mission_result_visible = false;
    m_mission_result_stage = MissionResultStage::None;
    m_mission_end_req = SpellMap::MissionEndRequest();
    m_mission_earned_units.clear();
    m_tutorial_command = (stage == 1 ? 1 : 0);
    m_tutorial_command_shown = 0;
    m_tutorial_pressed_m = false;
    m_tutorial_pressed_rmb = false;
    m_tutorial_clicked_square = false;

    if (!LoadMapFromDefPath(path.wstring(), {}))
        return false;
    m_tutorial_stage = stage;
    StartTacticalGame();
    ShowTacticalWindow();
    if (stage == 1)
        UpdateTutorialGuide();
    return true;
}

// Interpret the retail TUT01.TUT training progression. The original script
// specifies EventText, WaitForInput(M/RMB), CenterOnSquare, LClickOnSquare,
// UnitToSquare, WaitObjDest, SeeSquare and TutorialEnd. These source-derived
// gates are intentionally separate from ordinary campaign missions.
void MainFrame::UpdateTutorialGuide()
{
    if (m_tutorial_stage != 1 || !spell_map || !spell_map->IsLoaded() ||
        m_tutorial_command < 1 || m_tutorial_command > 15 ||
        m_mission_end_flow || m_deployment_active || CheckMessageState())
        return;

    const int step = m_tutorial_command;
    if (m_tutorial_command_shown != step)
    {
        m_tutorial_command_shown = step;
        if (step == 4)
        {
            m_tutorial_pressed_m = false;
            m_tutorial_pressed_rmb = false;
        }
        if (step == 7)
            m_tutorial_clicked_square = false;

        // Only some TutCommand blocks contain EventText. Use the genuine
        // original text records from TEXTS.FS instead of translated surrogates.
        const bool hasText = (step >= 1 && step <= 4) ||
            step == 6 || step == 7 || step == 8 || step == 9 ||
            step == 10 || step == 11 || step == 12 || step == 13 || step == 14;
        if (hasText && spell_data && spell_data->texts)
        {
            const std::string key = wxString::Format("TUT01_%02d", step).ToStdString();
            if (SpellTextRec* msg = spell_data->texts->GetText(key.c_str()))
            {
                ShowMessage(msg, false, nullptr);
                return;
            }
        }
    }

    // Original TUT01.TUT blocks 1-3/6/8/10/14 only display a message.
    switch (step)
    {
        case 1: case 2: case 3: case 6: case 8: case 10: case 14:
            ++m_tutorial_command;
            break;
        case 4: // WaitForInput(M), WaitForInput(RMB)
            if (m_tutorial_pressed_m && m_tutorial_pressed_rmb)
                ++m_tutorial_command;
            break;
        case 5: // CenterOnSquare(581)
        {
            if (spell_map->x_size > 0)
            {
                MapXY dest(581 % spell_map->x_size, 581 / spell_map->x_size);
                spell_map->ScrollToTile(dest);
            }
            ++m_tutorial_command;
            if (canvas) canvas->Refresh();
            break;
        }
        case 7: // LClickOnSquare(868)
            if (m_tutorial_clicked_square)
                ++m_tutorial_command;
            break;
        case 9: // UnitToSquare(48,1115)
        case 13: // UnitToSquare(49,1386)
        {
            const int id = step == 9 ? 48 : 49;
            const int target = step == 9 ? 1115 : 1386;
            MapUnit* unit = spell_map->GetUnit(id);
            if (unit && spell_map->ConvXY(unit->coor) == target)
                ++m_tutorial_command;
            break;
        }
        case 11: // WaitObjDest(1372)
        {
            const int index = 1372;
            if (spell_map->x_size > 0 && index < spell_map->x_size * spell_map->y_size)
            {
                MapXY square(index % spell_map->x_size, index / spell_map->x_size);
                const MapSprite* tile = spell_map->GetTile(&square);
                if (!tile || !tile->L2)
                    ++m_tutorial_command;
            }
            break;
        }
        case 12: // SeeSquare(518)
            if (spell_map->x_size > 0 &&
                spell_map->TileIsVisible(518 % spell_map->x_size,
                                         518 / spell_map->x_size))
                ++m_tutorial_command;
            break;
        case 15: // TutorialEnd() explicitly completes the training lesson.
            m_tutorial_command = 16;
            if (spell_map->events)
            {
                for (auto* objective : spell_map->events->GetEvents())
                    if (objective && objective->is_objective)
                        objective->is_done = true;
                spell_map->CheckAndTriggerMissionEnd();
            }
            break;
        default: break;
    }
}

void MainFrame::OnMainMenuAction(FormMainMenuAction action)
{
    // Defer the actual work so that the mouse-click event handler in
    // FormMainMenu finishes before we destroy the menu (avoids use-after-free).
    CallAfter([this, action]() {

        // Launch the external editor without closing this menu or a paused game.
        if (action == FormMainMenuAction::OpenEditor)
        {
            LaunchStandaloneMapEditor();
            return;
        }

        // Continue and Load keep the painted menu alive until a successful
        // destination is ready. Native modal pickers must have a visible owner.
        if (!form_mmenu || m_applicationExitInProgress)
            return;
        const bool keepMenu = action == FormMainMenuAction::Continue ||
                              action == FormMainMenuAction::LoadGame ||
                              action == FormMainMenuAction::Tutorial;
        const auto finishMenuTransition = [this]() {
            wxFrame* destination = IsShown() ? static_cast<wxFrame*>(this)
                : static_cast<wxFrame*>(m_strategicLevel);
            if (!destination || destination->IsBeingDeleted() || !destination->IsShown())
                return;
            // The destination was already prepared during its first show.
            delete form_mmenu;
            form_mmenu = nullptr;
            m_mainMenuReturnToTactical = false;
            destination->Raise();
        };
        if(!keepMenu && form_mmenu)
        {
            delete form_mmenu;
            form_mmenu = NULL;
        }

        if (action != FormMainMenuAction::Tutorial &&
            action != FormMainMenuAction::Continue && action != FormMainMenuAction::LoadGame)
            m_tutorial_stage = 0;
        switch(action)
        {
            case FormMainMenuAction::TutorialBasic:
            case FormMainMenuAction::TutorialFirstContact:
            case FormMainMenuAction::TutorialMission1:
            case FormMainMenuAction::TutorialMission2:
            {
                const int stage = 1 + static_cast<int>(action) -
                                  static_cast<int>(FormMainMenuAction::TutorialBasic);
                if (!StartTutorialStage(stage))
                    ShowMainMenuWindow();
                break;
            }
            case FormMainMenuAction::Tutorial:
            {
                // Retail TUTORIAL.DEF exposes four training missions. The
                // original TUTMNU.LZ provides a separate tutorial menu image.
                // Use a native dialog until that resource is rendered directly.
                wxArrayString lessons;
                lessons.Add("BASIC (TUT01)");
                lessons.Add("FIRST CONTACT (TUT02)");
                lessons.Add("MISSION 1 (TUT03)");
                lessons.Add("MISSION 2 (TUT04)");
                int stage = 0;
                {
                    wxSingleChoiceDialog choose(form_mmenu->GetWindow(), "Select a tutorial mission",
                                                "Original Spellcross Tutorial", lessons);
                    if (choose.ShowModal() == wxID_OK)
                        stage = choose.GetSelection() + 1;
                }
                if (stage && StartTutorialStage(stage))
                    finishMenuTransition();
                break;
            }
            case FormMainMenuAction::NewGame:
            {
                m_tutorial_stage = 0;
                if(!spell_data)
                    break;

                // New Game starts with the standalone M01_01A escape mission.
                // A previously loaded strategic campaign can still exist as a
                // hidden frame behind the main menu; keeping it would make the
                // opening mission return to that old level when it ends.
                if (m_strategicLevel)
                {
                    StrategicLevelFrame* old = m_strategicLevel;
                    m_strategicLevel = nullptr;
                    old->Hide();
                    old->Destroy();
                }
                m_mission_end_flow = false;
                m_mission_result_pending_show = false;
                m_mission_result_visible = false;
                m_mission_result_stage = MissionResultStage::None;
                m_mission_end_req = SpellMap::MissionEndRequest();

                std::filesystem::path root = std::filesystem::path(spell_data->spell_data_root);
                auto def_path = FindSpellDataFile(root, "M01_01A.DEF");
                if(def_path.empty())
                {
                    wxMessageBox("Mission M01_01A.DEF not found.", "Main menu", wxOK | wxICON_WARNING, this);
                    ShowMainMenuWindow();
                    break;
                }

                // Play level intro video (L_01.CAN or similar) before the first mission
                {
                    std::string levelDefPath = FindLevelDefContainingMission("M01_01A", spell_data);
                    if (!levelDefPath.empty())
                    {
                        LevelData lvlIntro;
                        std::string err;
                        LevelLoader loader;
                        if (loader.LoadLevelDef(levelDefPath, lvlIntro, &err) &&
                            !lvlIntro.intro_video.empty() && lvlIntro.intro_video != "none")
                        {
                            if (!FindWindowById(ID_VIDEO_BOX_WIN) && spell_data)
                            {
                                ShowTacticalWindow();
                                try {
                                    form_video_box = new FormVideoBox(
                                        canvas, ID_VIDEO_BOX_WIN, spell_data,
                                        lvlIntro.intro_video, 2);
                                } catch (const std::exception& ex) {
                                    wxLogWarning("[VIDEO] New game intro %s failed: %s",
                                        lvlIntro.intro_video.c_str(), ex.what());
                                    // Continue the mission even if the introductory movie failed.
                                }
                            }
                        }
                    }
                }

                if(LoadMapFromDefPath(def_path.wstring(), {}))
                {
                    StartTacticalGame();
                    ShowTacticalWindow();
                }
                else
                {
                    ShowMainMenuWindow();
                }
                break;
            }
            case FormMainMenuAction::Continue:
            {
                // If the main menu was opened from an already running tactical
                // battle (ESC), Continue must resume that exact in-memory state.
                // Reloading GetTopPath()/DEF here restarts the mission and loses
                // the current turn/unit/event state.
                if (!form_mmenu)
                    break; // an already queued second click must not reload the game
                const bool resumeInMemory = m_mainMenuReturnToTactical &&
                    spell_map && spell_map->IsLoaded() && spell_map->isGameMode();
                bool loaded = false;
                if (resumeInMemory)
                {
                    m_mainMenuReturnToTactical = false;
                    ShowTacticalWindow();
                    loaded = true;
                }
                else
                    loaded = LoadContinueGame();

                if (!loaded)
                {
                    wxMessageBox(spellcross_ui_locale::Tr("resume.load_failed",
                        "No saved game could be resumed."), "Spellcross",
                        wxOK | wxICON_INFORMATION, form_mmenu->GetWindow());
                    break;
                }
                finishMenuTransition();
                break;
            }
            case FormMainMenuAction::LoadGame:
            {
                // Use the exact same picker/dispatch path as Strategic -> File
                // -> Load game, so tactical, remake strategic and original DOS
                // saves behave identically from either screen.
                // The picker is modal to the actual visible menu, not the
                // hidden tactical frame. Cancel leaves the same menu intact.
                if (ShowUnifiedLoadGameDialog(form_mmenu->GetWindow()))
                {
                    m_tutorial_stage = 0;
                    finishMenuTransition();
                }
                break;
            }
            case FormMainMenuAction::Credits:
            {
                // Legacy video window is owned by the tactical canvas. Show its
                // host only for the cutscene; the menu reopens afterwards.
                ShowTacticalWindow();
                if (!FindWindowById(ID_VIDEO_BOX_WIN) && spell_data)
                {
                    try {
                        const bool czech = spell_data->GetTextLanguage() == SpellLang::CZE;
                        form_video_box = new FormVideoBox(canvas, ID_VIDEO_BOX_WIN, spell_data,
                            spellcross_menu_video::Credits(czech), 2);
                        m_reopen_mmenu_after_video = true;
                    } catch (const std::exception& ex) {
                        wxMessageBox(wxString::FromUTF8(ex.what()), "Credits", wxOK | wxICON_WARNING, this);
                        HideTacticalWindow();
                        ShowMainMenuWindow();
                    }
                }
                break;
            }
            case FormMainMenuAction::Intro:
            {
                ShowTacticalWindow();
                if (!FindWindowById(ID_VIDEO_BOX_WIN) && spell_data)
                {
                    try {
                        const bool czech = spell_data->GetTextLanguage() == SpellLang::CZE;
                        form_video_box = new FormVideoBox(canvas, ID_VIDEO_BOX_WIN, spell_data,
                            spellcross_menu_video::Intro(czech), 2);
                        m_reopen_mmenu_after_video = true;
                    } catch (const std::exception& ex) {
                        wxMessageBox(wxString::FromUTF8(ex.what()), "Intro", wxOK | wxICON_WARNING, this);
                        HideTacticalWindow();
                        ShowMainMenuWindow();
                    }
                }
                break;
            }
            case FormMainMenuAction::Exit:
                RequestApplicationExit("main-menu-exit");
                return;
            default:
                break;
        }

        // Never activate a hidden tactical canvas after a cancelled picker.
        if (form_mmenu && form_mmenu->GetWindow()->IsShown())
        {
            form_mmenu->GetWindow()->Raise();
            form_mmenu->GetWindow()->SetFocus();
        }
        else if(canvas && IsShown())
            canvas->SetFocus();
    });
}

// on reset view range in game mode
void MainFrame::OnResetUnitView(wxCommandEvent& event)
{
    if(!spell_map->IsLoaded())
        return;

    spell_map->unit_view->ClearUnitsView(SpellMap::ViewRange::ClearMode::RESET);
    spell_map->InvalidateUnitsView();
    canvas->Refresh();
}

// The menu and keyboard share the same single-unit tactical policy.
bool MainFrame::CanCycleTacticalRangeView()
{
    return spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
        !spell_map->IsGroupMode() && !inSubForm() && !m_deployment_active &&
        !m_mission_end_flow && !m_mission_result_visible && !m_inspectUnit &&
        !m_nativeMenuOpen;
}

void MainFrame::CycleTacticalRangeView()
{
    if (!CanCycleTacticalRangeView()) return;
    spell_map->SetUnitRangeViewMode(SpellMap::UNIT_RANGE_INCREMENT);
    if (canvas) canvas->Refresh(false);
}

void MainFrame::OnSelectUnitView(wxCommandEvent& event)
{
    // Native menus may dispatch a command before MENU_CLOSE on some ports.
    // The explicit menu command is valid even while that menu is closing.
    if (spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
        !spell_map->IsGroupMode() && !inSubForm() && !m_deployment_active &&
        !m_mission_end_flow && !m_mission_result_visible && !m_inspectUnit)
    {
        spell_map->SetUnitRangeViewMode(SpellMap::UNIT_RANGE_INCREMENT);
        if (canvas) canvas->Refresh(false);
    }
}

static bool g_cutscene_handled = false;

static bool IsIntroEscapeMission(const SpellMap* map)
{
    if (!map) return false;
    std::wstring stem = std::filesystem::path(map->map_path).stem().wstring();
    for (auto& ch : stem) ch = (wchar_t)towupper(ch);
    return stem == L"M01_01" || stem == L"M01_01A" || stem == L"LEVEL_01" ||
        stem == L"LEVEL1_1" || stem == L"LEVEL_01_01";
}


void MainFrame::ShowMissionResultOverlay()
{
    m_mission_result_pending_show = false;
    m_mission_result_stats = spell_map ? spell_map->GetMissionLossStats() : SpellMap::MissionLossStats{};
    m_mission_result_visible = true;
    if (spell_data && spell_data->gres.cur_pointer && spell_data->gres.cur_pointer->IsOk())
        SetCursor(*spell_data->gres.cur_pointer);
    else
        SetCursor(*wxSTANDARD_CURSOR);
    m_mission_result_stage = MissionResultStage::Debrief;
    m_mission_debrief_scroll_line = 0;
    m_mission_debrief_dragging = false;
    m_mission_debrief_lines.clear();
    if (m_mission_end_req.text && spell_data && spell_data->font)
    {
        const auto chunks = m_mission_end_req.text->WordWrap(
            spell_data->font, spellcross_mission_debrief::TextWidth);
        for (const auto& line : chunks)
            m_mission_debrief_lines.emplace_back(line.text);
    }
    if (m_mission_debrief_lines.empty())
        m_mission_debrief_lines.push_back(m_mission_end_req.success
            ? spellcross_ui_locale::Tr("result.debrief_success", "Mission accomplished.")
            : spellcross_ui_locale::Tr("result.debrief_failed", "Mission failed."));
    // Two timer ticks are enough to get past the input event that triggered the
    // final objective/death.  This makes the result page a real modal step
    // instead of allowing a click-through straight into Strategic Level.
    m_mission_result_input_guard = 2;

    // Mission-end presentation is deliberately drawn directly into the tactical
    // canvas.  Do not use FormMsgBox here: creating a child window from the same
    // mouse event that completes a mission can immediately close that child and
    // advance the flow before it is ever painted (the bug seen in v20-v22).
    if (canvas)
    {
        canvas->SetFocus();
        canvas->Refresh();
        canvas->Update();
    }
}

void MainFrame::DismissMissionResultOverlay()
{
    if (!m_mission_result_visible || m_mission_result_input_guard > 0)
        return;

    if (m_mission_result_stage == MissionResultStage::Debrief)
    {
        // The campaign-opening Escape mission goes from the debrief directly to
        // Alexander's video, matching the DOS flow.  Normal campaign missions
        // show the losses table as a second page.
        if (IsIntroEscapeMission(spell_map) && !m_strategicLevel)
        {
            m_mission_result_visible = false;
            m_mission_result_stage = MissionResultStage::None;
            if (canvas) canvas->Refresh();
            StartMissionEndFlow();
            return;
        }

        m_mission_result_stage = MissionResultStage::Statistics;
        m_mission_debrief_dragging = false;
        m_mission_result_input_guard = 2;
        if (canvas)
        {
            canvas->Refresh();
            canvas->Update();
        }
        return;
    }

    m_mission_result_visible = false;
    m_mission_result_stage = MissionResultStage::None;
    if (canvas) canvas->Refresh();
    StartMissionEndFlow();
}

void MainFrame::DrawMissionResultOverlay(wxDC& dc)
{
    if (!m_mission_result_visible || !spell_data || !spell_data->font || !canvas)
        return;

    SpellGraphicItem* titleItem = spell_data->gres.GetResource(
        m_mission_end_req.success ? "M_ACCOMP" : "M_FAILED");

    const wxSize cs = canvas->GetClientSize();
    const double scale = std::min(cs.GetWidth() / 640.0, cs.GetHeight() / 480.0);
    if (scale <= 0.0) return;
    const int ox = (cs.GetWidth() - (int)std::lround(640.0 * scale)) / 2;
    const int oy = (cs.GetHeight() - (int)std::lround(480.0 * scale)) / 2;
    auto X = [&](int v) { return ox + (int)std::lround(v * scale); };
    auto Y = [&](int v) { return oy + (int)std::lround(v * scale); };

    const wxColour text(218, 222, 211);

    // The original FS filename is M_ACCOMP.LZ/M_FAILED.LZ, but AddRaw stores
    // these as extensionless resources.  Draw the original asset whenever it
    // is available.  If an installation is genuinely missing it, keep the
    // result page visible with a text heading instead of creating an invisible
    // modal screen.
    bool titleDrawn = false;
    if (titleItem)
    {
        std::unique_ptr<wxBitmap> titleNative(titleItem->Render(true));
        if (titleNative && titleNative->IsOk())
        {
            wxBitmap title = ScaleNearest(*titleNative, scale);
            dc.DrawBitmap(title, X(150), Y(10), true);
            titleDrawn = true;
        }
    }

    auto drawText = [&](const wxString& str, int x, int y, int w, bool centered)
    {
        wxBitmap b = MakeSpellTextBitmap(spell_data->font, str, text, w, centered);
        if (!b.IsOk()) return;
        b = ScaleNearest(b, scale);
        dc.DrawBitmap(b, X(x), Y(y), true);
    };

    if (!titleDrawn)
    {
        wxLogWarning("Mission result title resource is missing; using text fallback.");
        drawText(m_mission_end_req.success ? spellcross_ui_locale::Tr("result.accomplished", "MISSION ACCOMPLISHED") : spellcross_ui_locale::Tr("result.failed", "MISSION FAILED"),
            150, 35, 340, true);
    }

    if (m_mission_result_stage == MissionResultStage::Debrief)
    {
        // Render the debrief in the same original battlefield message-frame
        // graphics used by Spellcross (RAM2ROH/RAM2HORZ/RAM2VERT).  Keeping it
        // inside the canvas makes this page deterministic after save/load and
        // prevents the old child-window click-through race.
        // Stay inside the 640x480 tactical viewport. The old panelH was
        // 32 + ALL wrapped lines * lineH, making the level-09 narration
        // overlap the HUD and continue beyond the visible screen (#178).
        const int lineH = (std::max)(1, spell_data->font->GetHeight()) + 1;
        const auto layout = spellcross_mission_debrief::Compute(
            lineH, static_cast<int>(m_mission_debrief_lines.size()));
        const int panelW = layout.panel_width;
        const int panelH = layout.panel_height;
        const int panelX = layout.panel_x;
        const int panelY = layout.panel_y;
        const int innerW = layout.text_width;
        const int firstLine = spellcross_mission_debrief::ClampScroll(
            m_mission_debrief_scroll_line, layout);

        // Recreate the original message-box background from the already
        // rendered battlefield and run it through the same dark palette filter
        // as FormMsgBox.  This keeps the terrain visible underneath instead of
        // replacing it with an opaque green rectangle.
        const int bgX = X(panelX);
        const int bgY = Y(panelY);
        const int bgW = std::max(1, (int)std::lround(panelW * scale));
        const int bgH = std::max(1, (int)std::lround(panelH * scale));
        if (spell_map && spell_map->terrain && bgW > 0 && bgH > 0)
        {
            std::vector<uint8_t> bg(static_cast<size_t>(bgW) * static_cast<size_t>(bgH));
            spell_map->GetRender(bg.data(), bgW, bgH, bgX, bgY);
            for (uint8_t& px : bg)
                px = spell_map->terrain->filter.darkpal[px];

            uint8_t* pal = reinterpret_cast<uint8_t*>(spell_map->terrain->pal);
            wxBitmap darkBg(bgW, bgH, 24);
            wxNativePixelData pdata(darkBg);
            wxNativePixelData::Iterator it(pdata);
            size_t src = 0;
            for (int y = 0; y < bgH; ++y)
            {
                uint8_t* scan = it.m_ptr;
                for (int x = 0; x < bgW; ++x, ++src)
                {
                    const uint8_t idx = bg[src];
                    *scan++ = pal[idx * 3 + 2];
                    *scan++ = pal[idx * 3 + 1];
                    *scan++ = pal[idx * 3 + 0];
                }
                it.OffsetY(pdata, 1);
            }
            dc.DrawBitmap(darkBg, bgX, bgY, false);
        }

        // Compose only the metallic frame and text at native 640x480 size,
        // then scale that finished overlay as one bitmap.  A colour key keeps
        // the centre transparent so the darkened battlefield remains visible.
        const wxColour maskColour(255, 0, 255);
        wxBitmap panel(panelW, panelH, 24);
        wxMemoryDC mem;
        mem.SelectObject(panel);
        mem.SetBackground(wxBrush(maskColour));
        mem.Clear();

        auto drawNativePanel = [&](SpellGraphicItem* item, int x, int y)
        {
            if (!item) return;
            std::unique_ptr<wxBitmap> native(item->Render(true));
            if (!native || !native->IsOk()) return;
            mem.DrawBitmap(*native, x, y, true);
        };

        auto* corn = spell_data->gres.wm_frame_corner;
        auto* horz = spell_data->gres.wm_frame_horz;
        auto* vert = spell_data->gres.wm_frame_vert;
        if (corn && horz && vert)
        {
            const int cw = std::max(1, corn->x_size);
            const int ch = std::max(1, corn->y_size);
            for (int x = cw; x < panelW - cw; x += std::max(1, horz->x_size))
            {
                drawNativePanel(horz, x, 0);
                drawNativePanel(horz, x, panelH - horz->y_size);
            }
            for (int y = ch; y < panelH - ch; y += std::max(1, vert->y_size))
            {
                drawNativePanel(vert, 0, y);
                drawNativePanel(vert, panelW - cw, y);
            }
            drawNativePanel(corn, 0, 0);
            drawNativePanel(corn, panelW - cw, 0);
            drawNativePanel(corn, 0, panelH - ch);
            drawNativePanel(corn, panelW - cw, panelH - ch);
        }

        // Draw only the visible page, never off-canvas rows; all original
        // text stays in m_mission_debrief_lines for wheel/keyboard scrolling.
        for (int i = 0; i < layout.visible_lines; ++i)
        {
            const wxString& line = m_mission_debrief_lines[firstLine + i];
            if (line.empty()) continue; // preserve authored paragraph breaks
            wxBitmap lineBmp = MakeSpellTextBitmap(
                spell_data->font, line, text, innerW, true);
            if (lineBmp.IsOk())
                mem.DrawBitmap(lineBmp, spellcross_mission_debrief::TextX,
                    spellcross_mission_debrief::TextY + i * lineH, true);
        }

        if (layout.max_scroll_line > 0)
        {
            // An unobtrusive scrollbar inside the right frame margin.
            // Clicking the track jumps to that section; dragging the mouse
            // wheel / using PgUp/PgDn, arrows, Home/End also scrolls.
            const int trackH = layout.ScrollbarHeight();
            const int barX = spellcross_mission_debrief::ScrollbarX;
            const int barY = spellcross_mission_debrief::ScrollbarY;
            const int thumbH = (std::min)(trackH, (std::max)(12,
                trackH * layout.visible_lines / layout.total_lines));
            const int thumbY = barY + (trackH - thumbH) *
                firstLine / layout.max_scroll_line;
            mem.SetPen(wxPen(wxColour(96, 104, 91)));
            mem.SetBrush(wxBrush(wxColour(20, 29, 21)));
            mem.DrawRectangle(barX, barY, 8, trackH);
            mem.SetPen(wxPen(wxColour(190, 193, 174)));
            mem.SetBrush(wxBrush(wxColour(141, 151, 133)));
            mem.DrawRectangle(barX + 1, thumbY, 6, thumbH);

            wxBitmap indicator = MakeSpellTextBitmap(spell_data->font,
                wxString::Format("%d/%d", firstLine + 1, layout.total_lines),
                text, 94, true);
            if (indicator.IsOk())
                mem.DrawBitmap(indicator, (panelW - 94) / 2,
                    panelH - spellcross_mission_debrief::FooterHeight + 4, true);
        }
        mem.SelectObject(wxNullBitmap);
        panel.SetMask(new wxMask(panel, maskColour));

        panel = ScaleNearest(panel, scale);
        dc.DrawBitmap(panel, X(panelX), Y(panelY), true);
        return;
    }

    SpellGraphicItem* statItem = spell_data->gres.GetResource("WM_STAT");
    bool statDrawn = false;
    if (statItem)
    {
        std::unique_ptr<wxBitmap> statNative(statItem->Render(true));
        if (statNative && statNative->IsOk())
        {
            wxBitmap stats = ScaleNearest(*statNative, scale);
            dc.DrawBitmap(stats, X(116), Y(103), true);
            statDrawn = true;
        }
    }
    if (!statDrawn)
    {
        wxLogWarning("Mission result statistics resource WM_STAT is missing; using visible fallback panel.");
        dc.SetPen(wxPen(wxColour(135, 135, 135)));
        dc.SetBrush(wxBrush(wxColour(12, 18, 12)));
        dc.DrawRectangle(X(116), Y(103),
            (int)std::lround(408 * scale), (int)std::lround(175 * scale));
    }

    // WM_STAT.LZ native grid: x=116..523, y=103..277 in 640x480 space.
    drawText(spellcross_ui_locale::Tr("result.alliance_losses", "Alliance - losses"), 116 + 113, 103 + 25, 132, true);
    drawText(spellcross_ui_locale::Tr("result.enemy_losses", "Dark Side - losses"), 116 + 246, 103 + 25, 144, true);

    const wxString labels[4] = { spellcross_ui_locale::Tr("result.light", "Light units"), spellcross_ui_locale::Tr("result.heavy", "Heavy units"), spellcross_ui_locale::Tr("result.air", "Air units"), spellcross_ui_locale::Tr("result.commanders", "Commanders") };
    const int alliance[4] = { m_mission_result_stats.alliance_light, m_mission_result_stats.alliance_heavy,
        m_mission_result_stats.alliance_air, m_mission_result_stats.alliance_commanders };
    const int enemy[4] = { m_mission_result_stats.enemy_light, m_mission_result_stats.enemy_heavy,
        m_mission_result_stats.enemy_air, m_mission_result_stats.enemy_commanders };
    const int rowY[4] = { 53, 79, 106, 133 };
    for (int i = 0; i < 4; ++i)
    {
        drawText(labels[i], 116 + 18, 103 + rowY[i], 90, false);
        drawText(wxString::Format("%d", alliance[i]), 116 + 113, 103 + rowY[i], 132, true);
        drawText(wxString::Format("%d", enemy[i]), 116 + 246, 103 + rowY[i], 144, true);
    }
}

void MainFrame::StartMissionEndFlow()
{
    // 1) Pokud je video, přehraj ho a až pak pokračuj
    if (!m_mission_end_req.movie_path.empty())
    {

        // přehraj cutscénu
        bool video_ok = false;
        if (!FindWindowById(ID_VIDEO_BOX_WIN))
        {
            try
            {
                form_video_box = new FormVideoBox(
                    canvas,
                    ID_VIDEO_BOX_WIN,
                    spell_data,
                    std::string(m_mission_end_req.movie_path.begin(), m_mission_end_req.movie_path.end()),
                    2
                );
                video_ok = true;
            }
            catch (const std::exception& ex)
            {
                wxLogMessage("StartMissionEndFlow: video failed: %s", ex.what());
                form_video_box = nullptr;
            }
        }

        if (video_ok)
        {
            g_cutscene_handled = false;
            canvas->Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnCutsceneClosed, this, ID_VIDEO_BOX_WIN);
            return;
        }

        // Video failed to load – fall through to strategic level
    }

    // 2) Bez videa – rovnou přejdi na strategickou
    OpenStrategicAndLoadNext();
}

void MainFrame::PlayCutsceneFromStrategic(const std::string& video_entry_name)
{
    if (video_entry_name.empty() || !spell_data)
        return;

    // Mission endings, chapter outros and the next chapter's intros may all
    // request movies in the same call stack. Creating a new FormVideoBox here
    // used to destroy the previous one and then show the strategic wxFrame
    // ABOVE the canvas-hosted movie (audio-only symptom reported in #53).
    m_strategicCutsceneQueue.push_back(video_entry_name);
    if (!m_strategicCutscenePlaying && !m_strategicCutsceneScheduled)
    {
        m_strategicCutsceneScheduled = true;
        CallAfter([this]() {
            m_strategicCutsceneScheduled = false;
            PlayNextStrategicCutscene();
        });
    }
}

bool MainFrame::HasPendingStrategicCutscenes() const
{
    return m_strategicCutscenePlaying || m_strategicCutsceneScheduled ||
        !m_strategicCutsceneQueue.empty() || m_campaignCompletionPending || m_missionStartAfterCutscenes;
}

void MainFrame::StartTacticalGameAfterStrategicCutscenes()
{
    if (HasPendingStrategicCutscenes())
    {
        m_missionStartAfterCutscenes = true;
        return;
    }
    StartTacticalGame();
    ShowTacticalWindow();
}

void MainFrame::CompleteCampaignAfterCutscenes()
{
    if (m_campaignCompletionPending)
        return;

    // #181: final LEVEL_10 completion is a different destination from an
    // ordinary chapter. Keep the parent strategic frame alive until every
    // original cutscene has finished; do not reopen its exhausted territory map.
    m_campaignDefeatPending = false;
    m_campaignCompletionPending = true;
    const bool czech = spell_data && spell_data->GetTextLanguage() == SpellLang::CZE;
    for (const char* clip : spellcross_menu_video::Victory(czech))
        PlayCutsceneFromStrategic(clip);
    if (!m_strategicCutscenePlaying && !m_strategicCutsceneScheduled)
    {
        m_strategicCutsceneScheduled = true;
        CallAfter([this]() {
            m_strategicCutsceneScheduled = false;
            PlayNextStrategicCutscene();
        });
    }
}

void MainFrame::FailCampaignAfterCutscenes()
{
    if (m_campaignCompletionPending)
        return;
    m_campaignDefeatPending = true;
    m_campaignCompletionPending = true;
    PlayCutsceneFromStrategic(spellcross_menu_video::Defeat());
}

void MainFrame::PlayNextStrategicCutscene()
{
    if (m_strategicCutscenePlaying)
        return;

    while (!m_strategicCutsceneQueue.empty())
    {
        const std::string entry = m_strategicCutsceneQueue.front();
        m_strategicCutsceneQueue.erase(m_strategicCutsceneQueue.begin());

        // FormVideoBox is a child of this frame's canvas. It cannot be visible
        // above a separate top-level strategic window, so temporarily show the
        // canvas and hide strategic UI for the WHOLE cutscene queue.
        if (m_strategicLevel)
            m_strategicLevel->Hide();
        ShowTacticalWindow();

        try
        {
            form_video_box = new FormVideoBox(canvas, ID_VIDEO_BOX_WIN,
                spell_data, entry, 2);
            m_strategicCutscenePlaying = true;
            canvas->Bind(wxEVT_CLOSE_WINDOW,
                &MainFrame::OnStrategicCutsceneClosed, this, ID_VIDEO_BOX_WIN);
            return;
        }
        catch (const std::exception& ex)
        {
            form_video_box = nullptr;
            wxLogWarning("[VIDEO] Skipped strategic cutscene %s: %s",
                entry.c_str(), ex.what());
            // Continue with the following queued clip rather than abandoning
            // the transition with both gameplay windows hidden.
        }
    }

    // The final chapter has no LEVEL_11.DEF. Once its entire ordered outro
    // queue has completed, show congratulations and return to the MAIN menu,
    // never the inert LEVEL_10 strategic territory map (#181).
    if (m_campaignCompletionPending)
    {
        const bool defeated = m_campaignDefeatPending;
        m_campaignDefeatPending = false;
        m_campaignCompletionPending = false;
        HideTacticalWindow();

        if (m_strategicLevel)
        {
            m_strategicLevel->Show();
            m_strategicLevel->Raise();
        }
        wxWindow* owner = m_strategicLevel
            ? static_cast<wxWindow*>(m_strategicLevel)
            : static_cast<wxWindow*>(this);
        spellcross_dialog_ui::ShowThemedMessage(
            defeated ? "The Spellcross campaign has been lost." :
                "Congratulations!\n\nYou have completed the Spellcross campaign.",
            defeated ? "Campaign Defeat" : "Campaign Complete",
            wxOK | wxICON_INFORMATION, owner);

        if (m_strategicLevel)
        {
            auto* finished = m_strategicLevel;
            m_strategicLevel = nullptr;
            finished->Hide();
            finished->Destroy();
        }
        m_mainMenuReturnToTactical = false;
        ShowMainMenuWindow();
        return;
    }

    // A mission intro is a different destination from chapter/end videos.
    // Begin deployment only after the queue drains, including skipped clips.
    if (m_missionStartAfterCutscenes)
    {
        m_missionStartAfterCutscenes = false;
        StartTacticalGame();
        ShowTacticalWindow();
        return;
    }

    // Only the final clip returns to the new/current strategic frame.
    HideTacticalWindow();
    if (m_strategicLevel)
    {
        m_strategicLevel->Show();
        m_strategicLevel->Raise();
        // Chapter-intro events (including reinforcements and attacks) belong
        // to the new map. Never display them during the previous chapter's
        // finale or over the outgoing/incoming cutscenes.
        m_strategicLevel->RunDeferredChapterIntroEvents();
    }
}

void MainFrame::OnStrategicCutsceneClosed(wxCloseEvent& ev)
{
    ev.Skip(false);
    canvas->Unbind(wxEVT_CLOSE_WINDOW,
        &MainFrame::OnStrategicCutsceneClosed, this, ID_VIDEO_BOX_WIN);
    if (form_video_box)
    {
        delete form_video_box;
        form_video_box = nullptr;
    }
    m_strategicCutscenePlaying = false;
    // Wait until the wxCloseEvent dispatch is finished before creating
    // another movie window (and its media/audio resources).
    CallAfter([this]() { PlayNextStrategicCutscene(); });
}

// Forward declarations for helpers defined later in this file
static std::string FindLevelDefContainingMission(const std::string& missionStem,
    const SpellData* spellData);

// --- tactical camera edge-pan and Win32 cursor confinement ---
void MainFrame::UpdateTacticalEdgePan(std::chrono::steady_clock::time_point now)
{
    double seconds = 0.0;
    if (m_lastEdgePanTick != std::chrono::steady_clock::time_point{})
        seconds = std::chrono::duration<double>(now - m_lastEdgePanTick).count();
    m_lastEdgePanTick = now;

    // All camera controls share the same modal/focus restrictions. Do not pan
    // underneath menus, dialogs, inspection, results or another application.
    if (!canvas || !spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode() ||
        !IsShownOnScreen() || !IsActive() || IsIconized() || m_nativeMenuOpen ||
        inSubForm() || m_mission_end_flow || m_mission_result_visible ||
        m_boxSelectPending || (m_rightPressActive && !m_rightRangeActive) ||
        m_inspectUnit)
    {
        m_edgePan.Reset();
        return;
    }

    // Prefer keyboard panning whenever an arrow is held; never mix the
    // keyboard vector with an edge hot zone under the stationary mouse.
    // wxGetKeyState is not tied to which child window currently has focus.
    const bool left = wxGetKeyState(WXK_LEFT);
    const bool right = wxGetKeyState(WXK_RIGHT);
    const bool up = wxGetKeyState(WXK_UP);
    const bool down = wxGetKeyState(WXK_DOWN);
    const bool keyboardActive = left || right || up || down;
    spellcross_tactical::EdgePanDirection direction{};

    if (keyboardActive)
        direction = spellcross_tactical::KeyboardPanDirection(left, right, up, down);
    else
    {
        if (QuickUnitOverlayContains(canvas->ScreenToClient(wxGetMousePosition())))
        {
            m_edgePan.Reset();
            return;
        }
        const wxMouseState buttons = wxGetMouseState();
        if (buttons.LeftIsDown() || (buttons.RightIsDown() && !m_rightRangeActive))
        {
            m_edgePan.Reset();
            return;
        }
        // Both cursor and frame geometry must use native screen pixels on
        // Windows. Keep the existing edge-pan hot zones/menu/HUD behaviour.
        int mouseX = 0, mouseY = 0, frameLeft = 0, frameTop = 0;
        int frameWidth = 0, frameHeight = 0;
#ifdef _WIN32
        POINT mouse{};
        RECT frame{};
        if (!::GetCursorPos(&mouse) ||
            !::GetWindowRect(static_cast<HWND>(GetHandle()), &frame))
        {
            m_edgePan.Reset();
            return;
        }
        mouseX = mouse.x;
        mouseY = mouse.y;
        frameLeft = frame.left;
        frameTop = frame.top;
        frameWidth = frame.right - frame.left;
        frameHeight = frame.bottom - frame.top;
#else
        const wxPoint mouse = wxGetMousePosition();
        const wxRect frame = GetScreenRect();
        mouseX = mouse.x;
        mouseY = mouse.y;
        frameLeft = frame.GetLeft();
        frameTop = frame.GetTop();
        frameWidth = frame.GetWidth();
        frameHeight = frame.GetHeight();
#endif
        if (frameWidth <= 0 || frameHeight <= 0)
        {
            m_edgePan.Reset();
            return;
        }
        direction = spellcross_tactical::EdgePanAtScreen(
            mouseX, mouseY, frameLeft, frameTop, frameWidth,
            frameHeight, FromDIP(40));
    }

    const int displayScale = spellcross_display::Current().scale_percent;
    // Preserve perceived speed at every zoom/DPI, for mouse and keyboard.
    const double mapPixelsPerScreenPixel = 10000.0 /
        (static_cast<double>(displayScale) * TacticalZoomPercent());
    const auto [stepX, stepY] = m_edgePan.Advance(
        direction, seconds, mapPixelsPerScreenPixel);
    if (stepX == 0 && stepY == 0)
        return;

    const auto before = spell_map->scroller.GetScroll();
    spell_map->scroller.PanBy(stepX, stepY);
    const auto [mapWidth, mapHeight] = spell_map->GetMapSurfaceSize();
    const auto [viewWidth, viewHeight] = spell_map->scroller.GetSurface();
    spell_map->scroller.CheckScroll(0, 0,
        (std::max)(0, mapWidth - viewWidth),
        (std::max)(0, mapHeight - viewHeight));
    if (spell_map->scroller.GetScroll() != before)
        canvas->Refresh(false);
}

void MainFrame::ReleaseTacticalCursorClip()
{
#ifdef _WIN32
    if (!m_tacticalCursorClipped)
        return;
    if (m_savedCursorClipValid)
    {
        const RECT previous = {
            m_savedCursorClip.GetLeft(), m_savedCursorClip.GetTop(),
            m_savedCursorClip.GetRight() + 1, m_savedCursorClip.GetBottom() + 1 };
        ::ClipCursor(&previous);
    }
    else
        ::ClipCursor(nullptr);
    m_tacticalCursorClipped = false;
    m_savedCursorClipValid = false;
    m_currentCursorClip = wxRect();
#endif
}

void MainFrame::UpdateTacticalCursorClip()
{
#ifdef _WIN32
    const bool active = m_confineTacticalCursor && !m_applicationExitInProgress &&
        canvas && canvas->IsShownOnScreen() && IsShownOnScreen() && IsActive() &&
        !IsIconized() && !m_nativeMenuOpen && spell_map && spell_map->IsLoaded() &&
        spell_map->isGameMode() && !m_mission_end_flow && !m_mission_result_visible &&
        !inSubForm();
    if (!active)
    {
        ReleaseTacticalCursorClip();
        return;
    }

    // Native Win32 screen coordinates, so multi-monitor DPI conversion does
    // not interfere with ClipCursor. Include the title/menu area; a canvas-
    // only clip would make the restored top menu impossible to reach.
    RECT windowRect{};
    if (!::GetWindowRect(static_cast<HWND>(GetHandle()), &windowRect) ||
        windowRect.right <= windowRect.left || windowRect.bottom <= windowRect.top)
    {
        ReleaseTacticalCursorClip();
        return;
    }
    const wxRect targetClip(windowRect.left, windowRect.top,
        windowRect.right - windowRect.left,
        windowRect.bottom - windowRect.top);
    // ClipCursor is system-wide and may synthesize cursor events. Do not
    // reapply an identical rectangle on every 10 ms gameplay tick.
    if (m_tacticalCursorClipped && targetClip == m_currentCursorClip)
        return;
    if (!m_tacticalCursorClipped)
    {
        RECT previous{};
        m_savedCursorClipValid = ::GetClipCursor(&previous) != 0;
        if (m_savedCursorClipValid)
            m_savedCursorClip = wxRect(previous.left, previous.top,
                previous.right - previous.left, previous.bottom - previous.top);
    }
    if (::ClipCursor(&windowRect))
    {
        m_tacticalCursorClipped = true;
        m_currentCursorClip = targetClip;
    }
#endif
}

// map animation periodic refresh tick
void MainFrame::OnTimer(wxTimerEvent& event)
{
    // Recover after a lost mouse-up in native fullscreen even if no new
    // cursor event arrives. Thirty 10ms ticks avoid racing normal wx events.
    if (m_boxSelectPending || m_rightPressActive)
    {
        const wxMouseState mouse = wxGetMouseState();
        if (spellcross_tactical::HasOrphanedPointerGesture(
            m_boxSelectPending, m_rightPressActive,
            mouse.LeftIsDown(), mouse.RightIsDown()))
        {
            if (++m_orphanedPointerTicks >= 30)
                ResetTransientTacticalPointerState("missing-button-up-watchdog");
        }
        else
            m_orphanedPointerTicks = 0;
    }
    else
        m_orphanedPointerTicks = 0;

    // One breadcrumb per minute, not one per 10ms timer/frame. This is also
    // a useful final marker when a player reports an intermittent hang.
    static auto next_heartbeat = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    UpdateTacticalCursorClip();
    if (now >= next_heartbeat)
    {
        next_heartbeat = now + std::chrono::minutes(1);
        if (spell_map && spell_map->IsLoaded() && IsShown())
        {
            const auto mission = std::filesystem::path(spell_map->map_path).filename().string();
            spellcross_diag::Log(spellcross_diag::Level::Info, "HEARTBEAT",
                "map=%s units=%llu enemy_phase=%d deployment=%d mission_end=%d"
                " fullscreen=%d focus_canvas=%d mouse_capture=%d box_pending=%d right_drag=%d",
                mission.c_str(), static_cast<unsigned long long>(spell_map->units.size()),
                static_cast<int>(spell_map->IsEnemyTurnRunning()),
                static_cast<int>(m_deployment_active), static_cast<int>(m_mission_end_flow),
                static_cast<int>(IsFullScreen()),
                static_cast<int>(canvas && wxWindow::FindFocus() == canvas),
                static_cast<int>(canvas && canvas->HasCapture()),
                static_cast<int>(m_boxSelectPending),
                static_cast<int>(m_rightPressActive));
        }
    }
    // The tactical controller stays alive under the independent main menu and
    // strategic frame. Never tick the hidden battlefield: Tick() would start
    // its ambient loops (including the last_map restored on application startup)
    // and could advance live tactical state while the player is elsewhere.
    if (!IsShown() || !spell_map || !spell_map->IsLoaded())
        return;

    // Mission-end presentation must never be painted underneath a tactical
    // FormMsgBox/video.  Once that window is gone, reveal the native result
    // page on the very next timer tick and force an immediate repaint.
    if (m_mission_result_pending_show && !CheckMessageState())
        ShowMissionResultOverlay();

    // The original result table is modal over the finished battlefield. Freeze
    // tactical simulation until the player dismisses it, otherwise AI/cleanup
    // ticks could keep changing the just-reported mission state underneath it.
    if (m_mission_result_visible)
    {
        if (m_mission_result_input_guard > 0)
            --m_mission_result_input_guard;
        return;
    }

    // Every cutscene is modal for gameplay, including chapter transitions
    // queued by the strategic frame. The canvas behind FormVideoBox is still
    // visible, so visibility alone must not allow Tick() to run combat/AI,
    // projectiles, mission events or ambient battle audio underneath it (#162).
    // Cover the CallAfter interval between consecutive chapter videos too.
    if (form_video_box || HasPendingStrategicCutscenes())
        return;

    // Once a mission result has been latched, the finished battlefield is
    // immutable until we return to strategy.  Previously only the visible
    // result overlay paused Tick(); dismissing it to play an outro video made
    // the tactical simulation run again behind the cutscene.  In M01_01A that
    // allowed the rescued ArmyUnit Commando to be killed after the mission had
    // already been declared complete, so it intermittently vanished before
    // LEVEL_02 was created.
    if (m_mission_end_flow)
        return;

    // The dossier is modal: do not advance combat, enemy AI, objectives or
    // scripted events while the player browses original unit information.
    if (m_unitInfoDialogOpen)
        return;

    // Run after input/overlay guards but before deployment returns. The
    // battlefield scrolls even if the pointer is held stationary at an edge.
    UpdateTacticalEdgePan(now);
    RefreshStationaryTacticalCursor(now);

    if (m_deployment_active)
    {
        // The retail placement icon flashes; the AI and mission events must
        // remain frozen until the player presses it. Main timer runs at 10 ms.
        if (++m_deployment_blink_ticks >= 40)
        {
            m_deployment_blink_ticks = 0;
            spell_map->deployment_blink_visible = !spell_map->deployment_blink_visible;
            spell_map->InvalidateHUDbuttons();
            if (canvas) canvas->Refresh();
        }
        return;
    }

    if (m_tutorial_stage == 1)
    {
        UpdateTutorialGuide();
        // Do not run enemies underneath the instructional text window.
        if (CheckMessageState())
            return;
    }

    try
    {
        const bool enemyPhaseBefore = spell_map->IsEnemyTurnRunning();
        const int roundBefore = spell_map->GetTacticalRound();
        const bool groupActionBefore = spell_map->IsQuickGroupActionRunning();
        const bool cursorWaitingBefore = IsTacticalCursorWaiting();
        const bool changed = spell_map->Tick();
        if (cursorWaitingBefore != IsTacticalCursorWaiting())
        {
            // Release WAIT as soon as the attack state becomes idle, rather
            // than waiting for movement of the mouse or the next 100ms poll.
            m_nextTacticalCursorRefresh = {};
            RefreshStationaryTacticalCursor(now);
        }
        if (changed || ((m_tacticalInfoVisible || m_quickUnitPanelVisible) &&
            (enemyPhaseBefore != spell_map->IsEnemyTurnRunning() ||
             roundBefore != spell_map->GetTacticalRound() ||
             groupActionBefore != spell_map->IsQuickGroupActionRunning())))
            canvas->Refresh();
    }
    catch (const std::exception& ex)
    {
        spellcross_diag::Log(spellcross_diag::Level::Error, "TACTICAL",
            "Exception during tactical Tick: %s", ex.what());
        throw;
    }
    catch (...)
    {
        spellcross_diag::Log(spellcross_diag::Level::Error, "TACTICAL",
            "Unknown exception during tactical Tick");
        throw;
    }

    // Mission-end flow (po ticku)
    // Note: do NOT require isGameMode() here — game mode may already be off
    // after all player units died (SetGameMode(0) runs after CheckAndTriggerMissionEnd).
    if (!m_mission_end_flow)
    {
        SpellMap::MissionEndRequest req;
        if (spell_map->ConsumeMissionEndRequest(req))
        {
            spellcross_diag::Log(spellcross_diag::Level::Info, "TACTICAL",
                "Mission result latched; success=%d", static_cast<int>(req.success));
            m_mission_end_flow = true;
            m_mission_end_req = req;

            // Snapshot mission-earned permanent companies NOW, before any
            // debrief/statistics/outro UI is shown.  First-mission success is
            // triggered by Alexander reaching the escape square, not by killing
            // every enemy, so waiting until after the outro used to leave the
            // rescued Commando exposed to background AI ticks.
            m_mission_earned_units.clear();
            if (m_mission_end_req.success)
            {
                for (auto* u : spell_map->units)
                {
                    if (!u || !u->unit || u->is_enemy || u->isDead())
                        continue;
                    if (u->strategic_uid != 0 || u->spec_type != MapUnitType::ArmyUnit)
                        continue;

                    LevelData::PlayerUnitAdd earned;
                    earned.unit_id = u->unit->type_id;
                    earned.count = 1;
                    // Apply exactly the same post-victory healing as
                    // ordinary strategic battles. The standalone opening
                    // mission has no strategic frame yet; without this fix
                    // wounded rescued ArmyUnit members were still lost (#155).
                    earned.health = spellcross_strategy::RecoveredStrategicHealth(
                        u->man, u->wounded, u->unit->cnt, u->damage_remainder,
                        u->unit->isSingleMan(), true);
                    earned.extra = u->name.empty() ? "-" : u->name;
                    earned.experience = std::max(0, u->experience);
                    earned.experience_level = std::clamp(u->experience_level > 0
                        ? u->experience_level : u->experience_init, 1, 12);
                    m_mission_earned_units.push_back(std::move(earned));
                }
            }

            // A strategic frame is usable only when it actually launched this
            // tactical mission.  Direct mission loads and New Game can otherwise
            // inherit an unrelated hidden level from a previous campaign load.
            if (m_strategicLevel && !StrategicContextMatchesLoadedMission(m_strategicLevel, spell_map))
            {
                wxLogDebug("[MISSION] Detaching stale strategic context before mission-end flow.");
                StrategicLevelFrame* stale = m_strategicLevel;
                m_strategicLevel = nullptr;
                stale->Hide();
                stale->Destroy();
            }

            // If no strategic level is active (e.g. first mission from main menu),
            // try to fill in movie_path and next_level_def from the parent LEVEL_XX.DEF.
            // This ensures the video plays before the strategic level opens.
            if (!m_strategicLevel && m_mission_end_req.movie_path.empty())
            {
                namespace fs = std::filesystem;
                std::string missionStem = fs::path(spell_map->map_path).stem().string();
                if (!missionStem.empty())
                {
                    std::string levelDefPath = FindLevelDefContainingMission(missionStem, spell_data);
                    if (!levelDefPath.empty())
                    {
                        LevelData currentLvl;
                        std::string err;
                        LevelLoader loader;
                        if (loader.LoadLevelDef(levelDefPath, currentLvl, &err))
                        {
                            // Set outro video as movie_path so StartMissionEndFlow() plays it
                            if (m_mission_end_req.success)
                            {
                                const std::string& preferredOutro =
                                    (!currentLvl.outro_can_video.empty() && currentLvl.outro_can_video != "none")
                                    ? currentLvl.outro_can_video : currentLvl.outro_video;
                                if (!preferredOutro.empty() && preferredOutro != "none")
                                    m_mission_end_req.movie_path = std::wstring(preferredOutro.begin(), preferredOutro.end());
                            }

                            // Set next_level_def so OpenStrategicAndLoadNext() can create the strategic level
                            if (m_mission_end_req.next_level_def.empty())
                            {
                                // Check mission-specific next_level_def first
                                std::string missionUpper = missionStem;
                                for (char& c : missionUpper) c = (char)std::toupper((unsigned char)c);
                                for (const auto& m : currentLvl.missions)
                                {
                                    std::string nameUp = m.name;
                                    for (char& c : nameUp) c = (char)std::toupper((unsigned char)c);
                                    if (nameUp == missionUpper && !m.next_level_def.empty() && m.next_level_def != "none")
                                    {
                                        m_mission_end_req.next_level_def = std::wstring(m.next_level_def.begin(), m.next_level_def.end());
                                        break;
                                    }
                                }

                                // Fall back to level-wide next_level_def
                                if (m_mission_end_req.next_level_def.empty() && !currentLvl.next_level_def.empty() && currentLvl.next_level_def != "none")
                                {
                                    m_mission_end_req.next_level_def = std::wstring(currentLvl.next_level_def.begin(), currentLvl.next_level_def.end());
                                }
                            }
                        }
                    }
                }
            }

            m_mission_result_pending_show = true;
            if (!CheckMessageState())
                ShowMissionResultOverlay();
        }
    }
}

//// on cutscene closed (after mission end)
//void MainFrame::OnCutsceneClosed(wxCloseEvent& ev)
//{
//    ev.Skip(); // neblokuj zavření
//
//    // pokračuj na strategickou
//    OpenStrategicAndLoadNext();
//}

void MainFrame::OnCutsceneClosed(wxCloseEvent& ev)
{
    if (g_cutscene_handled)
    {
        ev.Skip(false);
        return;
    }
    g_cutscene_handled = true;

    ev.Skip(false);

    // Odpoj handler – ať se po otevření LEVEL_02 nechytá další close eventy
    canvas->Unbind(wxEVT_CLOSE_WINDOW, &MainFrame::OnCutsceneClosed, this, ID_VIDEO_BOX_WIN);

    // Teprve teď smaž video box (destruktor udělá form->Destroy())
    if (form_video_box)
    {
        delete form_video_box;
        form_video_box = NULL;
    }

    OpenStrategicAndLoadNext();
}

static std::string find_def_candidate(const std::string& name, const SpellData* spellData)
{
    namespace fs = std::filesystem;

    std::error_code ec;
    const fs::path requested(name);
    if (fs::exists(requested, ec) && fs::is_regular_file(requested, ec))
        return fs::absolute(requested, ec).lexically_normal().string();

    const fs::path root = spellData ? fs::path(spellData->spell_data_root) : fs::path();
    const fs::path found = FindSpellDataFile(root, requested.filename().string());
    return found.empty() ? std::string() : found.string();
}

// Find the LEVEL_XX.DEF that contains a given mission name (e.g. "M01_01A").
// Scans LEVEL_01..LEVEL_99 in common locations.
// Returns the full path to the LEVEL DEF, or empty if not found.
static std::string FindLevelDefContainingMission(const std::string& missionStem,
    const SpellData* spellData)
{
    if (missionStem.empty())
        return {};

    namespace fs = std::filesystem;

    const std::string missionUpper = [&]() {
        std::string s = missionStem;
        for (char& c : s) c = (char)std::toupper((unsigned char)c);
        return s;
    }();

    // Search the configured installation first; FindSpellDataFile also keeps
    // the project-local temp/COMMON export as a development fallback.
    const fs::path root = spellData ? fs::path(spellData->spell_data_root) : fs::path();

    for (int lvl = 1; lvl <= 99; ++lvl)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "LEVEL_%02d.DEF", lvl);
        const std::string levelName(buf);

        const fs::path candidate = FindSpellDataFile(root, levelName);
        if (candidate.empty())
            continue;

        // Quick scan: load the LEVEL DEF and check if it references our mission
        LevelData lvlData;
        std::string err;
        LevelLoader loader;
        if (!loader.LoadLevelDef(candidate.string(), lvlData, &err))
            continue;

        for (const auto& m : lvlData.missions)
        {
            std::string nameUp = m.name;
            for (char& c : nameUp) c = (char)std::toupper((unsigned char)c);
            if (nameUp == missionUpper)
                return candidate.string();
        }

        // Also check territory mission tokens (they may reference the mission
        // without the trailing variant letter, e.g. "m01_01" -> "M01_01A")
        for (const auto& t : lvlData.territories)
        {
            std::string tokUp = t.mission;
            for (char& c : tokUp) c = (char)std::toupper((unsigned char)c);
            // Mission stem without variant letter
            if (!tokUp.empty() && missionUpper.rfind(tokUp, 0) == 0)
                return candidate.string();
        }
    }

    return {};
}

void MainFrame::OpenStrategicAndLoadNext()
{
    // The original TUTORIAL.DEF specifies EndOKMission(none) and
    // EndBadMission(none) for all four lessons. Never advance the campaign
    // or silently force the next tutorial map.
    if (m_tutorial_stage > 0)
    {
        const bool success = m_mission_end_req.success;
        m_tutorial_stage = 0;
        m_tutorial_command = 0;
        m_mission_end_flow = false;
        m_mission_earned_units.clear();
        m_mission_end_req = SpellMap::MissionEndRequest();
        if (success)
            wxMessageBox("Training lesson completed.", "Tutorial",
                         wxOK | wxICON_INFORMATION, this);
        HideTacticalWindow();
        ShowMainMenuWindow();
        return;
    }
    const std::wstring nextW = m_mission_end_req.next_level_def;

    // Return to an existing strategic level only when it is the frame that
    // launched the battle being resolved.  A hidden frame from a previously
    // loaded campaign must never hijack a standalone/direct-loaded mission.
    if (m_strategicLevel && !StrategicContextMatchesLoadedMission(m_strategicLevel, spell_map))
    {
        wxLogDebug("[MISSION] Ignoring stale strategic context while resolving mission result.");
        StrategicLevelFrame* stale = m_strategicLevel;
        m_strategicLevel = nullptr;
        stale->Hide();
        stale->Destroy();
    }

    // Death of Alexander is a campaign loss, not a retriable mission.
    if (m_mission_end_req.campaign_defeat)
    {
        m_mission_earned_units.clear();
        m_mission_end_flow = false;
        m_mission_end_req = SpellMap::MissionEndRequest();
        FailCampaignAfterCutscenes();
        return;
    }

    // Return to existing strategic level with mission result
    if (m_strategicLevel)
    {
        // Pass mission result if we have pending mission info
        if (m_strategicLevel->m_pendingMission.valid)
        {
            m_strategicLevel->HandleMissionResult(
                m_strategicLevel->m_pendingMission.territory_id,
                m_mission_end_req.success,
                m_strategicLevel->m_pendingMission.mission_token
            );
        }
        // else: no pending mission to process

        // HandleMissionResult may have called AdvanceToNextLevel() which
        // replaced m_strategicLevel with a new window (already shown).
        // Show/Raise the current strategic level (whichever it is now).
        if (m_strategicLevel && !m_campaignCompletionPending)
        {
            HideTacticalWindow();
            m_strategicLevel->Show();
            m_strategicLevel->Raise();
        }

        // Reset flow state. Existing strategic missions import ArmyUnit/
        // VoluntUnit survivors through CollectAndApplyBattleResults().
        m_mission_earned_units.clear();
        m_mission_end_flow = false;

        // Exit game mode UI (return to editor-like state for strategic view)
        // Note: strategic level handles its own game mode state
        return;
    }

    // Mission failed without strategic level (e.g. first mission from main menu)
    // → offer retry or return to main menu
    if (!m_mission_end_req.success)
    {
        m_mission_end_flow = false;
        m_mission_earned_units.clear();
        m_mission_end_req = SpellMap::MissionEndRequest();

        int result = wxMessageBox(
            L"Mission failed!\nDo you want to retry the mission?",
            L"Mission Failed",
            wxYES_NO | wxICON_QUESTION,
            this
        );

        if (result == wxYES)
        {
            // Retry = same as NewGame from main menu
            wxCommandEvent dummy;
            OnMainMenuAction(FormMainMenuAction::NewGame);
        }
        else
        {
            // Show main menu over current state
            wxCommandEvent dummy;
            OnOpenMainMenu(dummy);
        }

        return;
    }

    // Fallback: no existing strategic level. Create one from next_level_def.
    // This path is used when a mission was launched outside the strategic UI
    // (e.g., direct map open, or first mission from main menu).
    // Note: movie_path and next_level_def may have been enriched by OnTimer()
    // from the parent LEVEL_XX.DEF before StartMissionEndFlow() was called.
    std::string nextDef = nextW.empty()
        ? std::string()
        : find_def_candidate(std::string(nextW.begin(), nextW.end()), spell_data);

    // If next_level_def is still empty, try to infer it from the current map's mission name.
    // This is a safety net in case the OnTimer enrichment didn't find it.
    if (nextDef.empty() && spell_map && spell_map->IsLoaded())
    {
        namespace fs = std::filesystem;
        std::string missionStem = fs::path(spell_map->map_path).stem().string();
        if (!missionStem.empty())
        {
            std::string levelDefPath = FindLevelDefContainingMission(missionStem, spell_data);
            if (!levelDefPath.empty())
            {
                LevelData currentLvl;
                std::string err;
                LevelLoader loader;
                if (loader.LoadLevelDef(levelDefPath, currentLvl, &err))
                {
                    // Determine next level DEF
                    std::string missionUpper = missionStem;
                    for (char& c : missionUpper) c = (char)std::toupper((unsigned char)c);
                    for (const auto& m : currentLvl.missions)
                    {
                        std::string nameUp = m.name;
                        for (char& c : nameUp) c = (char)std::toupper((unsigned char)c);
                        if (nameUp == missionUpper && !m.next_level_def.empty() && m.next_level_def != "none")
                        {
                            nextDef = find_def_candidate(m.next_level_def, spell_data);
                            break;
                        }
                    }

                    if (nextDef.empty() && !currentLvl.next_level_def.empty() && currentLvl.next_level_def != "none")
                    {
                        nextDef = find_def_candidate(currentLvl.next_level_def, spell_data);
                    }

                    // If still empty but success, open the current level's strategic view
                    if (nextDef.empty() && m_mission_end_req.success)
                    {
                        nextDef = levelDefPath;
                    }
                }
            }
        }
    }

    if (!nextDef.empty())
    {
        LevelData lvl;
        std::string err;
        LevelLoader loader;
        if (!loader.LoadLevelDef(nextDef, lvl, &err))
        {
            wxMessageBox("Failed to load next level DEF:\n" + err, "Error", wxOK | wxICON_ERROR, this);
        }
        else
        {
            // Carry mission-earned permanent companies into the first strategic
            // screen.  Do NOT infer this from unit type: the mission DEF itself
            // tells us the lifetime.  In M01_01A the rescued infantry are
            // MissionUnit (blue stripes, tactical-only), while the commando in
            // the palisades is ArmyUnit and therefore joins the permanent army.
            // Use the mission-end snapshot instead of re-reading the live map
            // after debrief/outro playback.  The snapshot is authoritative for
            // ArmyUnit rewards earned by a standalone mission such as M01_01A.
            std::vector<LevelData::PlayerUnitAdd> bonus_units = m_mission_earned_units;

            // Create strategic level with skipAutosave=true (no debug dialog)
            auto* win = new StrategicLevelFrame(this, lvl, true);
            m_strategicLevel = win;

            // Start fresh game mode directly (campaign progression)
            win->StartFreshGameMode(bonus_units);

            // The campaign-opening tactical mission can run before a strategic
            // frame exists. Preserve its casualties in the same global/level
            // statistics model once the first strategic frame is created.
            StrategicLevelFrame::LossBlock allianceLosses;
            allianceLosses.light = m_mission_result_stats.alliance_light;
            allianceLosses.heavy = m_mission_result_stats.alliance_heavy;
            allianceLosses.air = m_mission_result_stats.alliance_air;
            allianceLosses.commanders = m_mission_result_stats.alliance_commanders;
            StrategicLevelFrame::LossBlock enemyLosses;
            enemyLosses.light = m_mission_result_stats.enemy_light;
            enemyLosses.heavy = m_mission_result_stats.enemy_heavy;
            enemyLosses.air = m_mission_result_stats.enemy_air;
            enemyLosses.commanders = m_mission_result_stats.enemy_commanders;
            win->RecordStandaloneMissionStatistics(allianceLosses, enemyLosses, m_mission_end_req.success);

            HideTacticalWindow();
            win->Show();
            win->Raise();
        }
    }
    else
    {
        // No next_level_def and no strategic level
    }

    // reset flow flags
    m_mission_result_pending_show = false;
    m_mission_earned_units.clear();
    m_mission_end_flow = false;
}


// on main panel resizing
void MainFrame::OnResize(wxSizeEvent& event)
{
    if (spell_map && canvas)
    {
        const auto size = TacticalMapSize(canvas->GetClientSize());
        spell_map->scroller.SetSurface(size.x, size.y);
    }
    Refresh();
}

// render canvas repaint event
void MainFrame::OnThreadCanvas(wxThreadEvent& event)
{
    canvas->Refresh();
}
int MainFrame::TacticalZoomPercent() const
{
    return spell_map && spell_map->isGameMode() ? m_tacticalZoom.Percent() : 100;
}

wxPoint MainFrame::TacticalMousePoint(const wxPoint& point) const
{
    const int percent = TacticalZoomPercent();
    return wxPoint(spellcross_tactical::MapPixel(spellcross_display::ToLogical(point.x), percent),
        spellcross_tactical::MapPixel(spellcross_display::ToLogical(point.y), percent));
}

wxSize MainFrame::TacticalMapSize(const wxSize& size) const
{
    const int percent = TacticalZoomPercent();
    return wxSize(spellcross_tactical::MapExtent(spellcross_display::LogicalExtent(size.x), percent),
        spellcross_tactical::MapExtent(spellcross_display::LogicalExtent(size.y), percent));
}

void MainFrame::OnPaintCanvas(wxPaintEvent& event)
{
    m_tacticalInfoHealRect = wxRect();
    m_tacticalInfoHealUnitId = -1;
    m_tacticalInfoScrollRect = wxRect();
    m_tacticalInfoScrollMax = 0;
    wxPaintDC pdc(canvas);
    const wxSize size = canvas->GetClientSize();
    // Native fullscreen restoration can briefly leave a zero-sized canvas.
    // Validate the paint event without allocating or rendering that surface.
    if (size.x <= 0 || size.y <= 0 || !spell_map)
        return;
    if (!m_buffer.IsOk() || m_buffer.GetSize() != size)
        m_buffer = wxBitmap(size, 24);
    if (!m_buffer.IsOk())
        return;
    
    // If wxWidgets had not assigned the canvas size during Show(), perform
    // the one-time deployment camera placement on its first actual paint.
    if ((m_deployment_camera_pending || m_autoDeploymentCameraPending) &&
        spell_map && spell_map->IsLoaded())
        CenterDeploymentOnStartSquares();

    // render map    
    if(!spell_map->IsLoaded())
        canvas->ClearBackground();
    else
    {
        auto& perf=spellcross_perf::Current();
        const bool profiling=perf.enabled && spell_map->isGameMode();
        const auto start=profiling?spellcross_perf::Clock::now():spellcross_perf::Stamp{};
        if(profiling) perf.pendingMap=perf.pendingRGB=0;
        const int renderResult=spell_map->Render(m_buffer, nullptr, nullptr,
            bind(&MainFrame::CreateHUDbuttons, this), TacticalZoomPercent(),
            spellcross_display::Current().scale_percent);
        if(profiling && renderResult==0) perf.Record(start,spellcross_perf::Clock::now());
        if (renderResult == 0)
            pdc.DrawBitmap(m_buffer,wxPoint(0,0));
        else
        {
            // A resized, newly allocated bitmap has no valid frame yet.
            pdc.SetBackground(*wxBLACK_BRUSH);
            pdc.Clear();
        }
		if (m_boxSelecting)
		{
			const wxRect rect = CurrentBoxSelectionRect();
			pdc.SetPen(wxPen(wxColour(227, 233, 24), FromDIP(1), wxPENSTYLE_SHORT_DASH));
			pdc.SetBrush(*wxTRANSPARENT_BRUSH);
			pdc.DrawRectangle(rect);
		}
        if (m_tacticalInfoVisible && !m_mission_result_visible &&
            !m_mission_end_flow && !inSubForm() && spell_map->isGameMode())
            DrawTacticalInfoPanel(pdc);
        if (renderResult == 0 && m_quickUnitPanelVisible)
        {
#if wxUSE_GRAPHICS_CONTEXT
            // The graphics DC blends alpha against the already-painted map.
            // Keep its lifetime local so the following native overlays are
            // rendered on the normal paint DC after graphics are flushed.
            wxGCDC overlay(pdc);
            if (overlay.IsOk())
                DrawQuickUnitPanel(overlay);
            else
                DrawQuickUnitPanel(pdc);
#else
            DrawQuickUnitPanel(pdc);
#endif
        }
        if (m_mission_result_visible)
            DrawMissionResultOverlay(pdc);
        else if(profiling && !inSubForm())
            spellcross_perf::Draw(pdc,canvas);
    }
       

    event.Skip();
}


void MainFrame::CreateHUDbuttons()
{
    // mark all buttons as unused
    for(auto & pan : hud_buttons)
    {
        pan->SetClientData(0);
    }

    // create new ones
    int button_id = ID_HUD_BASE;
    for(auto & btn : *spell_map->GetHUDbuttons())
    {        
        if(!btn->IsValid())
            continue;

        // Match the nearest-neighbour framebuffer transform exactly.
        const wxPoint screenPos(spellcross_display::ToDevice(btn->x_pos),
                                spellcross_display::ToDevice(btn->y_pos));
        const wxSize screenSize(
            spellcross_display::ToDevice(btn->x_pos + btn->x_size) - screenPos.x,
            spellcross_display::ToDevice(btn->y_pos + btn->y_size) - screenPos.y);

        // try to find existing button
        int skip = false;
        for(auto& pan : hud_buttons)
        {
            if(pan->GetPosition() == screenPos)
            {
                btn->wx_id = button_id++;
                pan->SetId(btn->wx_id);
                pan->SetClientData((void*)1);
                if (pan->GetSize() != screenSize)
                    pan->SetSize(screenSize);
                pan->Refresh();
                skip = true;
                break;
            }
        }
        if(skip)
            continue;
        
        btn->wx_id = button_id++;
        wxPanel *wx_btn = new wxPanel(canvas, btn->wx_id, screenPos, screenSize);
        wx_btn->SetClientData((void*)1);
        wx_btn->SetWindowStyle(wxTRANSPARENT_WINDOW);       
        wx_btn->SetBackgroundStyle(wxBG_STYLE_PAINT);
        wx_btn->SetDoubleBuffered(true);        
        wx_btn->Bind(wxEVT_PAINT,&MainFrame::OnPaintHUDbutton,this);
        wx_btn->Bind(wxEVT_LEAVE_WINDOW,&MainFrame::OnHUDbuttonsLeave,this);
        wx_btn->Bind(wxEVT_ENTER_WINDOW,&MainFrame::OnHUDbuttonsMouseEnter,this);
        wx_btn->Bind(wxEVT_LEFT_DOWN,&MainFrame::OnHUDbuttonsClick,this);
        wx_btn->Bind(wxEVT_LEFT_UP,&MainFrame::OnHUDbuttonsClick,this);
        hud_buttons.push_back(wx_btn);
    }

    // loose old unused buttons   
    for(int pid = hud_buttons.size()-1; pid >= 0; pid--)
    {
        if(!hud_buttons[pid]->GetClientData())
        {
            hud_buttons[pid]->Destroy();
            hud_buttons.erase(hud_buttons.begin() + pid);
        }
    }
}
void MainFrame::OnPaintHUDbutton(wxPaintEvent& event)
{
    wxPanel* pan = static_cast<wxPanel*>(event.GetEventObject());
    auto* btn = spell_map ? spell_map->GetHUDbutton(pan->GetId()) : nullptr;
    if (btn)
    {
        wxPaintDC dc(pan);
        const wxBitmap* source = btn->bmp_idle;
        if (btn->is_press && !btn->is_disabled)
            source = btn->bmp_press;
        else if (btn->is_hover && !btn->is_disabled)
            source = btn->bmp_hover;
        if (source && source->IsOk())
        {
            wxBitmap image = *source;
            if (image.GetSize() != pan->GetClientSize())
                image = wxBitmap(image.ConvertToImage().Scale(
                    pan->GetClientSize().x, pan->GetClientSize().y,
                    spellcross_display::ResizeQuality()));
            dc.DrawBitmap(spellcross_display::AdjustBitmap(image), 0, 0, false);
        }
    }
    event.Skip();
}
void MainFrame::OnHUDbuttonsMouseEnter(wxMouseEvent& event)
{
    wxPanel* pan = (wxPanel*)event.GetEventObject();
    auto* btn = spell_map->GetHUDbutton(pan->GetId());
    if(btn)
    {
        btn->is_hover = true;
        pan->Refresh();
        // click event callback?
        if(btn->is_hover && btn->cb_hover)
            btn->cb_hover();
        if(!btn->is_disabled)
        {
            // play hover sound when optional SAMPLES.FS is available
            if (spell_data && spell_data->sounds && spell_data->sounds->aux_samples.btn_hover)
            {
                auto *hover_sound = new SpellSound(*spell_data->sounds->aux_samples.btn_hover);
                hover_sound->Play(true);
            }

            /*std::thread snd(&SpellSound::PlayAsync,hover_sound);
            snd.detach();*/

            //std::async(std::launch::async,&SpellSound::PlayAsync,hover_sound);
            
            /*chrono::steady_clock::time_point ref_time = std::chrono::high_resolution_clock::now();            
            hover_sound->Play(true);
            auto now_time = std::chrono::high_resolution_clock::now();
            auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now_time - ref_time).count();
            StatusStringCallback(string_format("%d",duration));*/
            
        }
    }

    // Keep WAIT visible even when the pointer stays on End Turn.
    if (canvas && spell_map && spell_map->IsLoaded())
        UpdateTacticalMapCursor(canvas->ScreenToClient(wxGetMousePosition()), wxGetKeyState(WXK_SHIFT));
}
void MainFrame::OnHUDbuttonsLeave(wxMouseEvent& event)
{
    wxPanel* pan = (wxPanel*)event.GetEventObject();
    auto* btn = spell_map->GetHUDbutton(pan->GetId());
    if(btn)
    {
        btn->is_hover = false;
        pan->Refresh();
    }
}
void MainFrame::OnHUDbuttonsClick(wxMouseEvent& event)
{
    // Only the two unit-cycle glyphs and the original flashing UKONCEN
    // button work before battle. Never let regular HUD actions spend AP,
    // execute special actions or end the player's turn during deployment.
    if (m_deployment_active)
    {
        if (event.GetEventType() != wxEVT_LEFT_UP || !spell_map)
            return;
        auto* panel = static_cast<wxPanel*>(event.GetEventObject());
        auto* action = spell_map->GetHUDbutton(panel->GetId());
        if (!action || action->is_disabled)
            return;
        if (action->action_id == SpellMap::HUD_ACTION_DEPLOY_FINISH)
        {
            FinishDeployment();
        }
        else if (action->action_id == SpellMap::HUD_ACTION_DEPLOY_NEXT_UNIT)
        {
            // Cycle the original strategic roster, including units that have
            // not yet been placed onto the battlefield.
            if (!m_deployment_units.empty())
                SelectDeploymentUnit((static_cast<size_t>(m_deployment_selection) + 1)
                                     % m_deployment_units.size());
        }
        return;
    }
    wxPanel* pan = (wxPanel*)event.GetEventObject();
    auto* btn = spell_map->GetHUDbutton(pan->GetId());
    if(btn && !btn->is_disabled)
    {
        btn->is_press = (event.GetEventType() == wxEVT_LEFT_DOWN);        
        pan->Refresh();
        // play click sound        
        if(!btn->is_press && !btn->is_disabled)
        {
            if (spell_data && spell_data->sounds && spell_data->sounds->aux_samples.btn_end_turn)
            {
                auto* click_sound = new SpellSound(*spell_data->sounds->aux_samples.btn_end_turn);
                click_sound->Play(true);
            }
        }
        // click event callback?
        if(!btn->is_press && btn->cb_press)
        {
            btn->cb_press();
            if (m_tacticalInfoVisible && canvas) canvas->Refresh(false);
        }
        if(btn->is_press)
            return;
        if (btn->action_id == SpellMap::HUD_ACTION_INFO && spell_map->isGameMode())
        {
            m_inspectUnit = !m_inspectUnit;
            wxCursor* cursor = m_inspectUnit ? spell_data->gres.cur_info : spell_data->gres.cur_pointer;
            SetCursor(cursor && cursor->IsOk() ? *cursor : *wxSTANDARD_CURSOR);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_MINIMAP)
        {
            // show minimap
            wxCommandEvent cmd(wxEVT_MENU);
            OnViewMiniMap(cmd);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_UNITS && !form_units_list)
        {
            // show units list            
            form_units_list = new FormMapUnits(canvas,ID_MAP_UNITS_WIN, spell_data, spell_map);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_MAP_OPTIONS && !form_map_options)
        {
            // show map options
            form_map_options = new FormMapOptions(canvas,ID_MAP_OPT_WIN,spell_map);
        }
        if(btn->action_id == SpellMap::HUD_ACTION_RETREAT)
        {
            OnTacticalRetreat();
        }
    }
}

void MainFrame::OnTacticalRetreat()
{
    if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode())
        return;

    if (spell_map->start.empty())
    {
        wxMessageBox(
            "This mission has no starting cross squares, so a safe retreat cannot be resolved.",
            "Retreat", wxOK | wxICON_ERROR, this);
        return;
    }

    auto isStartSquare = [this](const MapXY& pos) -> bool
    {
        for (const auto& start : spell_map->start)
            if (start.x == pos.x && start.y == pos.y)
                return true;
        return false;
    };

    std::vector<MapUnit*> retreatLosses;
    std::map<std::string, int> lossNames;
    for (auto* unit : spell_map->units)
    {
        if (!unit || !unit->unit || unit->is_enemy || unit->isDead())
            continue;
        if (isStartSquare(unit->coor))
            continue;

        retreatLosses.push_back(unit);
        std::string name = !unit->name.empty() ? unit->name : std::string(unit->unit->name);
        if (name.empty())
            name = string_format("Unit #%d", unit->id);
        lossNames[name]++;
    }

    wxString message =
        "Do you really want to retreat?\n\n"
        "Only units standing on the starting cross squares will survive.";

    if (!lossNames.empty())
    {
        message += "\n\nUnits that will be lost:";
        for (const auto& entry : lossNames)
        {
            message += "\n  - " + wxString::FromUTF8(entry.first.c_str());
            if (entry.second > 1)
                message += wxString::Format(" x%d", entry.second);
        }
    }
    else
    {
        message += "\n\nAll surviving Alliance units are already on starting cross squares; "
                   "no additional units will be lost.";
    }

    wxMessageDialog confirm(this, message, "Retreat",
        wxYES_NO | wxNO_DEFAULT | wxICON_WARNING);
    if (confirm.ShowModal() != wxID_YES)
        return;

    // Keep retreat casualties in the tactical unit list as dead units until
    // strategic result collection runs.  That preserves normal loss statistics
    // and lets the existing strategic UID synchronisation remove exactly the
    // companies that did not reach a starting cross square.
    for (auto* unit : retreatLosses)
    {
        unit->man = 0;
        unit->wounded = 0;
        unit->action_points = 0;
        unit->was_moved = true;
    }

    spell_map->SelectUnit(nullptr);
    spell_map->InvalidateUnitsView();

    // Use the existing mission-end/strategic return pipeline, but without the
    // generic tactical MISSION_FAILED message.
    if (!spell_map->RequestRetreatMissionEnd())
        return;

    if (canvas)
        canvas->Refresh();
}


// on change of map layer view
void MainFrame::OnViewLayer(wxCommandEvent&)
{
    if (!spell_map)
        return;

    // Normal game display. Editor layer checkboxes are gone.
    // Preserve default terrain, object, animation, start/target and unit layers.
    spell_map->SetRender(true, true, true, true, true, true,
                         false, false, false, false);
    if (canvas)
        canvas->Refresh();
}

// enable disable unit view debug mode


// open new map


// save map data files


// save map DTA file


// save map DEF file


// create new map


// set gamma correction


// open sprite viewer


// open ANM viewer


// open PNM viewer


// open sounds viewer


// update tiles context from map selection


// generate DMAx_xxx tiles objects from this map


// generate DMAx_xxx tiles objects from all maps


// update tiles context from all maps



// open objects viewer


// open palette viewer


// open graphics viewer


// open units viewer/editor


// open events viewer/editor


// open video viewer


// open MIDI player


// tile flags editor






// export voxel map elevation raster


// view minimap
void MainFrame::OnViewMiniMap(wxCommandEvent& event)
{
    if (!spell_map || !spell_map->IsLoaded())
        return;

    // TOGGLE: pokud minimapa existuje, zavøi ji stejným zpùsobem jako jinde v kódu
    // (tj. pøes wxCloseEvent s ID_MINIMAP_WIN, aby se spustil správný cleanup:
    //  delete form_minimap; form_minimap = NULL;)
    if (form_minimap)
    {
        if (form_minimap->form)
        {
            wxCloseEvent evt(wxEVT_CLOSE_WINDOW, ID_MINIMAP_WIN);
            wxQueueEvent(form_minimap->form, new wxCloseEvent(evt));
        }
        else
        {
            // fallback: kdyby wrapper existoval, ale okno už ne
            delete form_minimap;
            form_minimap = NULL;
        }
        return;
    }

    // make local scroll object with zero scroll state
    TScroll scrl;
    scrl.Reset();

    // obtain render surface range
    auto [pic_x, pic_y] = spell_map->GetMapSurfaceSize();
    int hud_state = spell_map->SetHUDstate(false);

    // NOTE: tenhle 1x1 bitmap "buf" se tu jen vytváøí a hned maže,
    // ale render prepare ho reálnì nepoužívá (RenderPrepare bere scroll, ne bitmap).
    // Nechávám to tak, aby se nerozbilo nic navázaného.
    wxBitmap* buf = new wxBitmap(1, 1, 24);

    scrl.SetPos(0, 0);
    scrl.SetSurface(1, 1);
    spell_map->RenderPrepare(&scrl);
    auto [x1, y1] = scrl.GetScroll();

    scrl.SetPos(pic_x, pic_y);
    spell_map->RenderPrepare(&scrl);
    auto [x2, y2] = scrl.GetScroll();

    delete buf;

    // make local render buffer for entire map size
    buf = new wxBitmap(x2 - x1, y2 - y1, 24);
    scrl.SetSurface(x2 - x1, y2 - y1);
    scrl.SetPos(0, 0);

    spell_map->Render(*buf, &scrl);
    spell_map->SetHUDstate(hud_state);

    // restore scroll surface to canvas size
    const auto restored = TacticalMapSize(canvas->GetClientSize());
    scrl.SetSurface(restored.x, restored.y);

    // create panel
    TMiniMap minimap = { buf, &spell_map->scroller, spell_map, x1, y1, x2 - x1, y2 - y1 };
    form_minimap = new FormMiniMap(canvas, ID_MINIMAP_WIN, spell_data, minimap);
}


// edit mission parameters



// create new object


// add new unit




// unit popup menu




// --- scrolling control ---
void MainFrame::ResetTransientTacticalPointerState(const char* reason)
{
    const bool box = m_boxSelectPending;
    const bool right = m_rightPressActive;
    if (!box && !right)
        return;
    const bool capture = canvas && canvas->HasCapture();
    spellcross_diag::Log(spellcross_diag::Level::Warning, "INPUT",
        "Recovered stale pointer state reason=%s box_pending=%d right_pressed=%d"
        " right_dragged=%d captured=%d fullscreen=%d",
        reason ? reason : "unknown", static_cast<int>(box), static_cast<int>(right),
        static_cast<int>(m_rightDragged), static_cast<int>(capture),
        static_cast<int>(IsFullScreen()));

    // Clear state before ReleaseMouse: native callbacks may re-enter.
    m_boxSelectPending = false;
    m_boxSelecting = false;
    m_rightPressActive = false;
    m_rightRangeActive = false;
    m_rightDragged = false;
    m_orphanedPointerTicks = 0;
    if (right)
        SyncTemporaryRangeViewMode();
    if (box && capture)
        canvas->ReleaseMouse();
    if (spell_map && spell_map->IsLoaded())
        spell_map->scroller.Idle();
    if (canvas)
        canvas->Refresh();
}

void MainFrame::ResetTemporaryRangeKeys()
{
    if (!m_rangeMoveKeyDown && !m_rangeAttackKeyDown) return;
    m_rangeMoveKeyDown = false;
    m_rangeAttackKeyDown = false;
    SyncTemporaryRangeViewMode();
    if (canvas) canvas->Refresh(false);
}

void MainFrame::SyncTemporaryRangeViewMode()
{
    if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode())
        return;

    using spellcross_tactical::TemporaryRangeMode;
    const auto mode = spellcross_tactical::RequestedRangeMode(
        m_rightRangeActive, m_rangeMoveKeyDown, m_rangeAttackKeyDown,
        spell_map->IsGroupMode() || m_deployment_active ||
        m_mission_end_flow || m_mission_result_visible);
    switch (mode)
    {
        case TemporaryRangeMode::Move:
            spell_map->BeginTemporaryUnitRangeViewMode(SpellMap::UNIT_RANGE_MOVE);
            break;
        case TemporaryRangeMode::Attack:
            spell_map->BeginTemporaryUnitRangeViewMode(SpellMap::UNIT_RANGE_ATTACK);
            break;
        default:
            spell_map->EndTemporaryUnitRangeViewMode();
            break;
    }
}

void MainFrame::OnCanvasRMouse(wxMouseEvent& event)
{
    if (QuickUnitOverlayContains(event.GetPosition()))
    {
        if (m_rightPressActive || m_boxSelectPending)
            ResetTransientTacticalPointerState("quick-unit-panel-right-click");
        if (canvas) canvas->Refresh(false);
        return;
    }
    if (m_boxSelectPending)
    {
        ResetBoxSelectionGesture();
        if (canvas) canvas->Refresh();
    }
    if (m_tutorial_stage == 1 && m_tutorial_command == 4 && event.RightUp())
        m_tutorial_pressed_rmb = true;
    if (!spell_map || !spell_map->IsLoaded() || inUnitOptions()) return;

    const auto point = TacticalMousePoint(event.GetPosition());
    if (event.RightDown())
    {
        if (m_rightPressActive)
            ResetTransientTacticalPointerState("new-right-down-before-right-up");
        m_rightPressActive = true;
        m_rightDragged = false;
        m_rightPressStart = event.GetPosition();
        if (spell_map->isGameMode())
        {
            // Retail: hold RMB to show movement reach, never drag the camera.
            // Keep Shift+RMB to inspect a unit without changing the overlay.
            spell_map->scroller.Idle();
            m_rightRangeActive = !event.ShiftDown() && !m_deployment_active &&
                !inSubForm() && !spell_map->IsGroupMode() && !m_inspectUnit &&
                !m_mission_end_flow && !m_mission_result_visible;
            SyncTemporaryRangeViewMode();
        }
        else
            spell_map->scroller.SetRef(point.x, point.y); // editor behavior
    }
    else if (event.RightUp())
    {
        const bool openInfo = event.ShiftDown() && !m_rightDragged &&
            !m_deployment_active && !inSubForm();
        if (openInfo)
            spell_map->scroller.Move(point.x, point.y);
        MapUnit* inspected = openInfo ? spell_map->GetCursorUnit() : nullptr;
        spell_map->scroller.Idle();
        m_rightPressActive = false;
        m_rightRangeActive = false;
        m_rightDragged = false;
        SyncTemporaryRangeViewMode();
        if (inspected && inspected->unit && !inspected->hide &&
            (!inspected->is_enemy || inspected->is_visible == 2))
        {
            OpenTacticalUnitInfo(inspected);
            return;
        }
    }
    if (canvas) canvas->Refresh();
}


// select all tiles// select all tiles

// deselect all tiles

// select or deselect tiles


// copy map selection to copy buffer

// clear map copy buffer

// try place copy buffer to map


// try place copy buffer to map


// invalidate map region (retexturing)


// delete object or stuff




// canvas left click
void MainFrame::OnCanvasLMouseDown(wxMouseEvent& event)
{
    if (m_mission_end_flow)
    {
        if (m_mission_result_visible && event.LeftDown())
        {
            if (m_mission_result_stage == MissionResultStage::Debrief &&
                spell_data && spell_data->font && canvas)
            {
                const auto layout = spellcross_mission_debrief::Compute(
                    spell_data->font->GetHeight() + 1,
                    static_cast<int>(m_mission_debrief_lines.size()));
                const wxSize cs = canvas->GetClientSize();
                const double scale = (std::min)(
                    cs.x / 640.0, cs.y / 480.0);
                if (layout.max_scroll_line > 0 && scale > 0.0)
                {
                    const int ox = (cs.x - static_cast<int>(
                        std::lround(640.0 * scale))) / 2;
                    const int oy = (cs.y - static_cast<int>(
                        std::lround(480.0 * scale))) / 2;
                    const int px = static_cast<int>((event.GetX() - ox) / scale);
                    const int py = static_cast<int>((event.GetY() - oy) / scale);
                    const int barX = layout.panel_x +
                        spellcross_mission_debrief::ScrollbarX;
                    const int barY = layout.panel_y +
                        spellcross_mission_debrief::ScrollbarY;
                    if (px >= barX - 5 && px < barX + 15 &&
                        py >= barY && py <= barY + layout.ScrollbarHeight())
                    {
                        m_mission_debrief_scroll_line =
                            spellcross_mission_debrief::ScrollFromTrack(
                                py - barY, layout);
                        m_mission_debrief_dragging = true;
                        canvas->Refresh(false);
                        return; // track click scrolls, never skips the page
                    }
                }
            }
            DismissMissionResultOverlay(); // original click-to-continue
        }
        return;
    }
	if (!event.LeftDown())
		return;
    if (m_boxSelectPending ||
        (m_rightPressActive && !event.RightIsDown()))
        ResetTransientTacticalPointerState("new-left-down-with-stale-gesture");
    if (HandleQuickUnitPanelClick(event))
        return;
    if (m_tacticalInfoVisible && !m_tacticalInfoHealRect.IsEmpty() &&
        m_tacticalInfoHealRect.Contains(event.GetPosition()) &&
        !inSubForm() && !m_deployment_active && !m_mission_result_visible)
    {
        auto* selected = spell_map ? spell_map->GetSelectedUnit() : nullptr;
        if (selected && selected->id == m_tacticalInfoHealUnitId && CanHealTacticalInfoUnit(selected))
            spell_map->OnHUDhealUnit();
        if (canvas) canvas->Refresh(false);
        return; // A disabled or stale heal button must not issue a map command.
    }
	const bool can_box_select = spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
		spell_map->IsBoxSelectionEnabled() &&
		!inSubForm() && !m_deployment_active && !m_inspectUnit &&
		!spell_map->IsEnemyTurnRunning() && !spell_map->IsActiveGroupMoving() &&
		spellcross_display::ToLogical(event.GetY()) <
			spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX()));
	if (can_box_select)
	{
		m_boxSelectPending = true;
		m_boxSelecting = false;
		m_boxSelectStart = event.GetPosition();
		m_boxSelectCurrent = m_boxSelectStart;
		if (canvas && !canvas->HasCapture())
			canvas->CaptureMouse();
		return;
	}

	HandleCanvasLeftClick(event);
}

void MainFrame::OnCanvasLMouseUp(wxMouseEvent& event)
{
    if (m_mission_debrief_dragging)
    {
        m_mission_debrief_dragging = false;
        return;
    }
	if (!m_boxSelectPending)
		return;

	m_boxSelectCurrent = event.GetPosition();
	if (!m_boxSelecting)
	{
		const int threshold = FromDIP(6);
		m_boxSelecting = spellcross_tactical::IsSelectionDrag(
			m_boxSelectStart.x, m_boxSelectStart.y,
			m_boxSelectCurrent.x, m_boxSelectCurrent.y, threshold);
	}
	const bool was_selecting = m_boxSelecting;
	const wxPoint click_pos = m_boxSelectStart;
	const wxPoint release_pos = m_boxSelectCurrent;
	ResetBoxSelectionGesture();

	if (was_selecting)
	{
		const wxPoint logical_start = TacticalMousePoint(click_pos);
		const wxPoint logical_end = TacticalMousePoint(release_pos);
		spell_map->SelectUnitsInScreenRect(spellcross_tactical::NormalizeSelectionRect(
			logical_start.x, logical_start.y, logical_end.x, logical_end.y));
		if (canvas) canvas->Refresh();
		return;
	}

	wxMouseEvent click(event);
	click.SetPosition(click_pos);
	HandleCanvasLeftClick(click);
}

void MainFrame::CloseTacticalUnitInfo()
{
    if (m_unitInfoDialog)
        m_unitInfoDialog->Dismiss();
}

void MainFrame::OpenTacticalUnitInfo(MapUnit* unit)
{
    if (!spell_map || !spell_data || !canvas || !unit || !unit->unit ||
        unit->hide || (unit->is_enemy && unit->is_visible != 2) ||
        m_unitInfoDialogOpen)
        return;

    m_inspectUnit = false;
    SetCursor(*spell_data->gres.cur_pointer);
    // A child panel overlays only the game canvas. Unlike wxDialog::ShowModal,
    // it never disables the frame's custom wxToolBar menu.
    m_unitInfoDialogOpen = true;
    m_unitInfoDialog = new TacticalUnitInfoDialog(canvas, spell_map, spell_data, unit,
        [this](MapUnit* inspected) -> bool
        {
            if (!inspected || !inspected->unit) return false;
            if (!inspected->is_enemy) return true;
            return m_strategicLevel &&
                m_strategicLevel->IsTacticalEnemyDescriptionAvailable(
                    inspected->unit->type_id);
        },
        [this](MapUnit* inspected) -> std::vector<std::string>
        {
            if (!inspected || inspected->is_enemy || !m_strategicLevel)
                return {};
            return m_strategicLevel->GetHostedCommanderLabels(inspected->strategic_uid);
        },
        [this](MapUnit* chosen)
        {
            // Dismiss clears the pointer before destroying the panel.
            m_unitInfoDialog = nullptr;
            m_unitInfoDialogOpen = false;
            if (chosen && spell_map && !chosen->is_enemy)
                spell_map->SelectUnit(chosen, true);
            if (canvas)
            {
                canvas->SetFocus();
                canvas->Refresh();
            }
        });
    m_unitInfoDialog->Show();
    m_unitInfoDialog->Raise();
    m_unitInfoDialog->SetFocus();
}

// Original tactical Info button and Shift+RMB lead to this same dossier.
void MainFrame::HandleCanvasLeftClick(wxMouseEvent& event)
{
    if (!spell_map || !spell_map->IsLoaded() || inUnitOptions()) return;
    if (spellcross_display::ToLogical(event.GetY()) >=
        spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX()))) return;
    const auto point = TacticalMousePoint(event.GetPosition());
    spell_map->scroller.Move(point.x, point.y);
    if (m_deployment_active)
    {
        PlaceDeploymentUnit(spell_map->GetSelection(nullptr), event.ShiftDown());
        return;
    }
    if (form_minimap && form_minimap->form)
        wxQueueEvent(form_minimap->form, new wxCloseEvent(wxEVT_CLOSE_WINDOW, ID_MINIMAP_WIN));
    if (m_inspectUnit)
    {
        MapUnit* unit = spell_map->GetCursorUnit();
        if (unit && unit->unit && !unit->hide &&
            (!unit->is_enemy || unit->is_visible == 2))
            OpenTacticalUnitInfo(unit);
        return;
    }
    select_pos = spell_map->GetSelection(nullptr);
    if (m_tutorial_stage == 1 && m_tutorial_command == 7 &&
        select_pos.IsSelected() && spell_map->ConvXY(select_pos) == 868)
        m_tutorial_clicked_square = true;
    if (spell_map->IsGroupMode())
    {
        if (!spell_map->IsActiveGroupMoving())
        {
            MapUnit* unit = spell_map->GetGroupCursorUnit(event.ShiftDown());
            if (unit) spell_map->SelectUnit(unit);
            else if (!event.ShiftDown()) spell_map->MoveUnit(select_pos, event.AltDown());
        }
    }
    else
    {
        int options = spell_map->GetUnitOptions();
        // The original I_TAB chooser is for ambiguous clicks only. A single
        // possible action executes immediately: constructing a two-button
        // chooser with one action used to close an uninitialised window.
        // A single ground/air target uses the native generic ATTACK glyph
        // when paired with MOVE or SELECT; two target layers remain distinct.
        if (!!(options & SpellMap::UNIT_OPT_LOWER) != !!(options & SpellMap::UNIT_OPT_UPPER))
            options = (options & ~(SpellMap::UNIT_OPT_LOWER | SpellMap::UNIT_OPT_UPPER)) | SpellMap::UNIT_OPT_ATTACK;
        const unsigned int bits = static_cast<unsigned int>(options);
        unsigned int action_count = 0;
        for (unsigned int remaining = bits; remaining; remaining &= remaining - 1)
            ++action_count;
        // When a player clicks but MOVE/ATTACK/SELECT options unexpectedly
        // disappear, leave a *bounded* breadcrumb to distinguish stale ranges,
        // depleted AP, active group mode and enemy-phase input locks.
        // Only the first and every 10th consecutive rejected click are logged.
        static unsigned int no_action_clicks = 0;
        if (action_count == 0 && select_pos.IsSelected() && spell_map->isGameMode())
        {
            ++no_action_clicks;
            if (no_action_clicks == 1 || no_action_clicks % 10 == 0)
            {
                MapUnit* selected = spell_map->GetSelectedUnit();
                spellcross_diag::Log(spellcross_diag::Level::Warning, "CONTROL",
                    "No individual action at=(%d,%d) selected=%d ap=%d shots=%d"
                    " move_state=%d attack_state=%d group=%d box=%d group_moving=%d enemy_turn=%d"
                    " input_lock=%s consecutive_clicks=%u",
                    select_pos.x, select_pos.y,
                    selected ? selected->id : -1,
                    selected ? selected->action_points : -1,
                    selected ? selected->GetFireCount() : -1,
                    selected ? static_cast<int>(selected->move_state) : -1,
                    selected ? static_cast<int>(selected->attack_state) : -1,
                    spell_map->GetActiveGroup(), static_cast<int>(spell_map->IsBoxGroupMode()),
                    static_cast<int>(spell_map->IsActiveGroupMoving()),
                    static_cast<int>(spell_map->IsEnemyTurnRunning()),
                    spell_map->GetTacticalInputBlockReason(), no_action_clicks);
            }
        }
        else if (action_count != 0)
            no_action_clicks = 0;
        // A stale or unfinished asynchronous MOVE preview must not
        // permanently lock the player out. If no cursor action is offered,
        // try one authoritative synchronous path calculation on the CLICK,
        // never on every mouse-motion event. MoveUnit itself checks AP,
        // tactical input locks, occupancy and valid terrain before moving.
        if (action_count == 0 && select_pos.IsSelected() &&
            spell_map->isGameMode() &&
            std::string(spell_map->GetTacticalInputBlockReason()) == "none")
        {
            MapUnit* current = spell_map->GetSelectedUnit();
            if (current && !current->is_enemy && current->unit &&
                select_pos != current->coor &&
                spell_map->MoveUnit(select_pos, event.AltDown()) == 0)
            {
                no_action_clicks = 0;
                if (canvas) canvas->Refresh();
                return;
            }
        }
        if (action_count == 1)
        {
            OnUnitClick_cb(options);
        }
        else if (action_count > 1)
        {
            wxPoint pos = event.GetPosition();
            pos.x -= 15;
            pos.y -= 15;
            form_unit_opts = new FormUnitOpts(canvas, ID_UNIT_MODE_WIN, pos,
                spell_data, options, bind(&MainFrame::OnUnitClick_cb, this, placeholders::_1));
        }
    }
    if (canvas) canvas->Refresh();
}

void MainFrame::ResetBoxSelectionGesture()
{
	m_boxSelectPending = false;
	m_boxSelecting = false;
	if (canvas && canvas->HasCapture())
		canvas->ReleaseMouse();
}

wxRect MainFrame::CurrentBoxSelectionRect() const
{
	const auto rect = spellcross_tactical::NormalizeSelectionRect(
		m_boxSelectStart.x, m_boxSelectStart.y, m_boxSelectCurrent.x, m_boxSelectCurrent.y);
	return wxRect(rect.left, rect.top,
		(std::max)(1, rect.right - rect.left),
		(std::max)(1, rect.bottom - rect.top));
}

// on canvas mouse enter
void MainFrame::OnCanvasMouseEnter(wxMouseEvent& event)
{
    if(inSubForm())
        return;

    canvas->SetFocus();
    if (spell_map && spell_map->IsLoaded() && spell_map->isGameMode())
    {
        const auto point = TacticalMousePoint(event.GetPosition());
        spell_map->scroller.Move(point.x, point.y);
        UpdateTacticalMapCursor(event.GetPosition(), event.ShiftDown());
    }
}

void MainFrame::OnCanvasMouseCaptureLost(wxMouseCaptureLostEvent&)
{
    m_mission_debrief_dragging = false;
    ResetTransientTacticalPointerState("native-mouse-capture-lost");
    if (spell_map && spell_map->IsLoaded())
        spell_map->scroller.Idle();
    if (canvas)
        canvas->Refresh();
}
// on canvas mouse leave
void MainFrame::OnCanvasMouseLeave(wxMouseEvent& event)
{
    SetCursor(*wxSTANDARD_CURSOR);
    m_edgePan.Reset();

    if(!spell_map || !spell_map->IsLoaded())
        return;
    if(inUnitOptions())
        return;

    if (!m_rightRangeActive && !m_rangeMoveKeyDown && !m_rangeAttackKeyDown)
        spell_map->SetUnitRangeViewMode(SpellMap::UNIT_RANGE_NONE);
    spell_map->scroller.Idle();
    if (m_tacticalInfoVisible && canvas) canvas->Refresh(false);
}
bool MainFrame::IsTacticalCursorWaiting()
{
    if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode() || m_deployment_active)
        return false;
    const bool global_block =
        std::strcmp(spell_map->GetTacticalInputBlockReason(), "none") != 0 ||
        spell_map->IsActiveGroupMoving() || spell_map->IsQuickGroupActionRunning();
    // Attack() refuses a new shot while the selected shooter is still in
    // DIR/SHOT/FLIGHT/HIT/cleanup. Do not infer this from remaining AP, which
    // may already have been deducted before impact. Selection of another
    // idle unit must not inherit the previous shooter's wait cursor.
    const auto* selected = spell_map->GetSelectedUnit();
    return spellcross_tactical::TacticalCursorWaiting(global_block,
        selected && selected->attack_state != MapUnit::ATTACK_STATE::IDLE,
        selected && selected->action_state == MapUnit::ACTION_STATE::KAMIKAZE);
}

// Resolve the cursor from the same authoritative options used by click handling.
void MainFrame::UpdateTacticalMapCursor(const wxPoint& position, bool shift_down)
{
    if (!spell_data || !spell_map || !spell_map->IsLoaded() || !canvas)
        return;
    auto& gres = spell_data->gres;
    auto show = [this](wxCursor* cursor)
    {
        SetCursor(cursor && cursor->IsOk() ? *cursor : *wxSTANDARD_CURSOR);
    };
    if (inUnitOptions() || m_unitInfoDialogOpen || m_mission_result_visible ||
        m_mission_end_flow || m_nativeMenuOpen)
        return;
    if (IsTacticalCursorWaiting())
    {
        if (gres.cur_wait && gres.cur_wait->IsOk()) show(gres.cur_wait);
        else SetCursor(wxCursor(wxCURSOR_WAIT));
        return;
    }
    if (QuickUnitOverlayContains(position) ||
        spellcross_display::ToLogical(position.y) >=
            spell_map->GetHUDtop(spellcross_display::ToLogical(position.x)) ||
        m_boxSelecting || (m_rightPressActive && m_rightDragged))
    {
        show(gres.cur_pointer);
        return;
    }
    const auto at = spell_map->GetSelection(nullptr);
    if (m_deployment_active)
    {
        show(IsDeploymentSquare(at) ? gres.cur_move : gres.cur_pointer);
        return;
    }
    if (m_inspectUnit)
    {
        show(gres.cur_info);
        return;
    }

    int options = 0;
    if (spell_map->IsGroupMode())
        options = spell_map->GetGroupCursorUnit(shift_down)
            ? SpellMap::UNIT_OPT_SELECT : (at.IsSelected() && !shift_down ? SpellMap::UNIT_OPT_MOVE : 0);
    else
        options = spell_map->GetUnitOptions();

    const bool ground = (options & SpellMap::UNIT_OPT_LOWER) != 0;
    const bool air = (options & SpellMap::UNIT_OPT_UPPER) != 0;
    bool stacked = false;
    if (ground != air && at.IsSelected())
    {
        // Layer arrows distinguish a target when both layers visibly occupy
        // a square. Do not disclose a hidden enemy through a different cursor.
        bool visible_ground = false, visible_air = false;
        for (auto* u : spell_map->units)
        {
            if (!u || !u->unit || u->hide || u->isDead() || u->coor != at ||
                (u->is_enemy && u->is_visible != 2))
                continue;
            if (u->unit->isAir()) visible_air = true;
            else visible_ground = true;
        }
        stacked = visible_ground && visible_air;
    }
    using namespace spellcross_tactical;
    const CursorChoices choices{
        (options & SpellMap::UNIT_OPT_MOVE) != 0,
        (options & SpellMap::UNIT_OPT_SELECT) != 0,
        ground, air,
        (options & SpellMap::UNIT_OPT_ATTACK) != 0,
        (options & (SpellMap::UNIT_OPT_SELECT_LOWER | SpellMap::UNIT_OPT_SELECT_UPPER)) != 0,
        stacked
    };
    switch (ChooseTacticalCursor(choices))
    {
        case TacticalCursor::Move: show(gres.cur_move); break;
        case TacticalCursor::Select: show(gres.cur_select); break;
        case TacticalCursor::Attack: show(gres.cur_attack); break;
        case TacticalCursor::AttackGround: show(gres.cur_attack_down); break;
        case TacticalCursor::AttackAir: show(gres.cur_attack_up); break;
        case TacticalCursor::ChooseAttack: show(gres.cur_attack_up_down); break;
        case TacticalCursor::ChooseAction: show(gres.cur_question); break;
        default: show(gres.cur_pointer); break;
    }
}

// A turn, reaction, camera pan, keyboard selection or animation can change
// the available action without a mouse-motion event. Limit stationary hit
// tests to 10 Hz instead of repeatedly waiting on the range worker at 100 Hz.
void MainFrame::RefreshStationaryTacticalCursor(std::chrono::steady_clock::time_point now)
{
    if (!canvas || !spell_map || !spell_map->isGameMode() || !IsShownOnScreen() ||
        !IsActive() || IsIconized() || inSubForm() || m_nativeMenuOpen ||
        m_mission_end_flow || m_mission_result_visible ||
        m_boxSelectPending || m_rightPressActive || now < m_nextTacticalCursorRefresh)
        return;
    m_nextTacticalCursorRefresh = now + std::chrono::milliseconds(100);
    const wxPoint screen = wxGetMousePosition();
    if (!canvas->GetScreenRect().Contains(screen))
        return;
    const wxPoint position = canvas->ScreenToClient(screen);
    if (!QuickUnitOverlayContains(position) &&
        spellcross_display::ToLogical(position.y) <
            spell_map->GetHUDtop(spellcross_display::ToLogical(position.x)))
    {
        // PanBy already invalidates hit-testing; do not generate fake mouse
        // motion (or mark an unchanged pointer as moved) on every timer tick.
        const auto point = TacticalMousePoint(position);
        if (spell_map->scroller.GetCursor() != std::make_tuple(point.x, point.y))
            spell_map->scroller.Move(point.x, point.y);
    }
    UpdateTacticalMapCursor(position, wxGetKeyState(WXK_SHIFT));
}

// on canvas mouse move
void MainFrame::OnCanvasMouseMove(wxMouseEvent& event)
{
    if (m_mission_result_visible)
    {
        // The debrief is modal. Dragging its scrollbar cannot move/select
        // tactical units underneath the panel.
        if (m_mission_debrief_dragging && event.LeftIsDown() &&
            m_mission_result_stage == MissionResultStage::Debrief &&
            spell_data && spell_data->font && canvas)
        {
            const auto layout = spellcross_mission_debrief::Compute(
                spell_data->font->GetHeight() + 1,
                static_cast<int>(m_mission_debrief_lines.size()));
            const wxSize cs = canvas->GetClientSize();
            const double scale = (std::min)(cs.x / 640.0, cs.y / 480.0);
            if (scale > 0.0 && layout.max_scroll_line > 0)
            {
                const int oy = (cs.y - static_cast<int>(
                    std::lround(480.0 * scale))) / 2;
                const int y = static_cast<int>((event.GetY() - oy) / scale);
                const int trackY = layout.panel_y +
                    spellcross_mission_debrief::ScrollbarY;
                m_mission_debrief_scroll_line =
                    spellcross_mission_debrief::ScrollFromTrack(
                        y - trackY, layout);
                canvas->Refresh(false);
            }
        }
        else if (!event.LeftIsDown())
            m_mission_debrief_dragging = false;
        return;
    }
    if (!spell_map || !spell_map->IsLoaded() || inUnitOptions()) return;
    // Let the matching wxEVT_*_UP finish before the watchdog treats
    // a released right button as an orphaned camera drag.
    if (m_rightPressActive && !m_rightRangeActive && event.RightIsDown() && !m_rightDragged)
    {
        m_rightDragged = spellcross_tactical::IsSelectionDrag(
            m_rightPressStart.x, m_rightPressStart.y,
            event.GetX(), event.GetY(), FromDIP(6));
    }
	if (m_boxSelectPending && event.LeftIsDown())
	{
		m_boxSelectCurrent = event.GetPosition();
		if (!m_boxSelecting)
		{
			const int threshold = FromDIP(6);
			m_boxSelecting = spellcross_tactical::IsSelectionDrag(
				m_boxSelectStart.x, m_boxSelectStart.y,
				m_boxSelectCurrent.x, m_boxSelectCurrent.y, threshold);
		}
		if (m_boxSelecting)
		{
			SetCursor(*spell_data->gres.cur_pointer);
			if (canvas) canvas->Refresh();
			return;
		}
	}
    static bool last_in_hud = false;
    if ((!m_boxSelectPending && !m_rightPressActive &&
            QuickUnitOverlayContains(event.GetPosition())) ||
        spellcross_display::ToLogical(event.GetY()) >=
        spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX())))
    {
        if (!m_rightRangeActive && !m_rangeMoveKeyDown && !m_rangeAttackKeyDown)
            spell_map->SetUnitRangeViewMode(SpellMap::UNIT_RANGE_NONE);
        if (!last_in_hud) spell_map->InvalidateHUDbuttons();
        spell_map->scroller.Idle();
        last_in_hud = true;
        spell_map->ClearSelections();
        UpdateTacticalMapCursor(event.GetPosition(), event.ShiftDown());
    }
    else
    {
        const auto point = TacticalMousePoint(event.GetPosition());
        spell_map->scroller.Move(point.x, point.y);
        last_in_hud = false;
        UpdateTacticalMapCursor(event.GetPosition(), event.ShiftDown());
    }
    if (GetStatusBar() && GetStatusBar()->IsShown()) GetStatusBar()->Hide();
    if (canvas) canvas->Refresh();
}
// on canvas wheel
void MainFrame::OnCanvasMouseWheel(wxMouseEvent& event)
{
    if (m_mission_result_visible)
    {
        // The result is painted in the tactical canvas, not a wx dialog.
        // Intercept the wheel before the tactical zoom/HUD guard (#178).
        if (m_mission_result_stage == MissionResultStage::Debrief &&
            spell_data && spell_data->font &&
            event.GetWheelAxis() == wxMOUSE_WHEEL_VERTICAL &&
            event.GetWheelDelta() > 0)
        {
            const auto layout = spellcross_mission_debrief::Compute(
                spell_data->font->GetHeight() + 1,
                static_cast<int>(m_mission_debrief_lines.size()));
            const int notches = (std::max)(1,
                std::abs(event.GetWheelRotation()) / event.GetWheelDelta());
            const int direction = event.GetWheelRotation() > 0 ? -1 : 1;
            m_mission_debrief_scroll_line =
                spellcross_mission_debrief::ClampScroll(
                    m_mission_debrief_scroll_line + direction * 3 * notches,
                    layout);
            if (canvas) canvas->Refresh(false);
        }
        return; // never zoom the battlefield under a result overlay
    }
    if (!spell_map || !spell_map->IsLoaded() || !event.GetWheelDelta())
        return;
    if (QuickUnitOverlayContains(event.GetPosition()))
        return;
    if (!spell_map->isGameMode())
    {
        spell_map->scroller.ResizeSelection(event.GetWheelRotation() / event.GetWheelDelta());
        canvas->Refresh();
        return;
    }
    if (inUnitOptions() || m_mission_end_flow ||
        event.GetWheelAxis() != wxMOUSE_WHEEL_VERTICAL ||
        spellcross_display::ToLogical(event.GetY()) >=
        spell_map->GetHUDtop(spellcross_display::ToLogical(event.GetX())))
    {
        event.Skip();
        return;
    }

    if (m_tacticalInfoVisible && m_tacticalInfoScrollMax > 0 &&
        !inSubForm() && m_tacticalInfoScrollRect.Contains(event.GetPosition()))
    {
        const int notches = (std::max)(1,
            std::abs(event.GetWheelRotation()) / event.GetWheelDelta());
        const int direction = event.GetWheelRotation() > 0 ? -1 : 1;
        m_tacticalInfoScrollOffset = std::clamp(
            m_tacticalInfoScrollOffset + direction * notches * FromDIP(48),
            0, m_tacticalInfoScrollMax);
        // Do not allow the old hitbox to issue a heal before the repaint.
        m_tacticalInfoHealRect = wxRect();
        m_tacticalInfoHealUnitId = -1;
        if (canvas) canvas->Refresh(false);
        return;
    }

    const int previous = m_tacticalZoom.Percent();
    if (!m_tacticalZoom.Wheel(event.GetWheelRotation(), event.GetWheelDelta()))
        return;
    const int current = m_tacticalZoom.Percent();
    const auto [x, y] = spell_map->scroller.GetScroll();
    const auto size = TacticalMapSize(canvas->GetClientSize());
    spell_map->scroller.SetSurface(size.x, size.y);
    spell_map->scroller.SetPos(
        spellcross_tactical::AnchoredScroll(x, spellcross_display::ToLogical(event.GetX()), previous, current),
        spellcross_tactical::AnchoredScroll(y, spellcross_display::ToLogical(event.GetY()), previous, current));
    spell_map->RenderPrepare();
    const auto point = TacticalMousePoint(event.GetPosition());
    spell_map->scroller.Move(point.x, point.y);
    // Zoom must not reactivate camera dragging during a held RMB preview.
    spell_map->InvalidateHUDbuttons();
    canvas->Refresh();
}
// on canvas key down
void MainFrame::OnCanvasKeyDown(wxKeyEvent& event)
{
    if (m_mission_result_visible)
    {
        // Keep the original mission-result modal state. Navigation keys read
        // the full narrative; Enter advances only as the original click did.
        const int resultKey = event.GetKeyCode();
        if (m_mission_result_stage == MissionResultStage::Debrief &&
            spell_data && spell_data->font)
        {
            const auto layout = spellcross_mission_debrief::Compute(
                spell_data->font->GetHeight() + 1,
                static_cast<int>(m_mission_debrief_lines.size()));
            int next = m_mission_debrief_scroll_line;
            switch (resultKey)
            {
            case WXK_UP:       --next; break;
            case WXK_DOWN:     ++next; break;
            case WXK_PAGEUP:   next -= spellcross_mission_debrief::PageStep(layout); break;
            case WXK_PAGEDOWN: next += spellcross_mission_debrief::PageStep(layout); break;
            case WXK_HOME:     next = 0; break;
            case WXK_END:      next = layout.max_scroll_line; break;
            default: break;
            }
            next = spellcross_mission_debrief::ClampScroll(next, layout);
            if (next != m_mission_debrief_scroll_line)
            {
                m_mission_debrief_scroll_line = next;
                if (canvas) canvas->Refresh(false);
                return;
            }
        }
        if (resultKey == WXK_RETURN || resultKey == WXK_NUMPAD_ENTER)
            DismissMissionResultOverlay();
        return; // Escape / gameplay shortcuts must not activate behind overlay
    }
    if(!spell_map)
    {
        event.Skip();
        return;
    }

    int key = event.GetKeyCode();
    if (key == WXK_ESCAPE && m_inspectUnit)
    {
        m_inspectUnit = false;
        SetCursor(*spell_data->gres.cur_pointer);
        return;
    }

    if (m_tutorial_stage == 1 && m_tutorial_command == 4 &&
        (key == 'M' || key == 'm'))
        m_tutorial_pressed_m = true;

    if (m_deployment_active)
    {
        if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER)
            FinishDeployment();
        else if (key == WXK_ESCAPE)
        {
            wxCommandEvent evt;
            OnOpenMainMenu(evt);
        }
        else
            event.Skip();
        return;
    }

    // ESC opens the main menu only when no tactical overlay is active.
    // In EN group mode it belongs to group control instead.
    if(key == WXK_ESCAPE)
    {
        if (form_unit_opts || form_message || form_video_box ||
            form_map_options || form_minimap || form_units_list)
        {
            event.Skip();
            return;
        }

        if (spell_map->isGameMode() && spell_map->IsGroupMode())
        {
            spell_map->SetActiveGroup(0);
            if(canvas) canvas->Refresh();
            return;
        }

        wxCommandEvent evt;
        OnOpenMainMenu(evt);
        return;
    }

    // EN group-mode shortcuts. Process these before ordinary M/A range keys,
    // otherwise ALT+A would be swallowed by temporary attack-range display.
    if(spell_map->isGameMode())
    {
        int group_slot = 0;
        const int raw = (int)event.GetRawKeyCode();
        if(key >= '1' && key <= '8')
            group_slot = key - '0';
        else if(key >= WXK_NUMPAD1 && key <= WXK_NUMPAD8)
            group_slot = key - WXK_NUMPAD0;
        else if(raw >= 0x31 && raw <= 0x38)
            group_slot = raw - 0x30;

        if(group_slot != 0)
        {
            spell_map->SetActiveGroup(group_slot);
            if(canvas) { canvas->SetFocus(); canvas->Refresh(); }
            return;
        }

        if(spell_map->IsGroupMode() && event.AltDown() && (key == 'A' || key == 'a'))
        {
            spell_map->AddAllUnitsToActiveGroup();
            if(canvas) canvas->Refresh();
            return;
        }
    }

    // Original tactical range hotkeys.
    // SPACE cycles persistent modes: Normal -> Move -> Attack -> Normal.
    // M/A temporarily override the current mode only while the key is held.
    // Group mode owns its own controls and intentionally suppresses these.
    if(spell_map->isGameMode() && !spell_map->IsGroupMode())
    {
        if(key == WXK_SPACE && !event.ControlDown() &&
            !event.AltDown() && !event.ShiftDown() && CanCycleTacticalRangeView())
        {
            // Fallback for ports which deliver KEY_DOWN without CHAR_HOOK.
            if (!event.IsAutoRepeat())
                CycleTacticalRangeView();
            return;
        }

        if(key == 'M' || key == 'm')
        {
            if(!m_rangeMoveKeyDown)
            {
                m_rangeMoveKeyDown = true;
                SyncTemporaryRangeViewMode();
            }
            if(canvas) canvas->Refresh();
            return;
        }

        if(key == 'A' || key == 'a')
        {
            if(!m_rangeAttackKeyDown)
            {
                m_rangeAttackKeyDown = true;
                SyncTemporaryRangeViewMode();
            }
            if(canvas) canvas->Refresh();
            return;
        }
    }

    // keep existing controls working
    event.Skip();
}

void MainFrame::OnCanvasKeyUp(wxKeyEvent& event)
{
    if(!spell_map || !spell_map->isGameMode())
    {
        event.Skip();
        return;
    }

    int key = event.GetKeyCode();
    bool handled = false;

    if(key == 'M' || key == 'm')
    {
        m_rangeMoveKeyDown = false;
        handled = true;
    }
    else if(key == 'A' || key == 'a')
    {
        m_rangeAttackKeyDown = false;
        handled = true;
    }

    if(!handled)
    {
        event.Skip();
        return;
    }

    // Restore the still-held input or the saved SPACE selection.
    SyncTemporaryRangeViewMode();

    if(canvas) canvas->Refresh();
}

void MainFrame::OnMapConsoleCommand()
{
    wxString commandInput;
    if (!spellcross_dialog_ui::PromptText(this, "Console", "Enter command:", commandInput))
        return;

    std::string cmd = commandInput.ToStdString();
    while (!cmd.empty() && cmd.front() == ' ') cmd.erase(cmd.begin());
    while (!cmd.empty() && cmd.back() == ' ') cmd.pop_back();
    for (char& c : cmd) c = (char)std::toupper((unsigned char)c);

    if (cmd == "ALLDONE")
    {
        if (!m_deployment_active && !m_mission_end_flow &&
            spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
            spell_map->events && !spell_map->IsEnemyTurnRunning())
        {
            // Scripted objective rewards may add units: pause range workers
            // before modifying the live map, just as other tactical cheats do.
            spell_map->HaltUnitRanging(true);
            spell_map->CompleteAllMissionObjectivesForCheat();
            if (canvas) canvas->Refresh();
        }
    }
    else if (cmd == "AGAINAGAIN")
    {
        // Original tactical cheat: refill AP for every living Alliance company.
        // Do not touch enemy units, deployment, or the enemy's running turn.
        if (!spell_map || !spell_map->IsLoaded() || !spell_map->isGameMode() ||
            m_deployment_active || m_mission_end_flow || spell_map->IsEnemyTurnRunning())
        {
            wxMessageBox("AGAINAGAIN can only be used during your tactical turn.",
                         "Console", wxOK | wxICON_INFORMATION, this);
            return;
        }
        spell_map->HaltUnitRanging(true);
        spell_map->LockMap();
        for (MapUnit* unit : spell_map->units)
        {
            if (unit && !unit->is_enemy && !unit->isDead())
            {
                unit->ResetAP();
                unit->was_moved = true; // update range information after refill
            }
        }
        spell_map->ReleaseMap();
        spell_map->ResumeUnitRanging(true);
        spell_map->InvalidateUnitsView();
        if (canvas) canvas->Refresh();
    }
    else if (cmd == "SHOWMAP")
    {
        if (spell_map && spell_map->IsLoaded() && spell_map->isGameMode() &&
            !m_deployment_active && !m_mission_end_flow)
        {
            spell_map->SetShowMapCheat(!spell_map->IsShowMapCheatEnabled());
            if (canvas) canvas->Refresh();
        }
        else
            wxMessageBox("SHOWMAP can only be used during tactical combat.",
                         "Console", wxOK | wxICON_INFORMATION, this);
    }
    else if (cmd == "CASHIUP")
    {
        wxMessageBox("CASHIUP adds 100 credits in the strategic screen.\n"
                     "Open Research or Buy Units and use the console there.",
                     "Console", wxOK | wxICON_INFORMATION, this);
    }
    else if (!cmd.empty())
    {
        wxMessageBox("Unknown command: " + commandInput, "Console", wxOK | wxICON_WARNING, this);
    }
}


void MainFrame::OnUnitClick_cb(int option)
{
    if (option & SpellMap::UNIT_OPT_SELECT_UPPER ||
        option & SpellMap::UNIT_OPT_SELECT_LOWER)
    {
        // Native I_UPPER / I_LOWER selector for two friendly units on
        // one hex. Do not reinterpret these as attack commands.
        const bool air = (option & SpellMap::UNIT_OPT_SELECT_UPPER) != 0;
        auto* unit = spell_map->GetSelectableUnit(select_pos, air, true);
        if (unit)
            spell_map->SelectUnit(unit);
    }
    else if(option & SpellMap::UNIT_OPT_SELECT)
    {
        // select unit
        auto unit = spell_map->CanSelectUnit(select_pos);
        if (unit)
            spell_map->SelectUnit(unit);
    }
    else if(option & SpellMap::UNIT_OPT_MOVE)
    {
        // move
        spell_map->MoveUnit(select_pos);
    }
    else if(option & SpellMap::UNIT_OPT_ATTACK || option & SpellMap::UNIT_OPT_LOWER || option & SpellMap::UNIT_OPT_UPPER)
    {
        // attack (unit or object)
        // The two native layer choices are strict. Generic ATTACK (shown
        // when only one attack layer exists) may resolve either layer.
        const int target_layer = (option & SpellMap::UNIT_OPT_UPPER) ? 1
            : (option & SpellMap::UNIT_OPT_LOWER) ? 0 : -1;
        if (spell_map->Attack(select_pos, target_layer) == 0)
        {
            // The attack state is already active before the first timer tick.
            // If a native action chooser is still closing, the normal timer
            // refresh will pick up the new state as soon as it is dismissed.
            m_nextTacticalCursorRefresh = {};
            RefreshStationaryTacticalCursor(std::chrono::steady_clock::now());
        }
    }
}


//--------------------------------------------------------------------------------------------------------------------
// Message display stuff
//--------------------------------------------------------------------------------------------------------------------
// show message function wrapper
void MainFrame::ShowMessage(SpellTextRec *message,bool is_yesno,std::function<void(bool)> exit_cb)
{
    //auto text = spell_data->texts->GetText("u0101_07");
    form_message = new FormMsgBox(canvas, ID_MSG_WIN, spell_data, spell_map, message, (is_yesno)?(FormMsgBox::SpellMsgOptions::YESNO):(FormMsgBox::SpellMsgOptions::NONE), exit_cb);
}
// return true if some message still exist or a video is playing
bool MainFrame::CheckMessageState()
{
    return(form_message != NULL || form_video_box != NULL);    
}


//--------------------------------------------------------------------------------------------------------------------
// Tool bar stuff
//--------------------------------------------------------------------------------------------------------------------
// tool selected

// tool page selected

// fill toolset ribbon
