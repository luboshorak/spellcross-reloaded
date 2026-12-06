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
#include "application/main_mission_internal.h"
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

using spellcross_main_detail::FindLevelDefContainingMission;
using spellcross_main_detail::MissionFamilyToken;
using spellcross_main_detail::StrategicContextMatchesLoadedMission;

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
