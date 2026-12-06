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

"""Do not inherit an interrupted enemy phase or mission markers when
switching from one tactical mission to the next (convoy deployment regression).

These source-level checks supplement native Windows compilation and exercise
the mission transitions that cannot be run without original ISO archives.
"""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MAP = (ROOT / "source/map.cpp").read_text(encoding="utf-8")
HUD = (ROOT / "source/tactical/map_hud.cpp").read_text(encoding="utf-8")
MAIN = (ROOT / "source/main.cpp").read_text(encoding="utf-8")


class MissionSessionResetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.close = MAP.split("void SpellMap::Close()", 1)[1].split(
            "// create blank map", 1
        )[0]
        cls.hud = HUD.split("// Render the original enemy-turn HUD", 1)[1].split(
            "// render side fillings", 1
        )[0]
        cls.mission = MAP.split("int SpellMap::MissionStartEvent()", 1)[1].split(
            "// execute list of given events", 1
        )[0]

    def test_new_map_resets_inherited_phase(self):
        for name in (
            "game_mode = false;",
            "enemy_turn_running = false;",
            "enemy_turn_list.clear();",
            "enemy_turn_idx = 0;",
            "enemy_turn_prev_selection = nullptr;",
            "panic_turn_running = false;",
            "panic_turn_list.clear();",
            "reaction_fire_queue.clear();",
            "reaction_fire_active = false;",
        ):
            with self.subTest(name=name):
                self.assertIn(name, self.close)

    def test_no_stale_goal_or_range_overlay(self):
        for marker in ("start.clear();", "escape.clear();", "target.clear();",
                       "unit_range_view_mode_lock = false;",
                       "unit_range_temp_active = 0;"):
            self.assertIn(marker, self.close)

    def test_enemy_hud_cannot_hide_deployment_confirmation(self):
        self.assertIn(
            "isGameMode() && enemy_turn_running && !deployment_mode", self.hud
        )

    def test_convoy_spawn_after_deployment_and_failure_visible(self):
        start = MAIN.split("void MainFrame::StartTacticalGame()", 1)[1].split(
            "// The original Spellcross allowed placement", 1
        )[0]
        finish = MAIN.split("void MainFrame::FinishDeployment()", 1)[1].split(
            "// File > Load custom map", 1
        )[0]
        self.assertIn("if (!m_deployment_active)", start)
        self.assertIn("spell_map->MissionStartEvent();", finish)
        self.assertIn("MissionStart spawn FAILED", self.mission)
        self.assertIn("expected_units=%llu placed_units=%llu failed_units=%llu",
                      self.mission)


if __name__ == "__main__":
    unittest.main()
