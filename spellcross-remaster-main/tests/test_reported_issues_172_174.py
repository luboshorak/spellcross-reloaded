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

"""Regression wiring for original issues #172-174 (no wx runtime required)."""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources

ROOT = Path(__file__).resolve().parents[1] / "source"
LEVEL = (ROOT / "level.cpp").read_text(encoding="utf-8")
STRATEGY = (ROOT / "forms/form_level.cpp").read_text(encoding="utf-8")
CAMPAIGN = (ROOT / "forms/strategic/level_campaign.cpp").read_text(encoding="utf-8")
BATTLE = (ROOT / "forms/strategic/level_battle.cpp").read_text(encoding="utf-8")
TACTICAL = (ROOT / "map.cpp").read_text(encoding="utf-8")
INFO = (ROOT / "forms/tactical_unit_info.h").read_text(encoding="utf-8")


class OriginalIssues172174(unittest.TestCase):
    def test_retail_wait_for_research_is_parsed(self):
        self.assertIn('keyword_equal(cmd, "WaitForResearch")', LEVEL)
        self.assertIn("curEvent.wait_for_research.push_back(v)", LEVEL)

    def test_special_flags_survive_save_load_and_unlock_keys(self):
        research = definition("bool StrategicLevelFrame::IsResearchUnlocked(", strategic_sources())
        self.assertIn("EffectiveResearchFlags(", research)
        self.assertIn("m_triggeredLevelEvents", research)
        self.assertIn("AnyResearchPrerequisiteUnlocked(", research)
        self.assertIn("AllResearchCompleted(", CAMPAIGN)
        self.assertIn("ProcessLevelEvents();\n        CheckTimeouts();", CAMPAIGN)

    def test_174_final_map_is_gated_both_in_ui_and_launch(self):
        gate = "FinalTerritoryResearchGateSatisfied("
        self.assertGreaterEqual(STRATEGY.count(gate) + CAMPAIGN.count(gate) + BATTLE.count(gate), 2)
        section = definition("bool StrategicLevelFrame::CanLaunchTerritoryBattle(", strategic_sources())
        self.assertLess(section.index(gate), section.index("if (!owned)"))
        self.assertIn("Toto území zatím není přístupné.", STRATEGY)

    def test_174_scripted_noncombat_sector_cannot_launch_or_be_attacked(self):
        # LEVEL_09 retail marks territory 4 with SetSpecialTerritory(4).
        # The event after both keys awards it without running M09_04A.DEF.
        self.assertIn('keyword_equal(cmd, "SetSpecialTerritory")', LEVEL)
        self.assertIn("t.is_special = std::find(specialTerritoryIds.begin()", LEVEL)
        section = definition("bool StrategicLevelFrame::CanLaunchTerritoryBattle(", strategic_sources())
        self.assertLess(section.index("if (territory->is_special)"),
                        section.index("if (!owned)"))
        # Cover native button, wxWidgets launch path and both enemy-AI attack
        # producers; script-granted sector must not have a normal combat map.
        self.assertIn("!CanLaunchTerritoryBattle(m_selectedTerritory)", BATTLE)
        self.assertIn("if (territory == m_level.territories.end() || territory->is_special)", CAMPAIGN)
        self.assertIn("return t.id == id && !t.is_special;", CAMPAIGN)
        self.assertIn("ca.completed = true;", CAMPAIGN)

    def test_172_stat_formula_consistent_in_strategic_and_tactical(self):
        self.assertIn("FormationBonusForLevel(meta.formation_level)",
                      definition("StrategicLevelFrame::HierarchyBattleMeta StrategicLevelFrame::GetHierarchyBattleMeta(", strategic_sources()))
        self.assertIn("FormationBonusForLevel(level)", TACTICAL)
        self.assertIn("unit->formation_attack_bonus", INFO)
        self.assertIn("Bonus formace:", INFO)


if __name__ == "__main__":
    unittest.main()
