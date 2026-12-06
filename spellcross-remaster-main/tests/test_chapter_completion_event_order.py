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

"""Guard chapter-final mission and chapter-intro ordering in the strategic UI.

The source-level assertions cover integration order; native GUI/video playback
still requires manual validation in the Windows build.
"""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
STRATEGY = (ROOT / "source/forms/form_level.cpp").read_text(encoding="utf-8")
MAIN = (ROOT / "source/main.cpp").read_text(encoding="utf-8")


class ChapterCompletionEventOrderTest(unittest.TestCase):
    def test_final_victory_transitions_before_old_chapter_end_ok_events(self):
        result = STRATEGY.split(
            "void StrategicLevelFrame::HandleMissionResult(", 1
        )[1].split(
            "StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults(", 1
        )[0]
        self.assertLess(result.index("if (isLevelComplete)"),
                        result.index("ActivateMissionEvent(mission->end_ok_event)"))
        self.assertLess(result.index("AdvanceToNextLevel();"),
                        result.index("ActivateMissionEvent(mission->end_ok_event)"))
        self.assertIn("if (!hasSuccessor && !wasCounterAttack)", result)
        self.assertIn("m_level.end_territory > 0", result)
        self.assertIn("ConquestTerritory(territory_id);", result)

    def test_normal_mission_outcomes_still_trigger_events(self):
        result = STRATEGY.split(
            "void StrategicLevelFrame::HandleMissionResult(", 1
        )[1].split(
            "StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults(", 1
        )[0]
        self.assertIn("ActivateMissionEvent(mission->end_ok_event);", result)
        self.assertIn("ActivateMissionEvent(mission->end_bad_event);", result)
        self.assertGreaterEqual(result.count("ProcessLevelEvents();"), 2)

    def test_next_chapter_intro_events_are_after_complete_cutscene_queue(self):
        transition = STRATEGY.split(
            "void StrategicLevelFrame::AdvanceToNextLevel()", 1
        )[1]
        self.assertIn("newWin->m_deferredChapterIntroEvents = newWin->m_gameModeEnabled", transition)
        self.assertNotIn("newWin->ProcessLevelEvents();", transition)
        self.assertIn("newWin->RunDeferredChapterIntroEvents();", transition)
        self.assertIn("!m_main->HasPendingStrategicCutscenes()", transition)
        run_intro = STRATEGY.split(
            "void StrategicLevelFrame::RunDeferredChapterIntroEvents()", 1
        )[1].split("void StrategicLevelFrame::AdvanceToNextLevel()", 1)[0]
        self.assertLess(run_intro.index("m_deferredChapterIntroEvents = false"),
                        run_intro.index("ProcessLevelEvents();"))
        self.assertIn("SaveStrategicState();", run_intro)
        play_next = MAIN.split("void MainFrame::PlayNextStrategicCutscene()", 1)[1].split(
            "void MainFrame::OnStrategicCutsceneClosed(", 1
        )[0]
        self.assertLess(play_next.index("while (!m_strategicCutsceneQueue.empty())"),
                        play_next.index("m_strategicLevel->RunDeferredChapterIntroEvents();"))


if __name__ == "__main__":
    unittest.main()
