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

"""Regression tests for Divac1 #120 (UDES) and #122 (convoy goals).

Keep tests self-contained: the CI build does not ship the proprietary DOS
COMMON.FS/terrain archives. Their source semantics were verified separately.
"""
from pathlib import Path
import re
import unittest
from source_scope import definition, strategic_sources

ROOT = Path(__file__).resolve().parents[1]
STRATEGY = (ROOT / "source/forms/form_level.cpp").read_text(encoding="utf-8")
MAP = (ROOT / "source/map.cpp").read_text(encoding="utf-8")
RENDER = (ROOT / "source/tactical/map_render.cpp").read_text(encoding="utf-8")
RULES = (ROOT / "source/strategic_buy_variant_rules.h").read_text(encoding="utf-8")

class DivacBuyAndGoalRegressions(unittest.TestCase):
    def test_all_tactical_transformations_excluded_from_buy_rule(self):
        self.assertRegex(RULES, r"unitId\s*<\s*37")
        self.assertRegex(RULES, r"unitId\s*>\s*86")
        self.assertRegex(RULES, r"unitId\s*!=\s*8")
        self.assertRegex(RULES, r"unitId\s*!=\s*35")
        # The extra Destructor 73 and enemy Magotar 48 are excluded by
        # the original Alliance type boundary, not by deleting game data.

    def test_rearming_must_not_offer_tactical_only_forms(self):
        rearm = definition("std::vector<int> StrategicLevelFrame::GetAvailableUnitTypesForUpgrade(", strategic_sources())
        self.assertIn("IsStrategicPurchasableUnitType(i)", rearm)
        can_upgrade = definition("bool StrategicLevelFrame::CanUpgradeUnitTo(", strategic_sources())
        self.assertIn("IsStrategicPurchasableUnitType(toUnitId)", can_upgrade)

    def test_native_and_legacy_buy_list_and_purchase_guards(self):
        self.assertGreaterEqual(
            sum(path.read_text(encoding="utf-8-sig").count("spellcross_strategy::IsStrategicPurchasableUnitType(")
                for path in strategic_sources()), 4)
        for start, end in [
            ("BuildOriginalBuyRows()", "EnsureUpgradeDefsLoaded()"),
            ("RefreshBuyShopList()", "RefreshBuyInfo("),
        ]:
            # Only require both rendering paths to consult the shared rule.
            body = STRATEGY.split("void StrategicLevelFrame::" + start, 1)[-1]
            if body == STRATEGY:
                body = STRATEGY.split("std::vector<StrategicLevelFrame::OriginalBuyRow> StrategicLevelFrame::" + start, 1)[-1]
            self.assertIn("IsStrategicPurchasableUnitType", body[:7000])
    

    def test_radar_1r_and_2r_are_distinct_models_not_toggle_forms(self):
        import json
        all_units = json.loads((ROOT / "data/units.json").read_text(encoding="utf-8"))
        radar1, radar2 = all_units[30], all_units[31]
        self.assertEqual((radar1["name"], radar2["name"]), ("Radar 1R", "Radar 2R"))
        self.assertEqual((radar1["special_act_id"], radar2["special_act_id"]), (1, 1))
        self.assertEqual((radar1["special_act_params"][-1], radar2["special_act_params"][-1]), (11, 14))
        self.assertNotEqual(radar1["buy_id"], radar2["buy_id"])
        self.assertIn("30, 31", (ROOT / "tests/test_strategic_buy_variant_rules.cpp").read_text(encoding="utf-8"))
        self.assertIn("unitId < 37", RULES)

    def test_target_sprite_falls_back_to_original_ciel_art(self):
        self.assertEqual(MAP.count('target_sprite = terrain->GetSprite("TARGET");'), 2)
        self.assertEqual(MAP.count("target_sprite = escape_sprite;"), 2)
    
    def test_goal_markers_ignore_fog_but_start_does_not(self):
        special = RENDER.split("// --- Render special tiles - START/ESCAPE/TARGET---", 1)[1]
        special = special.split("// --- Render selection tiles", 1)[0]
        self.assertIn("sid == 0 && unit_view->view[mxy] == 0", special)
        self.assertIn("sid != 0", special)
        self.assertIn("fil = default_filter", special)
        self.assertNotIn("if (use_view_mask && unit_view->view[mxy] == 0)", special)

if __name__ == "__main__":
    unittest.main()
