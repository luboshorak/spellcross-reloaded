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

"""The three presentation modes must share exactly one logical tile commit."""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources, main_sources

ROOT = Path(__file__).resolve().parents[1]
def read(path):
    return (ROOT / path).read_text(encoding="utf-8")

class MovementPresentation(unittest.TestCase):
    def test_move_commit_after_interpolation(self):
        code = definition("int SpellMap::Tick()").split("// Fast-forward only hidden enemies.", 1)[1]
        code = code.split("// === UNIT ATTACK ===", 1)[0]
        self.assertIn("Current(unit->is_enemy)", code)
        self.assertIn("destination_visible", code)
        self.assertIn("ConvXY(next_pos.pos.x, next_pos.pos.y)", code)
        self.assertIn("ConvXY(next.x, next.y)", read("source/map.cpp"))
        self.assertLess(code.index("movement_tile_is_free(unit, next_pos.pos)"),
                        code.index("movement::Advance"))
        self.assertLess(code.index("movement::Advance"), code.index("++unit->move_step"))
        self.assertEqual(code.count("unit->action_points -= (next_pos.g_cost - ap_prev);"), 1)
        self.assertEqual(code.count("unit->coor = next_pos.pos;"), 1)
        self.assertLess(code.index("unit->coor = next_pos.pos;"), code.index("CheckReactionFire(unit, this_pos)"))
        self.assertIn("unit->move_presentation_phase = 0;", code)
        self.assertIn("contact_interrupt ||", code)

    def test_persistent_preferences_in_native_options(self):
        init = definition("bool MyApp::OnInit()", main_sources())
        exit = definition("int MyApp::OnExit()", main_sources())
        main = read("source/main.cpp")
        for key in ("movement_alliance", "movement_other_side"):
            self.assertIn(f'ini.GetLongValue("STATE", "{key}", 2)', init)
            self.assertIn(f'ini.SetLongValue("STATE", "{key}",', exit)
        for path in (*main_sources(), ROOT / "source/forms/form_mmenu.cpp", *strategic_sources()):
            with self.subTest(path=path.name):
                self.assertNotIn("spellcross_movement_ui::AddMenu(", path.read_text(encoding="utf-8-sig"))
        panel = read("source/forms/form_map_options.cpp")
        self.assertIn("OptionAt(event.GetX(), event.GetY())", panel)
        self.assertIn("Set(hit.enemy, hit.mode)", panel)
        self.assertIn("Current(enemy) == FromConfig(row)", panel)
        self.assertIn("MISSION OBJECTIVES", panel)
        self.assertTrue(any("new FormMapOptions(canvas,ID_MAP_OPT_WIN,spell_map)" in path.read_text(encoding="utf-8-sig") for path in main_sources()))
        click = panel.split("void FormMapOptions::OnWinClick", 1)[1].split("void FormMapOptions::OnWinMouseMove", 1)[0]
        self.assertLess(click.index("Set(hit.enemy, hit.mode)"), click.index("form->Close()"))
        for file in ("locales/en.lang", "locales/cs.lang"):
            for key in ("movement.title", "movement.alliance", "movement.other_side", "movement.normal", "movement.fast", "movement.jump"):
                self.assertEqual(read(file).count(key + "="), 1)

if __name__ == "__main__":
    unittest.main()
