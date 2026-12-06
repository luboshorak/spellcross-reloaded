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

"""#181: the retail chapter-10 ending must drain every clip before completion."""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources

SRC = Path(__file__).resolve().parents[1] / "source"
MAIN = (SRC / "main.cpp").read_text(encoding="utf-8")
LEVEL = (SRC / "forms" / "form_level.cpp").read_text(encoding="utf-8")
HEADER = (SRC / "main.h").read_text(encoding="utf-8")


class CampaignFinaleRegression(unittest.TestCase):
    def test_terminal_level_not_presented_as_a_stuck_strategy_map(self):
        advance = definition("void StrategicLevelFrame::AdvanceToNextLevel()", strategic_sources())
        final = advance.split("if (currentNumber == 10 && requestedNumber == 11)", 1)[1]
        final = final.split("\n        spellcross_dialog_ui::ShowThemedMessage(", 1)[0]
        self.assertIn("m_pendingMission.valid = false;", final)
        self.assertIn("SaveStrategicState();", final)
        self.assertIn("m_main->CompleteCampaignAfterCutscenes();", final)
        self.assertNotIn('"Campaign Complete"', final)
        self.assertLess(
            advance.index("for (const auto& clip : m_level.outro_videos)"),
            advance.index("if (currentNumber == 10 && requestedNumber == 11)"),
        )

    def test_outro_queue_is_preserved_through_finale(self):
        self.assertIn("void CompleteCampaignAfterCutscenes();", HEADER)
        self.assertIn("bool m_campaignCompletionPending = false;", HEADER)

        play = MAIN.split("void MainFrame::PlayNextStrategicCutscene()", 1)[1].split(
            "void MainFrame::OnStrategicCutsceneClosed(", 1
        )[0]
        self.assertLess(play.index("while (!m_strategicCutsceneQueue.empty())"),
                        play.index("if (m_campaignCompletionPending)"))
        self.assertIn("m_campaignCompletionPending = false;", play)
        self.assertIn('"Campaign Complete"', play)
        self.assertIn("ShowMainMenuWindow();", play)
        self.assertIn("m_strategicLevel = nullptr;", play)
        self.assertIn("finished->Destroy();", play)
        self.assertLess(play.index('spellcross_dialog_ui::ShowThemedMessage('),
                        play.index("ShowMainMenuWindow();"))
        self.assertLess(play.index("if (m_campaignCompletionPending)"),
                        play.index("// Only the final clip returns to the new/current strategic frame."))

    def test_finale_suppresses_intermediate_strategic_map(self):
        mission = MAIN.split("void MainFrame::OpenStrategicAndLoadNext()", 1)[1].split(
            "// Mission failed without strategic level", 1
        )[0]
        self.assertIn("if (m_strategicLevel && !m_campaignCompletionPending)", mission)
        self.assertIn("m_mission_end_flow = false;", mission)

        marker = MAIN.split("void MainFrame::CompleteCampaignAfterCutscenes()", 1)[1].split(
            "void MainFrame::PlayNextStrategicCutscene()", 1
        )[0]
        self.assertIn("m_campaignCompletionPending = true;", marker)
        self.assertIn("CallAfter([this]()", marker)
        self.assertIn("!m_strategicCutscenePlaying && !m_strategicCutsceneScheduled", marker)


    def test_executable_finale_is_queued_after_scripted_movies(self):
        finish = MAIN.split("void MainFrame::CompleteCampaignAfterCutscenes()", 1)[1].split(
            "void MainFrame::FailCampaignAfterCutscenes()", 1)[0]
        self.assertIn("spellcross_menu_video::Victory(czech)", finish)
        self.assertIn("PlayCutsceneFromStrategic(clip);", finish)
        self.assertLess(finish.index("if (m_campaignCompletionPending)"),
                        finish.index("spellcross_menu_video::Victory(czech)"))

    def test_defeat_uses_a_separate_outro(self):
        fail = MAIN.split("void MainFrame::FailCampaignAfterCutscenes()", 1)[1].split(
            "void MainFrame::PlayNextStrategicCutscene()", 1)[0]
        self.assertIn("spellcross_menu_video::Defeat()", fail)
        self.assertIn("m_campaignDefeatPending = true;", fail)
        self.assertIn("m_mission_end_req.campaign_defeat", MAIN)
        self.assertTrue(any("m_ownedTerritories.empty() && m_main" in path.read_text(encoding="utf-8-sig") for path in strategic_sources()))


if __name__ == "__main__":
    unittest.main()
