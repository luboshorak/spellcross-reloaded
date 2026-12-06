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

"""Static integration guard for the opt-in Enhanced defensive fire mode."""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources, main_sources

ROOT = Path(__file__).resolve().parents[1]
def source(relative):
    return (ROOT / relative).read_text(encoding="utf-8")

class TestEnhancedReactionFireWiring(unittest.TestCase):
    def test_original_retains_retail_contact_rule(self):
        block = definition("void SpellMap::CheckReactionFire(")
        self.assertIn("spellcross_tactical::EntersSideSight(seen_now, seen_before)", block)
        self.assertIn("const bool enhanced = reaction_fire_mode ==", block)
        self.assertIn("if (enhanced ? !seen_now :", block)
        self.assertIn("enhanced_reaction_attempts.Has(moving_unit->id, shooter->id)", block)
        self.assertIn("enhanced_reaction_attempts.Mark(moving_unit->id, shooter->id)", block)
        self.assertLess(block.index("enhanced_reaction_attempts.Mark"),
                        block.index("const int defender_roll"))
        self.assertLess(block.index("shooter->attack_map[target_mxy]"),
                        block.index("enhanced_reaction_attempts.Mark"))
        self.assertNotIn("type_id == 29", block)  # never hard-code Hummer exclusions

    def test_phase_boundaries_reset_attempts(self):
        for name in ("StartEnemyTurn", "EndEnemyTurn", "Close"):
            with self.subTest(name=name):
                block = definition("void SpellMap::" + name + "(").split("(", 1)[1][:850]
                self.assertIn("enhanced_reaction_attempts.Clear()", block)

    def test_enhanced_is_default_and_preference_is_persisted(self):
        code = source("source/main.cpp")
        init = definition("bool MyApp::OnInit()", main_sources())
        exit = definition("int MyApp::OnExit()", main_sources())
        self.assertIn('ini.GetLongValue("STATE", "reaction_fire_mode", 1)', init)
        self.assertIn('ini.SetLongValue("STATE", "reaction_fire_mode",', exit)
        # A saved value of 0 is still an explicit Original selection.
        self.assertIn('ini.GetLongValue("STATE", "reaction_fire_mode", 1) == 1 ?', init)
        self.assertIn('spellcross_tactical::ReactionFireMode::Original);', init)
        header = source("source/map.h")
        self.assertIn('spellcross_tactical::ReactionFireMode reaction_fire_mode =\n'
                      '            spellcross_tactical::ReactionFireMode::Enhanced;',
                      header)
        self.assertIn("OnOptionsReactionFire", code)
        for menu in (source("source/forms/form_mmenu.cpp"), definition("void StrategicLevelFrame::BuildMenu()", strategic_sources())):
            self.assertIn("menu.reaction_enhanced", menu)
            self.assertIn("menu.reaction_original", menu)

    def test_locale_entries(self):
        for file in ("locales/en.lang", "locales/cs.lang"):
            with self.subTest(file=file):
                locale = source(file)
                self.assertEqual(locale.count("menu.reaction_fire="), 1)
                self.assertEqual(locale.count("menu.reaction_original="), 1)
                self.assertEqual(locale.count("menu.reaction_enhanced="), 1)

if __name__ == "__main__":
    unittest.main()
