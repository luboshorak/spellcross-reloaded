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
#include "../iso9660_import.h"
#include "../game_menu_bar.h"
#include "../menu_video_names.h"
#include "../game_controls.h"
#include "../game_autodeploy.h"
#include "../game_audio_settings.h"
#include "../tactical_movement_presentation.h"
#include "../game_dialogs.h"
#include "../mission_debrief_layout.h"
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

#include "../resource.h"
#include "../app_identity.h"
#include "../release_update.h"
#include "../main.h"
#include "../application/main_startup_internal.h"
#include "../application/main_mission_internal.h"
#include "../tactical_replay.h"
#include "../tactical_range_input.h"
#include "../tactical_cursor_rules.h"
#include "../tactical_quick_unit_category.h"
#include "../campaign_company_identity.h"
#include "../unit_health_display.h"
#include "../other.h"
#include "../simpleini.h"
#include "../spellcross.h"
#include "../spell_ui_locale.h"
#include "../display_settings.h"
#include "../render_perf.h"
#include "../map.h"
#include "../runtime_diagnostics.h"
#include "../strategic_generated_spawn_rules.h"
#include "../strategic_battle_recovery_rules.h"
#include "../portable_level_def_path.h"

#include "../level.h"
#include <wx/filedlg.h>
#include <wx/msgdlg.h>
#include <wx/busyinfo.h>
#include "../forms/form_level.h"
#include "../forms/tactical_unit_info.h"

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

using spellcross_main_detail::FindSpellDataFile;
using spellcross_main_detail::FindLevelDefContainingMission;

namespace
{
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
