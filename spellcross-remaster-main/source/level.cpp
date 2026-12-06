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

// Historical license notice:
//=============================================================================
// Spellcross restoration
// ----------------------------------------------------------------------------
// Map and Levels handling functions, wxWidgets GUI.
// 
// Historical Spellcross Restoration Tools contributions (previous MIT grant).
// (c) 2025-2026, Lubos Horak
// url: https://github.com/luboshorak/spellcross_restoration_tools
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================


#include "level.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstdio>

// --------- helpers ---------

static inline std::string trim(std::string s) {
    auto notspace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notspace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notspace).base(), s.end());
    return s;
}

// Retail DEF keywords are ASCII case-insensitive. Keep resource names and arguments intact.
static bool keyword_equal(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    return std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
        const auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
        return lower(x) == lower(y);
    });
}

static inline std::string strip_comment_semicolon(std::string s) {
    // Spellcross DEF má komentáře od ';' do konce řádku
    auto pos = s.find(';');
    if (pos != std::string::npos) s = s.substr(0, pos);
    return s;
}

static bool parse_int(const std::string& s, int& out) {
    try {
        size_t idx = 0;
        int v = std::stoi(s, &idx, 10);
        if (idx != s.size()) return false;
        out = v;
        return true;
    }
    catch (...) {
        return false;
    }
}

// Rozparsuje "Name(a,b,c)" -> name="Name", args=["a","b","c"] (trimnuté).
// Vrací false, když to není call.
static bool parse_call(const std::string& line, std::string& name, std::vector<std::string>& args) {
    auto l = trim(line);
    if (l.empty()) return false;

    auto lp = l.find('(');
    auto rp = l.rfind(')');
    if (lp == std::string::npos || rp == std::string::npos || rp < lp) return false;

    name = trim(l.substr(0, lp));
    auto inside = l.substr(lp + 1, rp - lp - 1);

    args.clear();
    std::string cur;
    for (char ch : inside) {
        if (ch == ',') {
            args.push_back(trim(cur));
            cur.clear();
        }
        else {
            cur.push_back(ch);
        }
    }
    if (!cur.empty() || !inside.empty())
        args.push_back(trim(cur));

    return !name.empty();
}

// header typu: "Mission(M02_02A) {" nebo "Event(2) {"
static bool parse_block_header(const std::string& line, std::string& blockName, std::vector<std::string>& headerArgs) {
    auto l = trim(line);
    if (l.empty()) return false;
    if (l.find('{') == std::string::npos) return false;

    // LevelInit {  (bez závorek)
    if (keyword_equal(trim(l.substr(0, l.find('{'))), "LevelInit")) {
        blockName = "LevelInit";
        headerArgs.clear();
        return true;
    }

    // Mission(...) { / Event(...) {
    std::string callName;
    std::vector<std::string> callArgs;
    // vezmeme jen část do '{', aby parse_call neshodil závorku
    auto beforeBrace = trim(l.substr(0, l.find('{')));
    if (!parse_call(beforeBrace, callName, callArgs)) return false;

    blockName = callName;
    headerArgs = callArgs;
    return true;
}

// --------- loader ---------

bool LevelLoader::LoadLevelDef(const std::string& path, LevelData& out, std::string* err) {
    out = LevelData{};
    out.source_path = path;

    std::ifstream f(path);
    if (!f) {
        if (err) *err = "Cannot open file: " + path;
        return false;
    }

    enum class Ctx { None, LevelInit, Mission, Event };
    Ctx ctx = Ctx::None;

    LevelMission curMission;
    bool hasMission = false;

    LevelEvent curEvent;
    bool hasEvent = false;

    auto flush_mission = [&]() {
        if (hasMission) {
            out.missions.push_back(curMission);
            curMission = LevelMission{};
            hasMission = false;
        }
        };

    auto flush_event = [&]() {
        if (hasEvent) {
            out.events.push_back(curEvent);
            curEvent = LevelEvent{};
            hasEvent = false;
        }
        };

    std::string raw;
    int lineNo = 0;
    // Preserve SetSpecialTerritory even if a mod declares it before Territory().
    std::vector<int> specialTerritoryIds;

    while (std::getline(f, raw)) {
        lineNo++;

        std::string line = strip_comment_semicolon(raw);
        line = trim(line);
        if (line.empty()) continue;

        // konec bloku
        if (line == "}") {
            if (ctx == Ctx::Mission) flush_mission();
            if (ctx == Ctx::Event) flush_event();
            ctx = Ctx::None;
            continue;
        }

        // start bloku?
        if (line.find('{') != std::string::npos) {
            std::string bname;
            std::vector<std::string> hargs;
            if (parse_block_header(line, bname, hargs)) {
                if (keyword_equal(bname, "LevelInit")) {
                    ctx = Ctx::LevelInit;
                    continue;
                }
                if (keyword_equal(bname, "Mission")) {
                    flush_mission();
                    ctx = Ctx::Mission;
                    hasMission = true;
                    curMission = LevelMission{};
                    if (hargs.size() >= 1) curMission.name = hargs[0];
                    continue;
                }
                if (keyword_equal(bname, "Event")) {
                    flush_event();
                    ctx = Ctx::Event;
                    hasEvent = true;
                    curEvent = LevelEvent{};
                    if (hargs.size() >= 1) {
                        int id = 0;
                        if (parse_int(hargs[0], id)) curEvent.id = id;
                    }
                    continue;
                }
            }
        }

        // uvnitř bloku: řádkové calls
        std::string cmd;
        std::vector<std::string> args;
        if (!parse_call(line, cmd, args)) {
            // neznámý formát řádku
            out.unknown_lines.push_back("L" + std::to_string(lineNo) + ": " + line);
            continue;
        }

        auto unknown_here = [&]() {
            out.unknown_lines.push_back("L" + std::to_string(lineNo) + " [" +
                (ctx == Ctx::LevelInit ? "LevelInit" : ctx == Ctx::Mission ? "Mission" : ctx == Ctx::Event ? "Event" : "None")
                + "]: " + cmd + "(" + (args.empty() ? "" : args[0]) + (args.size() > 1 ? ",..." : "") + ")");
            };

        // --- LevelInit parsing ---
        if (ctx == Ctx::LevelInit) {
            if (keyword_equal(cmd, "Start") && args.size() >= 1) {
                // LEVEL_05/other chapters may contain several Start(n) entries.
                // The FIRST is the original command sector; overwriting it
                // with the final Start(n) made counter-attacks target command.
                int v = 0;
                if (parse_int(args[0], v) && out.start_territory < 0)
                    out.start_territory = v;
                continue;
            }
            if (keyword_equal(cmd, "End") && args.size() >= 1) {
                int v = 0; if (parse_int(args[0], v)) out.end_territory = v;
                continue;
            }
            if (keyword_equal(cmd, "Territory") && args.size() >= 4) {
                LevelTerritory t;
                parse_int(args[0], t.id);
                t.intro_mission = args[1];
                t.mission = args[2];
                t.music = args[3];
                out.territories.push_back(t);
                continue;
            }
            if (keyword_equal(cmd, "SetSpecialTerritory") && args.size() >= 1) {
                int tid = 0;
                if (parse_int(args[0], tid) && tid > 0)
                    specialTerritoryIds.push_back(tid);
                continue;
            }
            if (keyword_equal(cmd, "DefineStrategicPoints") && args.size() >= 3) {
                int tid = 0, x = 0, y = 0;
                if (parse_int(args[0], tid) && parse_int(args[1], x) && parse_int(args[2], y)) {
                    // DefineStrategicPoints(id,total,perTurn) controls the finite
                    // strategic-point pool and its per-turn yield.  Keep the legacy
                    // x/y aliases populated because older custom-editor views used
                    // them as a last-resort map-label fallback.
                    for (auto& t : out.territories) {
                        if (t.id == tid) {
                            t.strategic_points_total = x;
                            t.strategic_points_per_turn = y;
                            t.strategic_x = x;
                            t.strategic_y = y;
                            break;
                        }
                    }
                }
                continue;
            }
            if (keyword_equal(cmd, "LevelMusic") && args.size() >= 1) {
                out.level_music = args[0];
                continue;
            }
            if (keyword_equal(cmd, "AttackUnits")) {
                out.attack_units.clear();
                for (auto& a : args) { int v = 0; if (parse_int(a, v)) out.attack_units.push_back(v); }
                continue;
            }
            if (keyword_equal(cmd, "AttackSpecialUnits")) {
                out.attack_special_units.clear();
                for (auto& a : args) { int v = 0; if (parse_int(a, v)) out.attack_special_units.push_back(v); }
                continue;
            }
            if (keyword_equal(cmd, "AttackFlags")) {
                out.attack_flags.clear();
                for (auto& a : args) { int v = 0; if (parse_int(a, v)) out.attack_flags.push_back(v); }
                continue;
            }
            if (keyword_equal(cmd, "SetResearchFlag") && args.size() >= 1) {
                int v = 0; if (parse_int(args[0], v)) out.research_flags.push_back(v);
                continue;
            }
            if (keyword_equal(cmd, "AddUnitToPlayer") && args.size() >= 4) {
                LevelData::PlayerUnitAdd pu;
                parse_int(args[0], pu.unit_id);
                pu.count = 1;
                parse_int(args[1], pu.experience_level);
                pu.experience_level = std::clamp(pu.experience_level, 1, 12);
                parse_int(args[2], pu.health);
                pu.extra = args[3];
                out.start_units.push_back(pu);
                continue;
            }
            // Retail LevelInit may specify multiple video commands of each
            // type. Preserve their encounter order; previously the final
            // PlayStartCANAnim overwrote L_08 with MAG and repeated ending
            // deltas (BRANA/LEVEL7_1) were silently discarded (#150).
            if (keyword_equal(cmd, "PlayStartDeltaAnim") && args.size() >= 1) {
                if (args[0] != "none") {
                    if (out.intro_video.empty()) out.intro_video = args[0];
                    out.intro_videos.push_back(args[0]);
                }
                continue;
            }
            if (keyword_equal(cmd, "PlayStartCANAnim") && args.size() >= 1) {
                if (args[0] != "none") {
                    if (out.intro_video.empty()) out.intro_video = args[0];
                    out.intro_videos.push_back(args[0]);
                }
                continue;
            }
            if (keyword_equal(cmd, "StartSpeaker") && args.size() >= 2) {
                // The first argument names the matching speech audio entry;
                // SpellVideo derives it from the DP2 name in args[1].
                if (args[1] != "none") out.intro_videos.push_back(args[1]);
                continue;
            }
            if (keyword_equal(cmd, "PlayEndCANAnim") && args.size() >= 1) {
                if (args[0] != "none") {
                    if (out.outro_can_video.empty()) out.outro_can_video = args[0];
                    out.outro_videos.push_back(args[0]);
                }
                continue;
            }
            if (keyword_equal(cmd, "PlayEndDeltaAnim") && args.size() >= 1) {
                if (args[0] != "none") {
                    if (out.outro_video.empty()) out.outro_video = args[0];
                    out.outro_videos.push_back(args[0]);
                }
                continue;
            }
            if (keyword_equal(cmd, "EndSpeaker") && args.size() >= 2) {
                if (args[1] != "none") out.outro_videos.push_back(args[1]);
                continue;
            }
            // NextLevel - další level po dokončení všech misí
            if (keyword_equal(cmd, "NextLevel") && args.size() >= 1) {
                out.next_level_def = args[0];
                continue;
            }

            // jinak ignor/tolerant
            unknown_here();
            continue;
        }

        // --- Mission parsing ---
        if (ctx == Ctx::Mission && hasMission) {
            if (keyword_equal(cmd, "EndOKMission") && args.size() >= 1) { curMission.end_ok_mission = args[0]; continue; }
            if (keyword_equal(cmd, "EndBadMission") && args.size() >= 1) { curMission.end_bad_mission = args[0]; continue; }
            if (keyword_equal(cmd, "EndOKEvent") && args.size() >= 1) { int v = 0; if (parse_int(args[0], v)) curMission.end_ok_event = v; continue; }
            if (keyword_equal(cmd, "EndBadEvent") && args.size() >= 1) { int v = 0; if (parse_int(args[0], v)) curMission.end_bad_event = v; continue; }
            if (keyword_equal(cmd, "EndOK") && args.size() >= 2) { parse_int(args[0], curMission.end_ok_x); parse_int(args[1], curMission.end_ok_y); continue; }
            if (keyword_equal(cmd, "MissionMusic") && args.size() >= 1) { curMission.music = args[0]; continue; }
            if (keyword_equal(cmd, "FrequencyOfRandomAttacks") && args.size() >= 2) {
                parse_int(args[0], curMission.freq_random_a);
                parse_int(args[1], curMission.freq_random_b);
                continue;
            }
            if (keyword_equal(cmd, "Time") && args.size() >= 1) {
                int v = 0; if (parse_int(args[0], v)) curMission.time_limit = v;
                continue;
            }
            if (keyword_equal(cmd, "PlayStartMissionDeltaAnim") || keyword_equal(cmd, "PlayStartMissionCANAnim")) {
                if (args.empty() || args[0].empty()) { unknown_here(); continue; }
                if (keyword_equal(args[0], "none")) continue;
                LevelMissionIntro intro;
                intro.video = args[0];
                if (intro.video.find('.') == std::string::npos)
                    intro.video += keyword_equal(cmd, "PlayStartMissionCANAnim") ? ".CAN" : ".DPK";
                bool valid = true;
                for (size_t i = 1; i < args.size(); ++i) {
                    int id = -1;
                    if (!parse_int(args[i], id) || id < 0) { valid = false; break; }
                    intro.research_prerequisites.push_back(id);
                }
                if (valid) curMission.intro_videos.push_back(std::move(intro));
                else unknown_here(); // malformed gates must never become unconditional clips
                continue;
            }
            // PlayEndDeltaAnim - video po dokončení mise (success)
            if (keyword_equal(cmd, "PlayEndDeltaAnim") && args.size() >= 1) {
                curMission.end_ok_video = args[0];
                continue;
            }
            // PlayEndBadDeltaAnim - video po selhání mise
            if (keyword_equal(cmd, "PlayEndBadDeltaAnim") && args.size() >= 1) {
                curMission.end_bad_video = args[0];
                continue;
            }
            // NextLevelDef - další level po dokončení mise
            if (keyword_equal(cmd, "NextLevelDef") && args.size() >= 1) {
                curMission.next_level_def = args[0];
                curMission.is_level_final = true;
                continue;
            }

            unknown_here();
            continue;
        }

        // --- Event parsing ---
        if (ctx == Ctx::Event && hasEvent) {
            if (keyword_equal(cmd, "AbsTime") && args.size() >= 1) {
                curEvent.abs_time = true;
                parse_int(args[0], curEvent.time_value);
                continue;
            }
            if (keyword_equal(cmd, "Time") && args.size() >= 1) {
                curEvent.abs_time = false;
                parse_int(args[0], curEvent.time_value);
                continue;
            }
            if (keyword_equal(cmd, "EventText") && args.size() >= 1) {
                curEvent.text_id = args[0];
                continue;
            }
            if (keyword_equal(cmd, "Army") && !args.empty()) {
                LevelEventArmy a;
                for (auto& s : args) {
                    int v = 0; if (parse_int(s, v)) a.units.push_back(v);
                }
                curEvent.armies.push_back(std::move(a));
                continue;
            }
            if (keyword_equal(cmd, "WaitForTerritories") && !args.empty()) {
                for (auto& s : args) {
                    int v = 0; if (parse_int(s, v)) curEvent.wait_for_territories.push_back(v);
                }
                continue;
            }
            if (keyword_equal(cmd, "WaitForResearch") && !args.empty()) {
                for (auto& s : args) {
                    int v = 0; if (parse_int(s, v)) curEvent.wait_for_research.push_back(v);
                }
                continue;
            }
            if (keyword_equal(cmd, "RunEvents") && !args.empty()) {
                for (auto& s : args) {
                    int v = 0; if (parse_int(s, v)) curEvent.run_events.push_back(v);
                }
                continue;
            }
            if (keyword_equal(cmd, "ChangeMission") && args.size() >= 2) {
                parse_int(args[0], curEvent.change_mission_territory);
                curEvent.change_mission_name = args[1];
                continue;
            }
            if (keyword_equal(cmd, "AddUnitToPlayer") && args.size() >= 3) {
                LevelEvent::UnitAdd ua;
                parse_int(args[0], ua.unit_id);
                parse_int(args[1], ua.experience_level);
                ua.experience_level = std::clamp(ua.experience_level, 1, 12);
                parse_int(args[2], ua.health);
                if (args.size() >= 4) ua.name = args[3];
                curEvent.add_units.push_back(ua);
                continue;
            }
            if (keyword_equal(cmd, "SetResearchFlag") && args.size() >= 1) {
                int v = 0; if (parse_int(args[0], v)) curEvent.research_flags.push_back(v);
                continue;
            }
            if (keyword_equal(cmd, "SetPlayersTerritory") && args.size() >= 1) {
                parse_int(args[0], curEvent.set_player_territory);
                continue;
            }

            unknown_here();
            continue;
        }

        // mimo bloky: tolerujeme
        unknown_here();
    }

    // kdyby soubor skončil bez '}'
    if (ctx == Ctx::Mission) flush_mission();
    if (ctx == Ctx::Event) flush_event();

    // --- Post-parse linkage ---

    // Original retail SetSpecialTerritory(4) is not a battle objective:
    // LEVEL_09 awards this territory via Event(13) after both key researches.
    for (auto& t : out.territories)
        t.is_special = std::find(specialTerritoryIds.begin(), specialTerritoryIds.end(),
            t.id) != specialTerritoryIds.end();

    // Mark the end territory as final (LASTTERT)
    if (out.end_territory > 0)
    {
        for (auto& t : out.territories)
        {
            if (t.id == out.end_territory)
            {
                t.is_final = true;
                break;
            }
        }
    }

    // Propagate mission Time(X) limits to territory timeout_turns
    // Territory token (e.g. "m04_07") corresponds to Mission(M04_07A) - the A variant.
    for (auto& t : out.territories)
    {
        if (t.timeout_turns > 0)
            continue; // already set explicitly
        const std::string& missionToken = t.mission;
        if (missionToken.empty() || missionToken == "none")
            continue;

        std::string tNameUp = missionToken;
        for (auto& c : tNameUp) c = (char)std::toupper((unsigned char)c);

        // If token ends with digit, also try with 'A' appended (m04_07 -> M04_07A)
        std::string tNameUpA;
        if (!tNameUp.empty() && std::isdigit((unsigned char)tNameUp.back()))
            tNameUpA = tNameUp + "A";

        for (const auto& m : out.missions)
        {
            std::string mNameUp = m.name;
            for (auto& c : mNameUp) c = (char)std::toupper((unsigned char)c);
            if ((mNameUp == tNameUp || (!tNameUpA.empty() && mNameUp == tNameUpA)) && m.time_limit > 0)
            {
                t.timeout_turns = m.time_limit;
                break;
            }
        }
    }

    // Derive next_level_def from filename if not explicitly set
    // e.g. LEVEL_02.DEF -> LEVEL_03.DEF
    if (out.next_level_def.empty())
    {
        std::string stem = path;
        // extract filename
        auto pos = stem.find_last_of("/\\");
        if (pos != std::string::npos) stem = stem.substr(pos + 1);
        // strip extension
        auto dot = stem.rfind('.');
        if (dot != std::string::npos) stem = stem.substr(0, dot);
        // uppercase
        for (auto& c : stem) c = (char)std::toupper((unsigned char)c);

        // Try to find and increment the number suffix: LEVEL_02 -> LEVEL_03
        // Look for last group of digits
        size_t num_end = stem.size();
        while (num_end > 0 && !std::isdigit((unsigned char)stem[num_end - 1]))
            num_end--;
        size_t num_start = num_end;
        while (num_start > 0 && std::isdigit((unsigned char)stem[num_start - 1]))
            num_start--;

        if (num_start < num_end)
        {
            std::string prefix = stem.substr(0, num_start);
            std::string numStr = stem.substr(num_start, num_end - num_start);
            std::string suffix = stem.substr(num_end);
            int num = std::stoi(numStr);
            int width = (int)numStr.size();

            char buf[16];
            std::snprintf(buf, sizeof(buf), "%0*d", width, num + 1);
            out.next_level_def = prefix + buf + suffix + ".DEF";
        }
    }

    return true;
}
