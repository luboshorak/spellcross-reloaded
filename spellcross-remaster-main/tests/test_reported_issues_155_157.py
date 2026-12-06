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

"""Reported #155-157 regression wiring for the desktop integration branch.

Source checks supplement the stand-alone C++ battle recovery test; these do
not replace a Windows build or retail CZ/EN playthrough.
"""
from pathlib import Path
import re
import unittest
from source_scope import definition, strategic_sources

ROOT = Path(__file__).resolve().parents[1] / "source"
STRATEGY = (ROOT / "forms" / "strategic" / "level_battle.cpp").read_text(encoding="utf-8")
TACTICAL = (ROOT / "spell_units.cpp").read_text(encoding="utf-8")
AFTERMATH = (ROOT / "strategic_battle_recovery_rules.h").read_text(encoding="utf-8")


class ReportedIssues155157Tests(unittest.TestCase):
    def test_155_recovery_applies_to_both_existing_and_new_units(self):
        self.assertIn('#include "../../strategic_battle_recovery_rules.h"', STRATEGY)
        results = definition("StrategicLevelFrame::LossBlock StrategicLevelFrame::CollectAndApplyBattleResults(", strategic_sources())
        self.assertEqual(results.count("spellcross_strategy::RecoveredStrategicHealth("), 2)
        self.assertIn("survivor->wounded", results)
        self.assertIn("s->wounded", results)
        self.assertRegex(AFTERMATH, r"victory\s*\?\s*std::clamp\(wounded")

    def test_156_commander_label_cannot_resize_tree_nodes(self):
        self.assertIn("wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE",
                      definition("wxPanel* StrategicLevelFrame::BuildHierarchySlot(", strategic_sources()))
        label_method = definition("void StrategicLevelFrame::UpdateCommanderHierarchyLabel(", strategic_sources())
        self.assertNotIn('base += wxString::Format(" → %s"', label_method)
        self.assertIn("host.unit_uid = cs.assigned_unit_uid;", label_method)
        self.assertIn("cs.label->SetLabel(base);", label_method)

    def test_157_retail_marker_palette_separates_lifetime_types(self):
        marker = TACTICAL.split("// render special unit type mark", 1)[1].split(
            "// render fire count", 1
        )[0]
        self.assertRegex(marker, r"MapUnitType::MissionUnit\)\s*type_color\s*=\s*230")
        self.assertRegex(marker, r"MapUnitType::VoluntUnit\)\s*type_color\s*=\s*255")
        self.assertRegex(marker, r"MapUnitType::SpecUnit\)\s*type_color\s*=\s*253")


if __name__ == "__main__":
    unittest.main()
