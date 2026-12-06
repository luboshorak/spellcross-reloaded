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

"""Regression checks for source guard lookup, not gameplay."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from source_scope import definition, tactical_sources, strategic_sources, main_sources


class SourceScopeTests(unittest.TestCase):
    def test_registered_source_and_precise_definition(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "tactical").mkdir()
            (root / "map.cpp").write_text("void Other()\n{\n    other();\n}\n", encoding="utf-8")
            moved = root / "tactical/map_combat.cpp"
            moved.write_text("void SpellMap::Fire()\n{\n    fire();\n}\nvoid Other()\n{\n    unrelated();\n}\n", encoding="utf-8")
            (root / "tactical/map_unregistered.cpp").write_text(moved.read_text(), encoding="utf-8")
            (root / "spellcross_map_editor.vcxproj").write_text(
                '<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">'
                '<ItemGroup><ClCompile Include="map.cpp"/><ClCompile Include="tactical\\map_combat.cpp"/>'
                '</ItemGroup></Project>', encoding="utf-8")
            paths = tactical_sources(root)
            self.assertEqual(len(paths), 2)
            result = definition("void SpellMap::Fire(", paths)
            self.assertIn("fire();", result)
            self.assertNotIn("unrelated();", result)
            with self.assertRaises(AssertionError):
                definition("void SpellMap::Missing(", paths)
            with self.assertRaises(AssertionError):
                definition("void Other(", paths)
            with self.assertRaises(AssertionError):
                definition("void SpellMap::Fire(", [moved, moved])

    def test_strategic_negative_guard_detects_moved_forbidden_call(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "forms/strategic").mkdir(parents=True)
            core = root / "forms/form_level.cpp"
            core.write_text("void StrategicLevelFrame::Other()\n{\n}\n", encoding="utf-8")
            moved = root / "forms/strategic/level_future.cpp"
            moved.write_text(
                "void StrategicLevelFrame::Restore()\n{\n    forbidden();\n}\n",
                encoding="utf-8",
            )
            (root / "spellcross_map_editor.vcxproj").write_text(
                '<Project><ItemGroup><ClCompile Include="forms/form_level.cpp"/>'
                '<ClCompile Include="forms/strategic/level_future.cpp"/>'
                '</ItemGroup></Project>', encoding="utf-8")
            self.assertNotIn("forbidden();", core.read_text(encoding="utf-8"))
            paths = strategic_sources(root)
            self.assertEqual(set(paths), {core, moved})
            # Demonstrate the false-green legacy check and the failing new
            # guard when the forbidden call is relocated to a future module.
            with self.assertRaises(AssertionError):
                for path in paths:
                    self.assertNotIn("forbidden();", path.read_text(encoding="utf-8"))
            with self.assertRaises(AssertionError):
                self.assertNotIn("forbidden();",
                                 definition("void StrategicLevelFrame::Restore()", paths))
            moved.write_text("void StrategicLevelFrame::Restore()\n{\n}\n", encoding="utf-8")
            for path in paths:
                self.assertNotIn("forbidden();", path.read_text(encoding="utf-8"))

    def test_nested_unindented_block_and_literal_braces(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "map.cpp"
            path.write_text(
                'void SpellMap::Load()\n{\nif (ready)\n{\n'
                '    log("}"); /* } */\n}\n'
                '    auto text = R"tag({ })tag";\n'
                '    finish();\n}\nvoid Other()\n{\n}\n',
                encoding="utf-8",
            )
            result = definition("void SpellMap::Load()", [path])
            self.assertIn("finish();", result)
            self.assertNotIn("void Other()", result)

    def test_real_reaction_definition(self):
        result = definition("void SpellMap::CheckReactionFire(")
        self.assertIn("reaction_fire_queue.push_back", result)
        self.assertNotIn("bool SpellMap::ProcessReactionFire(", result)


    def test_extracted_definitions_are_unique_and_registered(self):
        for signature in ("void SpellMap::SetActiveGroup(",
                          "bool SpellMap::StartNextGroupMove(",
                          "void SpellMap::MoveRange::Worker()",
                          "void SpellMap::ViewRange::Worker()",
                          "void SpellMap::CheckReactionFire(",
                          "bool SpellMap::ProcessReactionFire(",
                          "vector<AStarNode> SpellMap::MoveRange::FindPathInternal(",
                          "void SpellMap::RecordMissionLoss(",
                          "SpellMap::MissionLossStats SpellMap::GetMissionLossStats("):
            with self.subTest(signature=signature):
                self.assertIn(signature, definition(signature))
        for signature in ("void MainFrame::StartTacticalGame()",
                          "void MainFrame::FinishDeployment()",
                          "void MainFrame::DrawTacticalInfoPanel(",
                          "void MainFrame::DrawQuickUnitPanel("):
            with self.subTest(signature=signature):
                self.assertIn(signature, definition(signature, main_sources()))
        for signature in ("bool StrategicLevelFrame::LoadOriginalBigMapSaveFromPath(",
                          "bool StrategicLevelFrame::PeekOriginalBigMapLevel(",
                          "void StrategicLevelFrame::BuildStatsPage(",
                          "void StrategicLevelFrame::LoadRanksTable(",
                          "void StrategicLevelFrame::ApplyResourceTickEndTurn(",
                          "void StrategicLevelFrame::EnsureResearchLoaded(",
                          "void StrategicLevelFrame::RestoreHierarchyAssignments(",
                          "void StrategicLevelFrame::BuildHierarchyPage(",
                          "void StrategicLevelFrame::ApplyResearchTickEndTurn(",
                          "void StrategicLevelFrame::ApplyCommanderRankPromotions(",
                          "void StrategicLevelFrame::SaveMissionStats("):
            with self.subTest(signature=signature):
                self.assertIn(signature, definition(signature, strategic_sources()))


if __name__ == "__main__":
    unittest.main()
