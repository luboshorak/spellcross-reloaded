#=============================================================================
# Spellcross Reloaded
# https://github.com/luboshorak/spellcross-reloaded
# CPAL-1.0 applies only to designated project-owned contributions.
# Previously granted MIT and third-party rights remain in force.
#=============================================================================
# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

"""Source integration guard for original mission scripts and strategic defence.

This intentionally does not claim to simulate the DOS binary or native GUI.
Run with python -m unittest discover -s spellcross-remaster-main/tests -p 'test_*.py'
"""
import pathlib
import re
import unittest
from source_scope import definition, strategic_sources

ROOT = pathlib.Path(__file__).resolve().parents[1]
LEVEL_H = ROOT / "source" / "level.h"
LEVEL_CPP = ROOT / "source" / "level.cpp"
STRAT_H = ROOT / "source" / "forms" / "form_level.h"
STRAT_CPP = ROOT / "source" / "forms" / "form_level.cpp"


class OriginalStrategyScriptsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.level_h = LEVEL_H.read_text(encoding="utf-8")
        cls.level_cpp = LEVEL_CPP.read_text(encoding="utf-8")
        cls.strat_h = STRAT_H.read_text(encoding="utf-8")
        cls.strat = STRAT_CPP.read_text(encoding="utf-8")
        cls.campaign = (STRAT_CPP.parent / "strategic/level_campaign.cpp").read_text(encoding="utf-8")
        cls.battle = (STRAT_CPP.parent / "strategic/level_battle.cpp").read_text(encoding="utf-8")
        cls.render = (STRAT_CPP.parent / "strategic/level_original_render.cpp").read_text(encoding="utf-8")
        cls.input = (STRAT_CPP.parent / "strategic/level_original_input.cpp").read_text(encoding="utf-8")
        cls.save = (STRAT_CPP.parent / "strategic/level_save.cpp").read_text(encoding="utf-8")

    def test_mission_event_ids_preserved_from_def(self):
        self.assertIn("int end_ok_event = -1;", self.level_h)
        self.assertIn('keyword_equal(cmd, "EndOKEvent")', self.level_cpp)
        self.assertIn('keyword_equal(cmd, "EndBadEvent")', self.level_cpp)
        self.assertIn("int time_value = -1;", self.level_h)

    def test_both_mission_outcomes_activate_events(self):
        self.assertIn("ActivateMissionEvent(mission->end_ok_event)", self.battle)
        self.assertGreaterEqual(sum(source.count("ActivateMissionEvent(mission->end_bad_event)") for source in (self.battle, self.campaign)), 2)
        self.assertIn("m_activatedEvents.emplace(eventId, m_turn)", self.campaign)
        self.assertIn("ProcessLevelEvents();", self.strat)

    def test_expired_original_intro_variant_cannot_restart_its_time_limit(self):
        resolver = definition("std::string StrategicLevelFrame::ResolveMissionTokenForTerritory(", strategic_sources())
        self.assertIn("spellcross_strategy::ResolveTerritoryMissionToken(", resolver)
        flow = (ROOT / "source" / "strategic_mission_flow.h").read_text(encoding="utf-8")
        self.assertIn(
            "return ResolveActiveMissionToken(baseMission, introMission, currentMission, launchCount);",
            flow,
        )
        self.assertNotIn("if (launches == 0 &&", resolver)
        self.assertIn('m_territoryCurrentMission[t.id] = to_lower(mission->end_bad_mission)', self.campaign)
        self.assertIn('L"Zbývající čas: %d tahů', self.strat)

    def test_timed_events_are_not_executed_as_immediate_runevents(self):
        self.assertIn("target->time_value <= 0", self.campaign)
        self.assertIn("m_activatedEvents.emplace(run_id, m_turn)", self.campaign)
        self.assertIn("m_turn >= target_turn", self.campaign)

    def test_original_intro_events_fire_and_condition_only_events_wait(self):
        self.assertIn("evt.time_value == -1 && m_turn <= 1", self.campaign)
        self.assertIn("m_activatedEvents.count(evt.id) != 0", self.campaign)
        self.assertIn("if (should_fire && !evt.wait_for_territories.empty())", self.campaign)

    def test_mission_timeout_does_not_fake_territory_loss(self):
        portion = definition("void StrategicLevelFrame::CheckTimeouts()", strategic_sources())
        self.assertNotIn("m_stats.territories_lost++", portion)
        self.assertIn("ActivateMissionEvent(mission->end_bad_event)", portion)

    def test_imported_original_save_only_selects_currently_accessible_sector(self):
        imported = definition("bool StrategicLevelFrame::LoadOriginalBigMapSaveFromPath(", strategic_sources())
        self.assertIn("firstAttackable < 0 && flags == 0x0D", imported)
        self.assertNotIn("flags == 0x1D || flags == 0x0C", imported)

    def test_total_territory_loss_is_not_undone_by_autoload_or_visibility(self):
        self.assertIn("bool m_campaignOwnershipInitialized = false;", self.strat_h)
        self.assertIn("m_ownedTerritories.empty() && !m_campaignOwnershipInitialized", self.strat)
        self.assertIn("m_campaignOwnershipInitialized = hasExplicitOwnership;", self.save)
        self.assertIn('ownershipJson.find("\\\"owned_territories\\\"")', self.save)
        for path in strategic_sources():
            with self.subTest(path=path.name):
                self.assertNotIn("if (m_gameModeEnabled && m_ownedTerritories.empty())", path.read_text(encoding="utf-8-sig"))
        self.assertIn("newWin->m_campaignOwnershipInitialized = true;", self.campaign)

    def test_safe_owned_territory_cannot_launch_an_attack(self):
        self.assertIn("bool StrategicLevelFrame::CanLaunchTerritoryBattle(", self.campaign)
        self.assertIn("if (!owned)\n        return true;", self.campaign)
        self.assertIn("attack.triggered && !attack.completed;", self.campaign)
        self.assertGreaterEqual(
            sum(source.count("CanLaunchTerritoryBattle(m_selectedTerritory)")
                for source in (path.read_text(encoding="utf-8-sig") for path in strategic_sources())), 4
        )
        self.assertIn("bool CanLaunchTerritoryBattle(int territoryId) const;", self.strat_h)

    def test_all_counterattack_declines_use_one_transition(self):
        self.assertIn("void StrategicLevelFrame::SurrenderCounterAttack(", self.campaign)
        self.assertIn("SurrenderCounterAttack(ca)", self.campaign)
        self.assertIn("SurrenderCounterAttack(activeAttack)", self.campaign)
        self.assertIn("SurrenderCounterAttack(*attack)", self.campaign)
        self.assertIn("if (answer != wxYES)\n                return;", self.campaign)
        self.assertIn("attack.territory_lost = true;", self.campaign)
        self.assertIn("SurrenderCounterAttack(CounterAttackState& attack)", self.strat_h)


if __name__ == "__main__":
    unittest.main()
