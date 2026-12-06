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

#include "tactical_replay.h"
#include "map.h"
#include "spellcross.h"
#include "tactical_rng.h"
#include "tactical_movement_presentation.h"
#include "runtime_diagnostics.h"
#include "app_version.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <cstdint>
#include <limits>
#include <wx/log.h>

// Access is restricted to this diagnostic runner; no game save schema changes.
struct TacticalReplayAccess
{
    static void Enable(SpellMap& map) { map.m_headless_replay = true; }

    static std::string Snapshot(SpellMap& map, unsigned messages)
    {
        struct Lock
        {
            SpellMap& map;
            explicit Lock(SpellMap& value) : map(value) { map.LockMap(); }
            ~Lock() { map.ReleaseMap(); }
        } lock(map);

        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << "round=" << map.GetTacticalRound()
            << " enemy=" << map.IsEnemyTurnRunning()
            << " blocked=" << map.GetTacticalInputBlockReason()
            << " reaction_started=" << map.m_replay_reaction_started
            << " messages=" << messages
            << " mission_pending=" << map.m_mission_end_req.pending
            << " mission_success=" << map.m_mission_end_req.success
            << " campaign_defeat=" << map.m_mission_end_req.campaign_defeat << '\n';
        const auto liveId = [&](const MapUnit* unit)
        {
            if (!unit || std::find(map.units.begin(), map.units.end(), unit) == map.units.end())
                throw std::runtime_error("reaction queue references a missing tactical unit");
            return unit->id;
        };
        for (const auto& shot : map.reaction_fire_queue)
            out << "queued " << liveId(shot.shooter)
                << ' ' << liveId(shot.target) << ' ' << shot.priority << '\n';

        std::vector<const MapUnit*> units;
        for (const auto* unit : map.units)
            if (unit) units.push_back(unit);
        std::sort(units.begin(), units.end(),
            [](const MapUnit* a, const MapUnit* b) { return a->id < b->id; });
        for (std::size_t i = 0; i < units.size(); ++i)
        {
            const auto* u = units[i];
            if (i && units[i - 1]->id == u->id)
                throw std::runtime_error("duplicate tactical unit ID");
            out << "unit " << u->id << " type=" << (u->unit ? u->unit->type_id : -1)
                << " uid=" << u->strategic_uid << " enemy=" << u->is_enemy
                << " x=" << u->coor.x << " y=" << u->coor.y
                << " ap=" << u->action_points << " man=" << u->man
                << " wounded=" << u->wounded << " fraction=" << u->damage_remainder
                << " dead=" << u->isDead() << " visible=" << u->is_visible
                << " seen=" << u->was_seen << " dig=" << u->dig_level
                << " morale=" << std::setprecision(std::numeric_limits<double>::max_digits10) << u->morale
                << " panic=" << u->panic_turns << " frozen=" << u->freeze_turns
                << " paralyzed=" << u->paralyze_turns << " healing=" << u->healing << '\n';
        }
        if (map.events)
        {
            std::size_t index = 0;
            for (const auto* evt : map.events->GetEvents())
            {
                if (evt && evt->is_objective)
                    out << "objective " << index << " type=" << evt->evt_type
                        << " done=" << evt->is_done << " trigger=" << evt->trig_unit_id << '\n';
                ++index;
            }
        }
        return out.str();
    }
};

namespace
{
    namespace fs = std::filesystem;

    unsigned ParseUnsigned(const std::wstring& text, unsigned maximum)
    {
        if (text.empty() || text.find_first_not_of(L"0123456789") != std::wstring::npos)
            throw std::runtime_error("expected unsigned decimal integer");
        const auto value = std::stoull(text);
        if (value > maximum) throw std::runtime_error("numeric argument out of range");
        return static_cast<unsigned>(value);
    }

    SpellDataFiles ReplayDataFiles(const fs::path& data, const fs::path& cd)
    {
        SpellDataFiles files;
        files.data_root = data.wstring();
        files.cd_root = cd.wstring();
        files.common_fs = (data / "COMMON.FS").wstring();
        files.terrain_t11_fs = (data / "T11.FS").wstring();
        files.terrain_pust_fs = (data / "PUST.FS").wstring();
        files.terrain_devast_fs = (data / "DEVAST.FS").wstring();
        files.units_fsu = (data / "UNITS.FSU").wstring();
        files.texts_fs = (data / "TEXTS.FS").wstring();
        files.info_fs = (cd / "INFO.FS").wstring();
        // Empty samples/music paths are the existing silent resource mode.
        return files;
    }

    struct WorkingDirectory
    {
        fs::path original = fs::current_path();
        explicit WorkingDirectory(const fs::path& path) { fs::current_path(path); }
        ~WorkingDirectory()
        {
            std::error_code ec;
            fs::current_path(original, ec);
        }
    };
}

int RunTacticalReplay(const std::vector<std::wstring>& args)
{
    // SAVE DATA CD AUX NEW_SCRATCH SEED MAX_TICKS original|enhanced
    if (args.size() != 8) return 2;
    std::ofstream report;
    try
    {
        const auto save = fs::absolute(args[0]);
        const auto data = fs::absolute(args[1]);
        const auto cd = fs::absolute(args[2]);
        auto aux = fs::absolute(args[3]).wstring();
        const auto scratch = fs::absolute(args[4]);
        const auto seed = ParseUnsigned(args[5], std::numeric_limits<unsigned>::max());
        const auto maxTicks = ParseUnsigned(args[6], 1000000);
        const bool enhanced = args[7] == L"enhanced";
        if (!maxTicks || (!enhanced && args[7] != L"original")) return 2;
        // Never reuse a previous run's extracted cache or write into a
        // pre-existing directory. All inputs are resolved before changing cwd.
        if (!fs::create_directory(scratch)) return 2;
        report.open(scratch / "replay.txt", std::ios::out | std::ios::trunc);
        if (!report) return 2;
        report.imbue(std::locale::classic());
        report << "format=1 seed=" << seed << " mode=" << (enhanced ? "enhanced" : "original") << '\n';
        report.flush();
        WorkingDirectory cwd(scratch);
        delete wxLog::SetActiveTarget(new wxLogStderr());
        spellcross_diag::Initialize(scratch, SPELLCROSS_VERSION_STRING);

        // A fresh process is required for each replay: Tick and legacy helper
        // RNGs still have process-lifetime state. The seeded seam currently
        // covers reaction initiative; seed the remaining legacy CRT stream too.
        std::srand(seed);
        spellcross_tactical::rng::ScopedSeed scopedSeed(seed);
        spellcross_tactical::movement::Set(false, spellcross_tactical::movement::Mode::Jump);
        spellcross_tactical::movement::Set(true, spellcross_tactical::movement::Mode::Jump);
        if (!fs::is_regular_file(save) || !fs::is_directory(data) ||
            !fs::is_directory(cd) || !fs::is_directory(aux))
            throw std::runtime_error("missing save or resource directory");

        SpellData resources(ReplayDataFiles(data, cd), aux);
        SpellMap map;
        TacticalReplayAccess::Enable(map);
        map.spelldata = &resources;
        unsigned messages = 0;
        bool unexpectedInteraction = false;
        map.SetMessageInterface(
            [&](SpellTextRec*, bool yesNo, std::function<void(bool)> callback)
            {
                ++messages;
                if (yesNo || callback) unexpectedInteraction = true;
            },
            [] { return false; });

        const int loadResult = map.LoadGameStateFromFile(save.wstring());
        if (loadResult)
            throw std::runtime_error("load failed (" + std::to_string(loadResult) + "): " + map.GetLastError());
        map.SetReactionFireMode(enhanced ? spellcross_tactical::ReactionFireMode::Enhanced
                                         : spellcross_tactical::ReactionFireMode::Original);
        if (!map.IsLoaded() || !map.isGameMode() || map.IsDeploymentMode() ||
            !map.CanSavePausedBattle() || map.m_mission_end_req.pending || unexpectedInteraction)
            throw std::runtime_error("fixture is not an idle live tactical battle");

        auto previous = TacticalReplayAccess::Snapshot(map, messages);
        report << "before\n" << previous;
        report.flush();
        const int initialRound = map.GetTacticalRound();
        map.OnHUDswitchEndTurn();
        if (!map.IsEnemyTurnRunning())
            throw std::runtime_error("end-turn command was not accepted");

        for (unsigned tick = 1; tick <= maxTicks; ++tick)
        {
            map.Tick();
            if (unexpectedInteraction)
                throw std::runtime_error("unexpected interactive tactical message");
            auto current = TacticalReplayAccess::Snapshot(map, messages);
            if (current != previous)
            {
                report << "tick=" << tick << '\n' << current;
                report.flush();
                previous = std::move(current);
            }
            if (!report) throw std::runtime_error("cannot write replay report");
            if (map.m_mission_end_req.pending ||
                (!map.IsEnemyTurnRunning() && map.CanSavePausedBattle() &&
                 map.GetTacticalRound() != initialRound))
            {
                report << "result=" << (map.m_mission_end_req.pending ? "mission_end" : "round_complete")
                    << " ticks=" << tick << '\n';
                report.flush();
                spellcross_diag::CleanExit();
                return report ? 0 : 1;
            }
        }
        throw std::runtime_error("tick budget exhausted before round or mission completion");
    }
    catch (const std::exception& error)
    {
        if (report) { report << "error=" << error.what() << '\n'; report.flush(); }
        return 1;
    }
}
