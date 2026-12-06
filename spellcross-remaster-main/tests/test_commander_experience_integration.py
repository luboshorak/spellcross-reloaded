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

"""Guard the C++ wiring for original officer experience and promotion rules.

The pure C++ test verifies the calculation; these assertions ensure the
production strategic lifecycle continues to call those tested helpers.
"""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources


SOURCE = (Path(__file__).resolve().parents[1] / "source" / "forms" / "form_level.cpp").read_text(encoding="utf-8")
SAVE = (Path(__file__).resolve().parents[1] / "source" / "forms" / "strategic" / "level_save.cpp").read_text(encoding="utf-8")


class CommanderExperienceIntegrationTests(unittest.TestCase):
    def test_new_officer_starts_with_first_lieutenant_battles(self):
        self.assertIn(
            "rec.battles_fought = spellcross_strategy::InitialCommanderBattles(rec.rank, m_ranks);",
            definition("void StrategicLevelFrame::MaybeGenerateCommanderOffer()", strategic_sources()),
        )

    def test_original_import_reads_fight_counter(self):
        self.assertIn(
            "commander.battles_fought = spellcross_strategy::ReadOriginalCommanderBattles(raw, off);",
            SAVE,
        )

    def test_count_only_once_per_surviving_deployed_commander(self):
        collector = SOURCE.split(
            "StrategicLevelFrame::CollectAndApplyBattleResults(bool success)", 1
        )[1]
        self.assertIn("deployedStrategicUids.count(slot.assigned_unit_uid) == 0", collector)
        self.assertIn("returnedStrategicUids.count(slot.assigned_unit_uid) == 0", collector)
        self.assertIn("!countedCommanders.insert(slot.commander_uid).second", collector)
        self.assertEqual(collector.count("commander->battles_fought = std::min("), 1)
        self.assertIn("spellcross_strategy::RecordReturnedStrategicUnit(", collector)
        self.assertLess(
            collector.index("matchedSurvivors.insert(survivor);"),
            collector.index("RemoveCommandersHostedByDeadUnits(deadStrategicUids);"),
        )

    def test_legacy_counter_minimum_migrates_safely_on_load(self):
        self.assertIn("spellcross_strategy::RestoreMinimumCommanderBattles(", SAVE)
        load = SAVE.split("m_playerCommanders = std::move(playerCmds);", 1)[1]
        self.assertLess(
            load.index("RestoreMinimumCommanderBattles("),
            load.index("RestoreHierarchyAssignments(loadedHierarchy);"),
        )

    def test_promotion_uses_original_threshold_and_player_rank(self):
        rank_fn = definition("void StrategicLevelFrame::ApplyCommanderRankPromotions(",
                             strategic_sources())
        self.assertIn("spellcross_strategy::CommanderRankForBattles(", rank_fn)
        self.assertIn("commander.battles_fought, m_player.rank, m_ranks", rank_fn)

    def test_promotion_after_player_reward_even_at_chapter_end(self):
        result_handler = SOURCE.split(
            "void StrategicLevelFrame::HandleMissionResult(", 1
        )[1].split(
            "StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults", 1
        )[0]
        success = result_handler.index("RecomputePlayerRank();")
        promotion = result_handler.index("ApplyCommanderRankPromotions();")
        chapter_end = result_handler.index("if (isLevelComplete)")
        self.assertLess(success, promotion)
        self.assertLess(promotion, chapter_end)
        self.assertGreaterEqual(result_handler.count("ApplyCommanderRankPromotions();"), 2)

    def test_json_roundtrip_preserves_counter(self):
        self.assertIn('ParseJsonIntField(obj, "battles_fought", c.battles_fought)', SAVE)
        self.assertIn('<< ", \\"battles_fought\\": " << c.battles_fought', SAVE)


if __name__ == "__main__":
    unittest.main()
