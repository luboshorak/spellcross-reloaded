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

"""Source wiring regressions for the 2026-11 user-reported strategy bugs.

These checks keep native UI, mission outcome, archive-text parsing and JSON
persistence connected. They supplement, but do not replace, a Windows build
with real CS/EN game data and a reproducible tactical save.
"""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources

ROOT = Path(__file__).resolve().parents[1] / "source"
STRATEGY = (ROOT / "forms/form_level.cpp").read_text(encoding="utf-8")
RENDER = (ROOT / "forms/strategic/level_original_render.cpp").read_text(encoding="utf-8")
INPUT = (ROOT / "forms/strategic/level_original_input.cpp").read_text(encoding="utf-8")
SAVE = (ROOT / "forms/strategic/level_save.cpp").read_text(encoding="utf-8")
HEADER = (ROOT / "forms/form_level.h").read_text(encoding="utf-8")
MAP = (ROOT / "map.cpp").read_text(encoding="utf-8")
TEXT = (ROOT / "spell_texts.cpp").read_text(encoding="utf-8")
VIDEO = (ROOT / "forms/form_video_box.cpp").read_text(encoding="utf-8")


class ReportedIssuesRegression(unittest.TestCase):
    def test_150_legacy_video_opens_archive_lazily(self):
        self.assertIn(
            "FSarchive archive(path, FSarchive::Options::NO_LOAD);", VIDEO
        )
        self.assertIn("for (const auto& path : archive_candidates)", VIDEO)

    def test_151_long_mission_briefing_has_independent_scroll_state(self):
        render = RENDER.split(
            "// Territory briefing text in the original lower frame.", 1
        )[1].split("const int unitRowsY", 1)[0]
        self.assertIn("OriginalWrapText(font, briefing, 356, 4096)", render)
        self.assertIn("m_originalBriefingScroll", render)
        self.assertIn("firstLine + row", render)
        wheel = INPUT.split("void StrategicLevelFrame::OnOriginalStrategicMouseWheel(", 1)[1].split(
            "void StrategicLevelFrame::OnOriginalStrategicMouseMove(", 1
        )[0]
        self.assertIn("m_originalBriefingScroll - steps * 3", wheel)
        self.assertIn("lx >= 22 && lx < 396", wheel)
        self.assertIn("ly >= 326 && ly < 456", wheel)
        self.assertIn("int m_originalBriefingScroll = 0;", HEADER)
        self.assertIn("m_originalBriefingScroll = 0;", STRATEGY)

    def test_148_commander_battles_are_persistent_and_rank_uses_retail_thresholds(self):
        self.assertIn("int battles_fought = 0;", HEADER)
        self.assertIn('ParseJsonIntField(obj, "battles_fought", c.battles_fought)', SAVE)
        self.assertGreaterEqual(SAVE.count('<< c.battles_fought << "}";'), 2)
        battle = STRATEGY.split(
            "StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults(", 1
        )[1].split("// Mission-created allied units", 1)[0]
        self.assertIn("RemoveCommandersHostedByDeadUnits(deadStrategicUids);", battle)
        self.assertIn("deployedStrategicUids.count(slot.assigned_unit_uid)", battle)
        self.assertIn("returnedStrategicUids.count(slot.assigned_unit_uid)", battle)
        self.assertIn("countedCommanders.insert(slot.commander_uid)", battle)
        self.assertIn("spellcross_strategy::RecordReturnedStrategicUnit(", battle)
        self.assertIn("commander->battles_fought", battle)
        # Retail thresholds are cumulative. Promotions moved to a shared
        # calculator and happen after John's EndOK strategic XP is applied.
        promotion = definition("void StrategicLevelFrame::ApplyCommanderRankPromotions(",
                               strategic_sources())
        rules = (ROOT / "strategic_commander_experience_rules.h").read_text(
            encoding="utf-8"
        )
        result_handler = STRATEGY.split(
            "void StrategicLevelFrame::HandleMissionResult(", 1
        )[1].split(
            "StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults", 1
        )[0]
        self.assertIn("spellcross_strategy::CommanderRankForBattles(", promotion)
        self.assertIn("commander.battles_fought, m_player.rank, m_ranks", promotion)
        self.assertIn("record.actions_required", rules)
        self.assertIn("record.rank <= maximumNewRank", rules)
        self.assertIn("ApplyCommanderRankPromotions();", result_handler)
        self.assertIn("UpdateCommanderHierarchyLabel(slotId)", promotion)

    def test_149_damaged_wall_never_spawns_with_zero_hit_points(self):
        init = MAP.split("void MapSprite::SetL1(", 1)[1].split(
            "void MapSprite::SetL2(", 1
        )[0]
        self.assertIn("if (L1->two_stage_desctruct && L1->is_destructed)", init)
        self.assertIn("const int halfHp = (std::max)(1, max_hp / 2)", init)
        self.assertIn("hp = (std::max)(1,", init)

    def test_149_two_stage_wall_destruction_does_not_revert_damaged_sprite(self):
        wall = MAP.split("int MapSprite::UpdateDestructible()", 1)[1].split(
            "Sprite* MapSprite::GetDestructible()", 1
        )[0]
        self.assertIn("const bool wasTwoStageWall", wall)
        self.assertIn("const bool isDamagedWall", wall)
        self.assertIn("destructible_alt->two_stage_desctruct", wall)
        self.assertLess(wall.index("wasTwoStageWall"), wall.index("*tile = (*tile)->destructible_alt;"))
        self.assertIn("wasTwoStageWall || isDamagedWall", wall)
        self.assertIn("*tile = NULL;", wall)

    def test_152_retail_text_control_bytes_are_not_converted_to_glyphs(self):
        parser = TEXT.split("SpellTextRec::SpellTextRec(", 1)[1].split(
            "SpellTextChunks SpellTextRec::WordWrap(", 1
        )[0]
        self.assertIn("static_cast<unsigned char>(*pstr)", parser)
        self.assertIn("byte < 0x20", parser)
        self.assertIn("byte == 0x7F", parser)
        self.assertIn("++pstr;", parser)
        self.assertIn("char2wstringCP895", parser)


if __name__ == "__main__":
    unittest.main()
