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

using spellcross_level_detail::to_upper;
using spellcross_level_detail::to_lower;
using spellcross_level_detail::strategic_english;
using spellcross_level_detail::ChooseStartTerritories_NoBriefing;
using spellcross_level_detail::GetCumulativeResearchFlags;

using spellcross_level_detail::GetStableBaseDir;

bool StrategicLevelFrame::IsTacticalEnemyDescriptionAvailable(int unitType)
{
    EnsureResearchLoaded();
    // RESEARCH.DEF Races / UnitType entries use Data(unit type ID).
    // Unknown hostile units have no dossier text until this exact research
    // project is completed; never expose all enemy text merely on sight.
    for (const ResearchItem& item : m_researchDb)
    {
        if (item.group != "Races" || item.data != unitType ||
            (item.flags != "UnitType" && item.flags != "NewUnit"))
            continue;
        return !item.researchable || m_researchCompleted.count(item.id) != 0;
    }
    return false;
}

void StrategicLevelFrame::RestoreTacticalCompanyIdentities(SpellMap& map) const
{
    // Old tactical saves lost the support flag/name at deployment. Recover
    // only UID-linked campaign companies from their matching strategic state.
    map.LockMap();
    for (auto* unit : map.units)
    {
        if (!unit || unit->is_enemy || unit->strategic_uid == 0 ||
            (unit->spec_type != MapUnitType::NormalUnit && unit->spec_type != MapUnitType::VoluntUnit))
            continue;
        const int index = FindUnitIndexByUid(unit->strategic_uid);
        if (index < 0 || static_cast<size_t>(index) >= m_playerUnits.size())
            continue;
        auto company = m_playerUnits[static_cast<size_t>(index)];
        company.temporary = IsTemporaryUnitIndex(static_cast<size_t>(index));
        if (!unit->name.empty())
            company.extra = unit->name;
        else if (!m_unitStates[static_cast<size_t>(index)].custom_name.empty())
            company.extra = spellcross_company::TacticalName(m_unitStates[static_cast<size_t>(index)].custom_name);
        spellcross_company::ApplyTacticalIdentity(*unit, company);
    }
    map.ReleaseMap();
}

std::vector<LevelData::PlayerUnitAdd> StrategicLevelFrame::GetSelectedUnitsForLaunch() const
{
    std::vector<LevelData::PlayerUnitAdd> result;

    if (m_selectedUnitsForMission.empty())
        return result;

    // Only units that will really enter the battle count towards formation
    // activation. A company on cooldown can remain highlighted from an older
    // selection, but it must not keep a formation bonus alive off-map.
    std::unordered_set<uint32_t> participatingUnits;
    for (uint32_t uid : m_selectedUnitsForMission)
        if (uid != 0 && !IsRosterUidOnCooldown(uid))
            participatingUnits.insert(uid);

    // Map roster row UID -> playerUnits index
    // We need to find which m_playerUnits entries correspond to selected UIDs
    int uidIndex = 0;
    for (size_t pIdx = 0; pIdx < m_playerUnits.size(); ++pIdx)
    {
        const auto& u = m_playerUnits[pIdx];
        for (int inst = 0; inst < u.count; ++inst)
        {
            if (uidIndex < (int)m_rosterRowUids.size())
            {
                const uint32_t uid = m_rosterRowUids[uidIndex];
                if (m_selectedUnitsForMission.count(uid) > 0)
                {
                    // Safety: skip units on cooldown (should not be in selection, but guard anyway)
                    if (pIdx < m_unitStates.size() && m_unitStates[pIdx].cooldown_turns > 0)
                    {
                        ++uidIndex;
                        continue;
                    }
                    // Add this concrete unit instance to the result and carry
                    // the active hierarchy metadata into the tactical map.
                    LevelData::PlayerUnitAdd add;
                    add.unit_id = u.unit_id;
                    add.count = 1;
                    add.health = u.health;
                    add.extra = u.extra;
                    add.strategic_uid = uid;
                    add.temporary = IsTemporaryUnitIndex(pIdx);
                    if (pIdx < m_unitStates.size())
                    {
                        if (!m_unitStates[pIdx].custom_name.empty())
                            add.extra = spellcross_company::TacticalName(m_unitStates[pIdx].custom_name);
                        add.experience = std::max(0, m_unitStates[pIdx].experience);
                        add.experience_level = GetUnitExperienceLevel(u.unit_id, add.experience);
                    }
                    const HierarchyBattleMeta formation = GetHierarchyBattleMeta(uid, participatingUnits);
                    add.formation_id = formation.formation_id;
                    add.formation_level = formation.formation_level;
                    add.formation_attack_bonus = formation.attack_bonus;
                    add.formation_defence_bonus = formation.defence_bonus;
                    add.formation_commander_mask = formation.commander_host_mask;
                    add.carries_commander = formation.carries_commander;
                    if (pIdx < m_unitStates.size())
                    {
                        EnsureUpgradeDefsLoaded();
                        for (int upgradeId : m_unitStates[pIdx].upgrades)
                        {
                            const auto itUpg = m_upgradeDefs.find(upgradeId);
                            if (itUpg == m_upgradeDefs.end()) continue;
                            add.upgrade_move_bonus += itUpg->second.move;
                            add.upgrade_defence_bonus += itUpg->second.defence;
                            add.upgrade_attack_bonus += itUpg->second.attack;
                            add.upgrade_attack_count_bonus += itUpg->second.attackCount;
                            add.upgrade_range_bonus += itUpg->second.range;
                        }
                    }
                    result.push_back(add);
                }
            }
            ++uidIndex;
        }
    }

    return result;
}

const LevelMission* StrategicLevelFrame::FindMissionByNameUpper(const std::string& name_upper) const
{
    for (const auto& m : m_level.missions)
    {
        if (to_upper(m.name) == name_upper)
            return &m;
    }
    return nullptr;
}

std::string StrategicLevelFrame::ResolveMissionTokenForTerritory(int territory_id) const
{
    // The original Territory(..., intro, base, ...) intro is the first
    // mission only; an explicit scripted successor must always win, even
    // when the player has not yet launched an attack.
    int launches = 0;
    auto itL = m_territoryLaunchCount.find(territory_id);
    if (itL != m_territoryLaunchCount.end()) launches = itL->second;

    // find territory record
    const LevelTerritory* terr = nullptr;
    for (const auto& t : m_level.territories)
        if (t.id == territory_id) { terr = &t; break; }

    if (!terr)
        return std::string();

    const auto it = m_territoryCurrentMission.find(territory_id);
    const std::string current = it == m_territoryCurrentMission.end()
        ? std::string() : it->second;
    return spellcross_strategy::ResolveTerritoryMissionToken(
        terr->mission, terr->intro_mission, current, launches, territory_id, m_counterAttacks);
}

wxString StrategicLevelFrame::GetGeneratedBattleBriefing(int territory_id) const
{
    const bool owned = std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(),
        territory_id) != m_ownedTerritories.end();
    const bool defending = std::any_of(m_counterAttacks.begin(), m_counterAttacks.end(),
        [territory_id](const CounterAttackState& attack) {
            return attack.territory_id == territory_id && attack.triggered && !attack.completed;
        });
    if (owned && !defending)
        return spellcross_ui_locale::Tr("strategic.territory_secured", "Territory secured.");
    if (owned)
        return strategic_english(m_spellData)
            ? wxString("Enemy forces are attacking this territory. Destroy all enemy units to hold it.")
            : wxString::FromUTF8("Nepřátelské jednotky útočí na toto území. Zničte všechny nepřátele a území udržte.");
    return strategic_english(m_spellData)
        ? wxString("Enemy forces occupy this territory. Destroy all enemy units to recapture it.")
        : wxString::FromUTF8("Území obsadily nepřátelské jednotky. Zničte všechny nepřátele a získejte území zpět.");
}

std::wstring StrategicLevelFrame::ResolveMapDefPathForMissionToken(const std::string& mission_token) const
{
    if (mission_token.empty() || mission_token == "none")
        return L"";

    namespace fs = std::filesystem;
    std::error_code ec;

    std::vector<std::filesystem::path> bases;

    // 1) Prefer runtime extracted location
    bases.push_back(std::filesystem::path(GetStableBaseDir()) / "temp" / "COMMON");

    // 2) Fallback: where LEVEL DEF lives (often spell_extractfs/data_extracted)
    bases.push_back(std::filesystem::path(m_level.source_path).parent_path());

    // Fallback
    bases.push_back(fs::current_path(ec));

    auto try_in_base = [&](const fs::path& base) -> std::wstring
        {
            if (base.empty() || !fs::exists(base, ec))
                return L"";

            // 0) prefer A variant when token ends with digit
            if (!mission_token.empty())
            {
                char last = mission_token.back();
                if (last >= '0' && last <= '9')
                {
                    const std::string token_lower = to_lower(mission_token) + "a";
                    const std::string token_upper = to_upper(mission_token) + "A";
                    fs::path pVar1 = base / (token_lower + ".def");
                    fs::path pVar2 = base / (token_lower + ".DEF");
                    fs::path pVar3 = base / (token_upper + ".DEF");
                    if (fs::exists(pVar1)) return pVar1.wstring();
                    if (fs::exists(pVar2)) return pVar2.wstring();
                    if (fs::exists(pVar3)) return pVar3.wstring();
                }
            }

            // 1) exact match
            fs::path pExact1 = base / (to_upper(mission_token) + ".DEF");
            fs::path pExact2 = base / (mission_token + ".DEF");
            fs::path pExact3 = base / (mission_token + ".def");
            if (fs::exists(pExact1)) return pExact1.wstring();
            if (fs::exists(pExact2)) return pExact2.wstring();
            if (fs::exists(pExact3)) return pExact3.wstring();

            // 2) multi-variant choice (optional – nechal bych jen v prvním base,
            // ale klidně můžeš i tady – já bych to pro temp\COMMON nechal)
            // ... (tvůj stávající blok s candidates)

            return L"";
        };

    for (const auto& base : bases)
    {
        std::wstring p = try_in_base(base);
        if (!p.empty())
            return p;
    }

    return L"";
}


std::wstring StrategicLevelFrame::ResolveMapDtaPathForMissionToken(const std::string& mission_token) const
{
    if (mission_token.empty() || mission_token == "none")
        return L"";

    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> bases;
    bases.push_back(fs::path(GetStableBaseDir()) / "temp" / "COMMON");
    bases.push_back(fs::path(m_level.source_path).parent_path());
    bases.push_back(fs::current_path(ec));

    std::vector<std::string> tokens;
    // Random enemy attacks are stored by DOS as R0502.MIS, but the
    // accompanying original battlefield is M05_02.DTA. The R token is
    // generated mission state, not a DEF/DTA file name. These DTA assets
    // already ship inside the original COMMON.FS (CZ and EN).
    const std::string lowerToken = to_lower(mission_token);
    if (lowerToken.size() == 5 && lowerToken[0] == 'r' &&
        std::all_of(lowerToken.begin() + 1, lowerToken.end(),
            [](unsigned char c) { return std::isdigit(c) != 0; }))
    {
        tokens.push_back("m" + lowerToken.substr(1, 2) + "_" + lowerToken.substr(3, 2));
    }
    tokens.push_back(mission_token);
    if (!mission_token.empty() && std::isalpha(static_cast<unsigned char>(mission_token.back())))
        tokens.push_back(mission_token.substr(0, mission_token.size() - 1));

    for (const auto& base : bases)
    {
        if (base.empty() || !fs::exists(base, ec))
            continue;
        for (const auto& token : tokens)
        {
            const fs::path p1 = base / (to_upper(token) + ".DTA");
            const fs::path p2 = base / (token + ".DTA");
            const fs::path p3 = base / (to_lower(token) + ".dta");
            if (fs::exists(p1, ec)) return p1.wstring();
            if (fs::exists(p2, ec)) return p2.wstring();
            if (fs::exists(p3, ec)) return p3.wstring();
        }
    }
    return L"";
}

void StrategicLevelFrame::OnLaunch(wxCommandEvent&)
{
    if (m_selectedTerritory < 0 || !m_main || m_main->HasPendingStrategicCutscenes() ||
        !CanLaunchTerritoryBattle(m_selectedTerritory))
        return;

    // Get selected units for this mission
    std::vector<LevelData::PlayerUnitAdd> unitsForMission = GetSelectedUnitsForLaunch();

    if (unitsForMission.empty())
    {
        const wxString message =
            spellcross_ui_locale::Tr("strategic.launch.no_units",
                "No units selected for mission.") +
            "\n\n" +
            spellcross_ui_locale::Tr("strategic.launch.select_units",
                "Select units in the Units list (click to select, Ctrl+click for multiple)") +
            "\n" +
            spellcross_ui_locale::Tr("strategic.launch.select_commander",
                "or click a Commander to select all units under them.");
        spellcross_dialog_ui::ShowThemedMessage(message,
            spellcross_ui_locale::Tr("strategic.launch.title", "Launch"),
            wxOK | wxICON_INFORMATION, this);
        return;
    }

    const int terr_id = m_selectedTerritory;
    std::string token = ResolveMissionTokenForTerritory(terr_id);
    if (token.empty() || token == "none")
        return;

    std::wstring defPath = ResolveMapDefPathForMissionToken(token);
    // DOS creates a separate RxxYY battle for Army attacks even where the
    // territory's ordinary conquest mission has a DEF.
    for (auto it = m_counterAttacks.rbegin(); it != m_counterAttacks.rend(); ++it)
    {
        if (it->territory_id == terr_id && !it->enemy_units.empty() &&
            ((it->triggered && !it->completed) || it->territory_lost))
        {
            defPath.clear();
            break;
        }
    }
    std::wstring dtaPath;
    bool generatedDtaBattle = false;
    std::vector<int> generatedEnemyUnits;

    if (defPath.empty())
    {
        // Starting territories (and therefore their later recaptures) are
        // deliberately DTA-only in the original data.  DOS generated a random
        // defence/recapture mission around that battlefield at runtime.
        dtaPath = ResolveMapDtaPathForMissionToken(token);
        if (dtaPath.empty())
        {
            std::string expected = token;
            const std::string normalized = to_lower(token);
            if (normalized.size() == 5 && normalized[0] == 'r' &&
                std::all_of(normalized.begin() + 1, normalized.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; }))
                expected = "M" + normalized.substr(1, 2) + "_" + normalized.substr(3, 2) + ".DTA";
            else
                expected += ".DTA";

            const std::filesystem::path cache = std::filesystem::path(GetStableBaseDir()) / "temp" / "COMMON";
            wxString diagnostic;
            diagnostic << spellcross_ui_locale::Tr("strategic.launch.mission", "Mission:")
                << " " << wxString::FromUTF8(token) << "\n";
            diagnostic << spellcross_ui_locale::Tr("strategic.launch.expected_terrain", "Expected terrain:")
                << " " << wxString::FromUTF8(expected) << "\n";
            diagnostic << spellcross_ui_locale::Tr("strategic.launch.build", "Build:")
                << " v" SPELLCROSS_VERSION_STRING "\n";
            diagnostic << spellcross_ui_locale::Tr("strategic.launch.cache_directory", "Cache directory:")
                << " " << wxString(cache.wstring()) << "\n";
            diagnostic << spellcross_ui_locale::Tr("strategic.launch.level_def", "Level DEF:")
                << " " << wxString::FromUTF8(m_level.source_path) << "\n";
            diagnostic << spellcross_ui_locale::Tr("strategic.launch.map_not_found",
                "No matching tactical DEF or DTA found.");
            spellcross_dialog_ui::ShowThemedMessage(diagnostic,
                spellcross_ui_locale::Tr("strategic.launch.title", "Launch"),
                wxOK | wxICON_WARNING, this);
            return;
        }

        generatedDtaBattle = true;

        // Prefer the exact scripted Army(...) force that attacked/occupied
        // this territory.  Reverse iteration selects the newest attack when a
        // territory changed hands more than once.
        for (auto it = m_counterAttacks.rbegin(); it != m_counterAttacks.rend(); ++it)
        {
            if (it->territory_id != terr_id || it->enemy_units.empty())
                continue;
            if ((it->triggered && !it->completed) || it->territory_lost)
            {
                generatedEnemyUnits = it->enemy_units;
                break;
            }
        }

        // Backward compatibility for strategic saves created by <= v26: the
        // triggering Level Event was persisted, but the concrete occupying
        // Army(...) list was not. Reconstruct the most recent triggered army
        // event first. This is important for existing saves such as LEVEL_05
        // where R0502.MIS is generated from Event(6)'s exact Army(...) force.
        if (generatedEnemyUnits.empty())
        {
            const LevelEvent* newestTriggeredArmy = nullptr;
            int newestTriggerTurn = std::numeric_limits<int>::min();
            for (const auto& evt : m_level.events)
            {
                if (evt.armies.empty() || !m_triggeredLevelEvents.count(evt.id))
                    continue;

                int effectiveTurn = std::numeric_limits<int>::min();
                if (evt.abs_time)
                {
                    effectiveTurn = evt.time_value;
                }
                else
                {
                    const auto ait = m_activatedEvents.find(evt.id);
                    if (ait != m_activatedEvents.end() && evt.time_value >= 0)
                        effectiveTurn = ait->second + evt.time_value;
                }

                // Some condition-only/chained events do not have a useful
                // numeric trigger turn. They are still valid candidates, but
                // a dated event wins when one is available.
                if (!newestTriggeredArmy || effectiveTurn >= newestTriggerTurn)
                {
                    newestTriggeredArmy = &evt;
                    newestTriggerTurn = effectiveTurn;
                }
            }

            if (newestTriggeredArmy)
            {
                for (const auto& army : newestTriggeredArmy->armies)
                    generatedEnemyUnits.insert(generatedEnemyUnits.end(), army.units.begin(), army.units.end());
            }
        }

        // Last-resort fallback when no persisted event can identify the old
        // attack: reconstruct a deterministic random-attack sized force from
        // LevelInit::AttackUnits/AttackSpecialUnits/AttackFlags.
        if (generatedEnemyUnits.empty())
        {
            int normalCount = 0;
            int specialCount = 0;
            if (m_level.attack_flags.size() >= 4)
            {
                normalCount = std::max(1, (m_level.attack_flags[0] + m_level.attack_flags[1]) / 2);
                // Arguments 3/4 are XP bounds, not special-company counts.
                specialCount = m_level.attack_special_units.empty() ? 0 : 1;
            }
            else
            {
                size_t playerCompanies = 0;
                for (const auto& u : unitsForMission)
                    playerCompanies += static_cast<size_t>(std::max(0, u.count));
                normalCount = std::clamp(static_cast<int>(playerCompanies), 6, 18);
                specialCount = m_level.attack_special_units.empty() ? 0 : std::max(1, normalCount / 5);
            }

            if (!m_level.attack_units.empty())
                for (int i = 0; i < normalCount; ++i)
                    generatedEnemyUnits.push_back(m_level.attack_units[static_cast<size_t>(i) % m_level.attack_units.size()]);
            if (!m_level.attack_special_units.empty())
                for (int i = 0; i < specialCount; ++i)
                    generatedEnemyUnits.push_back(m_level.attack_special_units[static_cast<size_t>(i) % m_level.attack_special_units.size()]);
        }

        if (generatedEnemyUnits.empty())
        {
            spellcross_dialog_ui::ShowThemedMessage(
                spellcross_ui_locale::Tr("strategic.launch.no_counterattack_force",
                    "This DTA-only territory has no counter-attack force data."),
                spellcross_ui_locale::Tr("strategic.launch.title", "Launch"),
                wxOK | wxICON_WARNING, this);
            return;
        }
    }
    // Store pending mission for result handling
    m_pendingMission.valid = true;
    m_pendingMission.territory_id = terr_id;
    m_pendingMission.mission_token = token;
    m_pendingMission.counter_attack_id = 0;
    for (auto it = m_counterAttacks.rbegin(); it != m_counterAttacks.rend(); ++it)
    {
        if (it->territory_id == terr_id && it->triggered && !it->completed)
        {
            m_pendingMission.counter_attack_id = it->attack_id;
            break;
        }
    }
    // Record both legacy player-unit indices and the concrete roster UIDs.
    // UIDs are required to identify the exact company (and therefore the
    // exact commander host) that died in the tactical battle.
    m_pendingMission.sent_unit_indices.clear();
    m_pendingMission.sent_unit_uids.clear();
    {
        int uidIndex = 0;
        for (size_t pIdx = 0; pIdx < m_playerUnits.size(); ++pIdx)
        {
            const auto& u = m_playerUnits[pIdx];
            for (int inst = 0; inst < u.count; ++inst)
            {
                if (uidIndex < (int)m_rosterRowUids.size())
                {
                    const uint32_t uid = m_rosterRowUids[(size_t)uidIndex];
                    if (m_selectedUnitsForMission.count(uid) > 0 && !IsRosterUidOnCooldown(uid))
                    {
                        m_pendingMission.sent_unit_indices.push_back(pIdx);
                        m_pendingMission.sent_unit_uids.push_back(uid);
                    }
                }
                ++uidIndex;
            }
        }
    }
    
    // Show briefing in game mode
    if (m_gameModeEnabled)
    {
        ShowBriefing(terr_id);
    }
    for (size_t i = 0; i < unitsForMission.size(); ++i)
    {
        const auto& u = unitsForMission[i];
    }

    spellcross_diag::Log(spellcross_diag::Level::Info, "STRATEGY",
        "Mission launch territory=%d token=%s companies=%llu generated=%d",
        terr_id, token.c_str(), static_cast<unsigned long long>(unitsForMission.size()),
        static_cast<int>(generatedDtaBattle));
    bool ok = generatedDtaBattle
        ? m_main->LoadGeneratedStrategicBattleFromDtaPath(dtaPath, unitsForMission, generatedEnemyUnits,
            m_level.attack_flags.size() >= 4 ? m_level.attack_flags[2] : 1,
            m_level.attack_flags.size() >= 4 ? m_level.attack_flags[3] : 1)
        : m_main->LoadMapFromDefPath(defPath, unitsForMission);

    // Never hide a deployment/load failure by silently restarting the map
    // without the player's selected companies. Such a fallback breaks the
    // pending roster UID mapping and can corrupt subsequent battle results.

    if (!ok)
    {
        const wxString source = generatedDtaBattle ? wxString(dtaPath) : wxString(defPath);
        const wxString failure = generatedDtaBattle
            ? spellcross_ui_locale::Tr("strategic.launch.generated_dta_failed",
                "Generated DTA strategic battle failed") + "\nDTA:\n"
            : spellcross_ui_locale::Tr("strategic.launch.def_load_failed",
                "LoadMapFromDefPath FAILED") + "\nDEF:\n";
        spellcross_dialog_ui::ShowThemedMessage(failure + source,
            spellcross_ui_locale::Tr("strategic.launch.title", "Launch"),
            wxOK | wxICON_ERROR, this);
        // No tactical mission was launched; do not leave a valid pending
        // result that could be applied to a later, unrelated map.
        spellcross_diag::Log(spellcross_diag::Level::Error, "STRATEGY",
            "Mission load failed territory=%d token=%s", terr_id, token.c_str());
        m_pendingMission = PendingMissionResult{};
        return;
    }

    // update launch count
    m_territoryLaunchCount[terr_id] += 1;

    // IMPORTANT: mission progression happens only after HandleMissionResult().
    // Advancing EndOKMission here used to corrupt the campaign when a mission
    // was failed/aborted and also skipped chained final missions.

    // Clear selection after launch
    m_selectedUnitsForMission.clear();
    m_selectedCommandersForMission.clear();

    // persist progression before leaving the strategic screen
    SaveStrategicState();

    // The original game exposed a tactical-resolution selector in STROPT.QH,
    // but the remake renderer does not implement those legacy modes. Keep the
    // current application/window size unchanged when entering a battle.

    // Use the actual loaded DEF variant; generated recapture battles have no
    // authored mission intro. Queue only after the map has loaded successfully.
    if (m_gameModeEnabled && !generatedDtaBattle)
    {
        const auto missionName = to_upper(std::filesystem::path(defPath).stem().string());
        if (const auto* mission = FindMissionByNameUpper(missionName))
        {
            const auto flags = spellcross_strategy::EffectiveResearchFlags(
                m_level.research_flags, m_level.events, m_triggeredLevelEvents);
            for (const auto& intro : mission->intro_videos)
            {
                const bool allowed = std::all_of(intro.research_prerequisites.begin(),
                    intro.research_prerequisites.end(), [&](int id) {
                        return m_researchCompleted.count(id) != 0 || flags.count(id) != 0;
                    });
                if (allowed) PlayVideo(intro.video);
            }
        }
    }
    // Keep the strategic frame alive for the result callback. Deployment and
    // mission-start events must not run underneath an intro cinematic.
    m_main->StartTacticalGameAfterStrategicCutscenes();
    Hide();
}


void StrategicLevelFrame::HandleMissionResult(int territory_id, bool success, const std::string& mission_token)
{
    spellcross_diag::Log(spellcross_diag::Level::Info, "STRATEGY",
        "Applying mission result territory=%d token=%s success=%d turn=%d",
        territory_id, mission_token.c_str(), static_cast<int>(success), m_turn);
    // A resumed tactical save must resolve the exact strategic attack that
    // launched it. Never apply an orphaned defence result as an ordinary
    // conquest: that would grant unrelated EndOK rewards and change ownership.
    // Legacy tactical saves (no attack ID) keep the old matching behavior.
    if (m_pendingMission.counter_attack_id != 0)
    {
        const bool matchingAttack = std::any_of(m_counterAttacks.begin(),
            m_counterAttacks.end(), [this, territory_id](const CounterAttackState& ca)
            {
                return ca.attack_id == m_pendingMission.counter_attack_id &&
                    ca.territory_id == territory_id && ca.triggered && !ca.completed;
            });
        if (!matchingAttack)
        {
            spellcross_diag::Log(spellcross_diag::Level::Error, "STRATEGY",
                "Orphaned defence result territory=%d attack_id=%d",
                territory_id, m_pendingMission.counter_attack_id);
            wxLogError("[STRATEGY] Orphaned defence result: territory %d, attack ID %d. Campaign left unchanged.",
                territory_id, m_pendingMission.counter_attack_id);
            m_pendingMission.valid = false;
            return;
        }
    }

    // A legacy tactical save can still call this with the old conquest token.
    // Resolve its actual battle role before completing/removing the attack.
    const std::string resolvedBattle = ResolveMissionTokenForTerritory(territory_id);
    const bool generatedBattle = spellcross_strategy::IsGeneratedMissionToken(mission_token) ||
        spellcross_strategy::IsGeneratedMissionToken(resolvedBattle);
    if (generatedBattle)
    {
        m_territoryCurrentMission[territory_id] =
            spellcross_strategy::IsGeneratedMissionToken(resolvedBattle)
                ? resolvedBattle : to_lower(mission_token);
        m_territoryTimeoutTurn.erase(territory_id);
    }

    // Collect battle results from the tactical map (losses, damage, unit experience).
    // John Alexander's *strategic* XP is not derived from kill counts; the
    // original campaign scripts provide the mission rewards explicitly via
    // EndOK(money, experience) in LEVEL_XX.DEF.
    CollectAndApplyBattleResults(success);

    // Resolve the exact mission record once. Territory tokens often omit the
    // trailing variant letter (m02_02 -> M02_02A).
    const LevelMission* mission = FindMissionByNameUpper(to_upper(mission_token));
    if (!mission)
    {
        std::string tokenUp = to_upper(mission_token);
        if (!tokenUp.empty() && std::isdigit((unsigned char)tokenUp.back()))
            mission = FindMissionByNameUpper(tokenUp + "A");
    }

    // Check if this was a counter-attack mission
    bool wasCounterAttack = false;
    for (auto attack = m_counterAttacks.rbegin(); attack != m_counterAttacks.rend(); ++attack)
    {
        auto& ca = *attack;
        if (ca.territory_id == territory_id && ca.triggered && !ca.completed &&
            // A battle's result may only complete the attack that launched
            // it. Older v1-v3 tactical saves have no ID and retain the
            // previous latest-first fallback.
            (m_pendingMission.counter_attack_id == 0 ||
             ca.attack_id == m_pendingMission.counter_attack_id))
        {
            wasCounterAttack = true;
            if (success)
            {
                ca.completed = true;
                ca.territory_lost = false;
                ca.enemy_units.clear();
            }
            else
            {
                // Counter-attack defense failed — territory is lost. Keep the
                // attacking force attached to the territory so a later
                // recapture can rebuild the DOS-generated DTA battle.
                ca.completed = true;
                ca.territory_lost = true;
                auto it = std::find(m_ownedTerritories.begin(), m_ownedTerritories.end(), territory_id);
                if (it != m_ownedTerritories.end())
                    m_ownedTerritories.erase(it);
                m_stats.territories_lost++;
            }
            break;
        }
    }

    // Generated defence has its own outcome; conquest DEF rewards, successor
    // missions and chapter completion do not belong to this battle.
    if (wasCounterAttack || generatedBattle)
        mission = nullptr;

    if (success)
    {
        m_stats.missions_completed++;
        // Keep this legacy counter for save compatibility/debug statistics.
        // It is deliberately NOT used for John Alexander's rank.
        m_player.actions++;

        // Original strategic reward semantics from LEVEL_XX.DEF:
        //     EndOK(<money>, <player experience>)
        // Examples from the original data:
        //     M02_02A EndOK(50,40)
        //     M04_16A EndOK(780,2800)
        //     M09_13A EndOK(600,15000)
        // The previous restoration ignored these fields and invented XP from
        // enemy unit kills, which broke the intended promotion curve.
        const int money_award = mission ? std::max(0, mission->end_ok_x) : 0;
        const int xp_award = mission ? std::max(0, mission->end_ok_y) : 0;
        m_money += money_award;
        m_player.experience += xp_award;
        RecomputePlayerRank();
        // Recheck ALL officers when John is promoted: a veteran whose own
        // battle count already qualified can finally pass the old rank cap,
        // even if his host company did not participate in this battle.
        ApplyCommanderRankPromotions();

        // Play end_ok_video if defined
        if (mission && !mission->end_ok_video.empty() && mission->end_ok_video != "none")
        {
            PlayVideo(mission->end_ok_video);
        }

        const bool hasSuccessor = mission && !mission->end_ok_mission.empty() && mission->end_ok_mission != "none";

        if (hasSuccessor)
        {
            // Multi-stage territory: keep it hostile and move to the next mission
            // only after a successful result.  This is essential for e.g. the
            // final territories in LEVEL_07 and LEVEL_10 (A -> B).
            m_territoryCurrentMission[territory_id] = to_lower(mission->end_ok_mission);
            m_territoryTimeoutTurn.erase(territory_id);
        }
        else if (!wasCounterAttack)
        {
            // A territory is secured only when its successful mission chain ends.
            ConquestTerritory(territory_id);

            // If this was a recapture of a DTA-only starting territory, its
            // stored occupying force has now been defeated and must not leak
            // into a future battle for the same territory.
            for (auto& ca : m_counterAttacks)
            {
                if (ca.territory_id == territory_id && ca.territory_lost)
                {
                    ca.territory_lost = false;
                    ca.enemy_units.clear();
                }
            }
        }

        // Campaign progression is driven by LevelInit::End(n).  Earlier builds
        // also treated "all territories conquered" (and a mission-level flag)
        // as an unconditional completion trigger.  That is NOT the original
        // strategic flow and could jump LEVEL_02 -> LEVEL_03 after the first
        // conquered territory when restored/save state got out of sync.
        //
        // In the original campaign the crossed-swords territory is exactly the
        // End(n) territory.  A level advances only after the terminal successful
        // mission on that territory.  If that mission has EndOKMission(next), the
        // territory remains hostile and the next stage must be completed first.
        bool isLevelComplete = false;
        if (!hasSuccessor && !wasCounterAttack)
        {
            if (m_level.end_territory > 0)
            {
                // Be deliberately strict: both the pending territory id and the
                // resolved mission token must belong to the End(n) territory.
                // This also protects against stale pending-mission state from an
                // older save/build.
                const LevelTerritory* finalTerr = nullptr;
                for (const auto& t : m_level.territories)
                    if (t.id == m_level.end_territory) { finalTerr = &t; break; }

                bool tokenMatchesFinal = (territory_id == m_level.end_territory);
                if (tokenMatchesFinal && finalTerr && !mission_token.empty())
                {
                    const std::string tokenUp = to_upper(mission_token);
                    const std::string baseUp = to_upper(finalTerr->mission);
                    const std::string introUp = to_upper(finalTerr->intro_mission);
                    tokenMatchesFinal =
                        (!baseUp.empty() && baseUp != "NONE" && tokenUp.rfind(baseUp, 0) == 0) ||
                        (!introUp.empty() && introUp != "NONE" && tokenUp.rfind(introUp, 0) == 0);
                }
                isLevelComplete = !wasCounterAttack && !generatedBattle &&
                    (territory_id == m_level.end_territory) && tokenMatchesFinal;
            }
            else if (mission && mission->is_level_final)
            {
                // Compatibility for custom definitions that do not use End(n).
                isLevelComplete = true;
            }
            else if (!m_gameModeEnabled && !generatedBattle)
            {
                // Editor/debug fallback only.  The campaign must never use this
                // shortcut because discovery order and End(n) are authoritative.
                isLevelComplete = AreAllTerritoriesConquered();
            }
        }

        if (isLevelComplete)
        {
            // Once the terminal End(n) mission is won the old map is over.
            // Do not dispatch its outstanding AbsTime/WaitForTerritories/
            // EndOKEvent actions: these can produce obsolete Army warnings
            // or reinforcements immediately before chapter transition.
            // The next chapter reads its own scripted unlocks/intro events.
            SaveMissionStats();
            SaveStrategicState();
            AdvanceToNextLevel();
            return;
        }

        // Only a mission that stays in this chapter can activate its
        // immediate EndOKEvent. Other due events belong to the old chapter
        // and must not run after its terminal End(n) battle.
        if (mission && mission->end_ok_event >= 0)
        {
            ActivateMissionEvent(mission->end_ok_event);
            ProcessLevelEvents();
        }
    }
    else
    {
        m_stats.missions_failed++;
        // A survived deployment counts even when the mission was not won.
        // No EndOK experience is added to John on this path.
        ApplyCommanderRankPromotions();

        // Play end_bad_video if defined
        if (mission && !mission->end_bad_video.empty() && mission->end_bad_video != "none")
        {
            PlayVideo(mission->end_bad_video);
        }

        // Check if mission has end_bad_mission (retry variant)
        if (mission && !mission->end_bad_mission.empty() && mission->end_bad_mission != "none")
        {
            m_territoryCurrentMission[territory_id] = to_lower(mission->end_bad_mission);
            // The replacement mission owns its own Time(...) rule.
            m_territoryTimeoutTurn.erase(territory_id);
        }
        if (mission && mission->end_bad_event >= 0)
        {
            ActivateMissionEvent(mission->end_bad_event);
            ProcessLevelEvents();
        }
    }

    m_pendingMission.valid = false;

    ApplyTerritoryVisibility();
    MarkOverlayDirty();
    if (m_gameModeEnabled && m_ownedTerritories.empty() && m_main)
    {
        SaveMissionStats();
        SaveStrategicState();
        m_main->FailCampaignAfterCutscenes();
        return;
    }
    CheckTimeouts();

    SaveMissionStats();
    SaveStrategicState();
    RefreshUI();
}

StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults(bool success)
{
    LossBlock empty_result{};

    if (!m_main || !m_main->spell_data)
        return empty_result;

    // Access the tactical map that just finished
    SpellMap* tactical_map = m_main->GetSpellMap();
    if (!tactical_map || !tactical_map->IsLoaded())
    {
        return empty_result;
    }

    // --- 1) Count losses by category ---
    // Dead tactical units are physically removed from SpellMap during combat.
    // Therefore counting only units still present at mission end under-reports
    // casualties. SpellMap keeps an authoritative per-mission casualty ledger
    // at the moment each destroyed company is removed.
    const auto tacticalLosses = tactical_map->GetMissionLossStats();
    LossBlock mission_alliance_losses{};
    mission_alliance_losses.light = tacticalLosses.alliance_light;
    mission_alliance_losses.heavy = tacticalLosses.alliance_heavy;
    mission_alliance_losses.air = tacticalLosses.alliance_air;
    mission_alliance_losses.commanders = tacticalLosses.alliance_commanders;

    LossBlock mission_enemy_losses{};
    mission_enemy_losses.light = tacticalLosses.enemy_light;
    mission_enemy_losses.heavy = tacticalLosses.enemy_heavy;
    mission_enemy_losses.air = tacticalLosses.enemy_air;
    mission_enemy_losses.commanders = tacticalLosses.enemy_commanders;

    // Update loss statistics (both level and all-time)
    m_lossStats.alliance_level.light += mission_alliance_losses.light;
    m_lossStats.alliance_level.heavy += mission_alliance_losses.heavy;
    m_lossStats.alliance_level.air += mission_alliance_losses.air;
    m_lossStats.alliance_level.commanders += mission_alliance_losses.commanders;

    m_lossStats.alliance_all.light += mission_alliance_losses.light;
    m_lossStats.alliance_all.heavy += mission_alliance_losses.heavy;
    m_lossStats.alliance_all.air += mission_alliance_losses.air;
    m_lossStats.alliance_all.commanders += mission_alliance_losses.commanders;

    m_lossStats.enemy_level.light += mission_enemy_losses.light;
    m_lossStats.enemy_level.heavy += mission_enemy_losses.heavy;
    m_lossStats.enemy_level.air += mission_enemy_losses.air;
    m_lossStats.enemy_level.commanders += mission_enemy_losses.commanders;

    m_lossStats.enemy_all.light += mission_enemy_losses.light;
    m_lossStats.enemy_all.heavy += mission_enemy_losses.heavy;
    m_lossStats.enemy_all.air += mission_enemy_losses.air;
    m_lossStats.enemy_all.commanders += mission_enemy_losses.commanders;
    // --- 2) Sync unit health / damage / deaths back to player roster ---
    // Only touch roster entries that were actually sent to the mission (sent_unit_indices).
    const auto& sent = m_pendingMission.sent_unit_indices;

    // Do not return early when no roster company was explicitly deployed.
    // Some missions can award an ArmyUnit/VoluntUnit entirely through mission
    // events; those survivors still need to be processed by the persistence
    // block below.  An empty `sent` list simply means there is no existing
    // strategic company whose damage/death must be synchronized.

    // Build ordered list of surviving alliance units from the tactical map
    std::vector<MapUnit*> survivors;
    for (auto* u : tactical_map->units)
    {
        if (!u || !u->unit) continue;
        if (u->is_enemy) continue;
        if (u->isDead()) continue;
        survivors.push_back(u);
    }

    // Concrete strategic UIDs make commander deaths unambiguous even when
    // several identical unit types were sent to the same battle.
    std::unordered_set<uint32_t> survivingStrategicUids;
    for (auto* s : survivors)
        if (s->strategic_uid != 0)
            survivingStrategicUids.insert(s->strategic_uid);

    // Tactical saves from older versions may lose strategic_uid for living
    // units. The roster-matching loop below already pairs those survivors with
    // their deployed company by type; use that SAME pairing for officer battle
    // counts and deaths. Do not mark hosts dead based on tactical UIDs alone.
    std::unordered_set<uint32_t> returnedStrategicUids = survivingStrategicUids;

    // New campaign launches carry an exact strategic UID into every tactical
    // company.  Use it as the primary identity so two companies of the same
    // type cannot swap damage/experience on the way back to the strategic map.
    // The type/order fallback remains only for old battle saves that predate
    // strategic_uid.
    std::unordered_map<uint32_t, MapUnit*> survivorByUid;
    std::unordered_map<int, std::vector<MapUnit*>> survivorsByType;
    for (auto* s : survivors)
    {
        if (s->strategic_uid != 0)
            survivorByUid[s->strategic_uid] = s;
        survivorsByType[s->unit->type_id].push_back(s);
    }

    // Ensure m_unitStates covers all roster entries (it may be empty if user
    // never opened the Units page before the first battle).
    while (m_unitStates.size() < m_playerUnits.size())
    {
        UnitInstanceState state;
        state.uid = m_nextRosterUid++;
        m_unitStates.push_back(state);
    }
    RebuildRosterRowUidsFromUnitStates();

    // New battle snapshots contain exact sent UIDs. Legacy battle snapshots
    // only contain roster indices: map those to their stable roster identity
    // so an officer can still gain a battle after a UID-less survivor returns.
    std::unordered_set<uint32_t> deployedStrategicUids;
    for (size_t si = 0; si < sent.size(); ++si)
    {
        const size_t rosterIdx = sent[si];
        if (rosterIdx >= m_playerUnits.size())
            continue;
        uint32_t uid = si < m_pendingMission.sent_unit_uids.size()
            ? m_pendingMission.sent_unit_uids[si] : 0;
        if (uid == 0 && rosterIdx < m_unitStates.size())
            uid = m_unitStates[rosterIdx].uid;
        if (uid != 0)
            deployedStrategicUids.insert(uid);
    }

    std::unordered_map<int, size_t> consumedByType;
    std::unordered_set<MapUnit*> matchedSurvivors;
    std::vector<size_t> deadIndices;

    for (size_t si = 0; si < sent.size(); ++si)
    {
        const size_t rosterIdx = sent[si];
        if (rosterIdx >= m_playerUnits.size())
            continue;

        auto& pu = m_playerUnits[rosterIdx];
        const uint32_t sentUid = si < m_pendingMission.sent_unit_uids.size()
            ? m_pendingMission.sent_unit_uids[si] : 0;

        MapUnit* survivor = nullptr;
        if (sentUid != 0)
        {
            auto itUid = survivorByUid.find(sentUid);
            if (itUid != survivorByUid.end())
                survivor = itUid->second;
        }

        // Compatibility with tactical saves created before strategic UID
        // persistence: match the next still-unconsumed survivor of this type.
        if (!survivor)
        {
            const int tid = pu.unit_id;
            auto it = survivorsByType.find(tid);
            size_t& pos = consumedByType[tid];
            if (it != survivorsByType.end())
            {
                // Legacy type matching may only consume a company that has
                // no strategic UID. A UID-bearing survivor belongs to its
                // exact company and must not be stolen by another casualty.
                while (pos < it->second.size() &&
                    (matchedSurvivors.count(it->second[pos]) != 0 ||
                     it->second[pos]->strategic_uid != 0))
                    ++pos;
                if (pos < it->second.size())
                    survivor = it->second[pos++];
            }
        }

        if (!survivor)
        {
            deadIndices.push_back(rosterIdx);
            continue;
        }

        matchedSurvivors.insert(survivor);
        // A UID-less tactical survivor matched to this deployed roster row
        // must also count as a returned commander host. Never credit a
        // nonzero mismatching tactical UID.
        const uint32_t knownStrategicUid = sentUid != 0 ? sentUid :
            (rosterIdx < m_unitStates.size() ? m_unitStates[rosterIdx].uid : 0);
        spellcross_strategy::RecordReturnedStrategicUnit(
            returnedStrategicUids, knownStrategicUid, survivor->strategic_uid);

        // The tactical Info dialog renames this concrete company in CP895.
        // Synchronize by its roster identity, so the new name survives the
        // mission debrief, later chapter transitions and strategic JSON saves.
        pu.extra = survivor->name.empty() ? "-" : survivor->name;
        if (rosterIdx < m_unitStates.size())
            m_unitStates[rosterIdx].custom_name = survivor->name.empty()
                ? std::string()
                : spellcross_company::OriginalNameToUtf8(survivor->name);

        // Convert tactical casualties into post-battle strength. After a
        // victory, wounded survivors heal; only dead require recruits (#155).
        pu.health = spellcross_strategy::RecoveredStrategicHealth(
            survivor->man, survivor->wounded,
            survivor->unit ? survivor->unit->cnt : 0,
            survivor->damage_remainder,
            survivor->unit && survivor->unit->isSingleMan(), success);

        if (rosterIdx < m_unitStates.size())
        {
            // Stage 6.13 sends the strategic total XP into battle, therefore
            // the survivor already contains the new TOTAL, not a mission delta.
            m_unitStates[rosterIdx].experience = std::max(0, survivor->experience);
            m_unitStates[rosterIdx].level = GetUnitExperienceLevel(pu.unit_id,
                m_unitStates[rosterIdx].experience);
            m_unitStates[rosterIdx].cooldown_turns =
                std::max(m_unitStates[rosterIdx].cooldown_turns, 1);
            m_unitStates[rosterIdx].cooldown_reason = 1;
        }
    }

    // Only after the exact-UID and legacy UID-less survivor matching is
    // complete can we safely distinguish a dead commander from a survivor.
    std::unordered_set<uint32_t> deadStrategicUids;
    for (uint32_t uid : m_pendingMission.sent_unit_uids)
        if (uid != 0 && returnedStrategicUids.count(uid) == 0)
            deadStrategicUids.insert(uid);
    RemoveCommandersHostedByDeadUnits(deadStrategicUids);

    std::unordered_set<uint32_t> countedCommanders;
    int countedBattleOfficers = 0;
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type != "commander" || slot.commander_uid == 0 ||
            slot.assigned_unit_uid == 0 ||
            deployedStrategicUids.count(slot.assigned_unit_uid) == 0 ||
            returnedStrategicUids.count(slot.assigned_unit_uid) == 0 ||
            !countedCommanders.insert(slot.commander_uid).second)
            continue;

        auto commander = std::find_if(m_playerCommanders.begin(), m_playerCommanders.end(),
            [&](const CommanderRec& c) { return c.uid == slot.commander_uid; });
        if (commander == m_playerCommanders.end())
            continue;

        const int previousBattles = commander->battles_fought;
        commander->battles_fought = std::min(previousBattles + 1, 1000000);
        ++countedBattleOfficers;
        spellcross_diag::Log(spellcross_diag::Level::Info, "COMMANDER",
            "Completed deployment uid=%u name=%s host_uid=%u battles=%d->%d",
            static_cast<unsigned>(commander->uid), commander->name.c_str(),
            static_cast<unsigned>(slot.assigned_unit_uid),
            previousBattles, commander->battles_fought);
    }
    spellcross_diag::Log(spellcross_diag::Level::Info, "COMMANDER",
        "Mission result: roster_sent=%llu returned=%llu officers_credited=%d",
        static_cast<unsigned long long>(deployedStrategicUids.size()),
        static_cast<unsigned long long>(returnedStrategicUids.size()),
        countedBattleOfficers);

    // Remove dead concrete companies backwards so remaining indices stay valid.
    std::sort(deadIndices.begin(), deadIndices.end(), std::greater<size_t>());
    deadIndices.erase(std::unique(deadIndices.begin(), deadIndices.end()), deadIndices.end());
    for (size_t idx : deadIndices)
    {
        if (idx >= m_playerUnits.size())
            continue;
        m_playerUnits.erase(m_playerUnits.begin() + static_cast<std::ptrdiff_t>(idx));
        if (idx < m_unitStates.size())
            m_unitStates.erase(m_unitStates.begin() + static_cast<std::ptrdiff_t>(idx));
    }
    RebuildRosterRowUidsFromUnitStates();

    // Mission-created allied units are NOT all equivalent.  The original DEF
    // type is the persistence contract:
    //   MissionUnit = blue-striped helper for this tactical mission only
    //   SpecUnit    = red-striped mission-critical/special unit
    //   VoluntUnit  = volunteer/support company kept for this strategic map
    //   ArmyUnit    = joins the player's permanent strategic army if it survives
    //
    // M01_01A proves the important distinction explicitly: the infantry found
    // during the escape are MissionUnit, while the commando in the palisades is
    // ArmyUnit.  M08_18A uses VoluntUnit, which maps naturally to the existing
    // strategic temporary-company lifetime and is removed on chapter transition.
    for (auto* s : survivors)
    {
        if (!s || matchedSurvivors.count(s) != 0)
            continue;
        if (s->strategic_uid != 0)
            continue;
        const bool permanentArmyUnit = s->spec_type == MapUnitType::ArmyUnit;
        const bool chapterVolunteer = s->spec_type == MapUnitType::VoluntUnit;
        if (!permanentArmyUnit && !chapterVolunteer)
            continue;

        LevelData::PlayerUnitAdd pu;
        pu.unit_id = s->unit->type_id;
        pu.count = 1;
        pu.health = spellcross_strategy::RecoveredStrategicHealth(
            s->man, s->wounded,
            s->unit ? s->unit->cnt : 0,
            s->damage_remainder,
            s->unit && s->unit->isSingleMan(), success);
        pu.extra = s->name.empty() ? "-" : s->name;
        pu.experience = std::max(0, s->experience);
        pu.experience_level = std::clamp(s->experience_level > 0
            ? s->experience_level : s->experience_init, 1, 12);
        m_playerUnits.push_back(pu);

        UnitInstanceState state;
        state.uid = m_nextRosterUid++;
        state.experience = pu.experience;
        state.level = GetUnitExperienceLevel(pu.unit_id, state.experience);
        if (!s->name.empty() && s->name != "-")
            state.custom_name = spellcross_company::OriginalNameToUtf8(s->name);
        state.cooldown_turns = 1;
        state.cooldown_reason = 1;
        state.temporary = chapterVolunteer;
        m_unitStates.push_back(std::move(state));
    }
    RebuildRosterRowUidsFromUnitStates();

    return mission_enemy_losses;
}

