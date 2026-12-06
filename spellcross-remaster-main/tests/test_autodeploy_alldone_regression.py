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

"""Autodeploy and alldone source wiring regressions.

The matcher itself is compiled and executed by test_autodeploy_rules.cpp.
"""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "source/main.cpp").read_text(encoding="utf-8")
MAP = (ROOT / "source/map.cpp").read_text(encoding="utf-8")
HEADER = (ROOT / "source/game_autodeploy.h").read_text(encoding="utf-8")
STRATEGIC = (ROOT / "source/forms/form_level.cpp").read_text(encoding="utf-8")
HOME = (ROOT / "source/forms/form_mmenu.cpp").read_text(encoding="utf-8")


class AutodeployAndAlldoneRegression(unittest.TestCase):
    def test_off_by_default_and_persistent(self):
        self.assertIn("static bool enabled = false;", HEADER)
        self.assertIn('ini.GetBoolValue("STATE", "autodeploy", false)', MAIN)
        self.assertIn('ini.SetBoolValue("STATE", "autodeploy"', MAIN)
        self.assertIn("autodeploy = false",
            (ROOT / "source/config.example.ini").read_text(encoding="utf-8"))

    def test_setting_visible_in_all_three_menus(self):
        for source in (MAIN, STRATEGIC, HOME):
            self.assertIn('spellcross_ui_locale::Tr("menu.autodeploy"', source)
            self.assertIn("spellcross_autodeploy::SetEnabled(ev.IsChecked())", source)
        for language in ("en", "cs"):
            text = (ROOT / "locales" / (language + ".lang")).read_text(encoding="utf-8")
            self.assertIn("menu.autodeploy=", text)

    def test_matching_planned_before_original_placement(self):
        autodeploy = MAIN.split("bool MainFrame::AutoDeployUnits()", 1)[1].split(
            "void MainFrame::FinishDeployment()", 1)[0]
        self.assertLess(autodeploy.index("spellcross_autodeploy::Assign("),
                        autodeploy.index("        PlaceDeploymentUnit("))
        self.assertIn("FinishDeployment();", autodeploy)
        self.assertIn("static_cast<bool>(fixed->unit->isAir()) == available.is_air", autodeploy)
        start = MAIN.split("void MainFrame::StartTacticalGame()", 1)[1].split(
            "bool MainFrame::IsDeploymentSquare(", 1)[0]
        self.assertIn("spellcross_autodeploy::Enabled() && !AutoDeployUnits()", start)

    def test_autodeploy_camera_targets_placed_units(self):
        deployment = MAIN.split("bool MainFrame::AutoDeployUnits()", 1)[1].split(
            "void MainFrame::FinishDeployment()", 1)[0]
        camera = MAIN.split("void MainFrame::CenterDeploymentOnStartSquares()", 1)[1].split(
            "void MainFrame::ShowTacticalWindow()", 1)[0]
        show = MAIN.split("void MainFrame::ShowTacticalWindow()", 1)[1].split(
            "void MainFrame::HideTacticalWindow()", 1)[0]
        paint = MAIN.split("void MainFrame::OnPaintCanvas(", 1)[1].split(
            "// render map", 1)[0]

        self.assertIn("placedPositions.push_back(m_deployment_units[i]->coor)", deployment)
        self.assertIn("m_autoDeploymentFocusTiles = std::move(placedPositions)", deployment)
        self.assertIn("m_autoDeploymentCameraPending && !m_deployment_active", camera)
        self.assertIn("automatic ? m_autoDeploymentFocusTiles : spell_map->start", camera)
        self.assertIn("m_autoDeploymentFocusTiles.clear();", camera)
        self.assertNotIn("m_autoDeploymentCameraPending = false;", show)
        self.assertIn("m_deployment_camera_pending || m_autoDeploymentCameraPending", paint)

    def test_alldone_executes_pending_event_actions(self):
        cheat = MAP.split("bool SpellMap::CompleteAllMissionObjectivesForCheat()", 1)[1].split(
            "void SpellMap::CheckObjectiveNotifications()", 1)[0]
        for marker in ("evt->is_done = true", "message.is_done = true",
                       "evt->HasPendingActions()", "ProcEventsList(pending)",
                       "CheckAndTriggerMissionEnd()"):
            self.assertIn(marker, cheat)
        console = MAIN.split('if (cmd == "ALLDONE")', 1)[1].split(
            'else if (cmd == "AGAINAGAIN")', 1)[0]
        self.assertIn("CompleteAllMissionObjectivesForCheat()", console)


if __name__ == "__main__":
    unittest.main()
