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

"""#180: stable command/formation assignments must survive campaign chapter changes."""
from pathlib import Path
import unittest

CODE = (Path(__file__).resolve().parents[1] /
        "source/forms/form_level.cpp").read_text(encoding="utf-8")


class HierarchyTransitionRegression(unittest.TestCase):
    def test_chapter_transition_restores_uid_based_hierarchy_before_save(self):
        transition = CODE.split(
            "void StrategicLevelFrame::AdvanceToNextLevel()", 1
        )[1]
        transition = transition.split("\n    Destroy();", 1)[0]

        self.assertIn("newWin->RestoreHierarchyAssignments(CaptureHierarchyAssignments());",
                      transition)
        self.assertLess(transition.index("newWin->NormalizeStrategicUnitInstances();"),
                        transition.index("newWin->RestoreHierarchyAssignments("))
        self.assertLess(transition.index("newWin->NormalizeCommanderIdentities();"),
                        transition.index("newWin->RestoreHierarchyAssignments("))
        self.assertLess(transition.index("newWin->RestoreHierarchyAssignments("),
                        transition.index("newWin->SaveStrategicState();"))

    def test_removed_temporary_units_are_not_reintroduced(self):
        transition = CODE.split(
            "void StrategicLevelFrame::AdvanceToNextLevel()", 1
        )[1].split("\n    Destroy();", 1)[0]
        self.assertIn("if (IsTemporaryUnitIndex(i))", transition)
        self.assertLess(transition.index("if (IsTemporaryUnitIndex(i))"),
                        transition.index("newWin->RestoreHierarchyAssignments("))

        restore = CODE.split(
            "void StrategicLevelFrame::RestoreHierarchyAssignments(", 1
        )[1].split("void StrategicLevelFrame::ApplyHierarchyDrop(", 1)[0]
        self.assertIn("FindUnitIndexByUid(uid)", restore)
        self.assertIn("findCommander(rec.commander_uid)", restore)
        self.assertIn("m_hierarchySlotIndex.find(rec.slot_id)", restore)

    def test_manual_load_from_previous_chapter_preserves_hierarchy_too(self):
        load = CODE.split(
            "void StrategicLevelFrame::LoadPlayerStateFromPreviousLevel()", 1
        )[1].split("void StrategicLevelFrame::SaveStrategicState()", 1)[0]
        self.assertIn("RestoreHierarchyAssignments(loadedHierarchy);", load)
        self.assertLess(load.index("RestoreHierarchyAssignments(loadedHierarchy);"),
                        load.index("SaveStrategicState();"))


if __name__ == "__main__":
    unittest.main()
