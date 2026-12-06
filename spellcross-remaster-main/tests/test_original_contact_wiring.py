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

"""Wiring checks for independent tile sight and retained tactical contacts."""
from pathlib import Path
import unittest
from source_scope import definition, tactical_sources, main_sources

SOURCE = Path(__file__).resolve().parents[1] / "source"
MAP = (SOURCE / "map.cpp").read_text(encoding="utf-8")
TURN = (SOURCE / "tactical/map_ai_turn.cpp").read_text(encoding="utf-8")
SAVE = (SOURCE / "tactical/map_save.cpp").read_text(encoding="utf-8")
MAIN = (SOURCE / "main.cpp").read_text(encoding="utf-8")


class OriginalContactWiring(unittest.TestCase):
    def test_move_charges_actual_step_and_stops_after_reaction(self):
        step = definition("int SpellMap::Tick()").split("unit->action_points -= (next_pos.g_cost - ap_prev);", 1)[1]
        step = step.split("++steps_this_tick;", 1)[0]
        self.assertIn("const bool movement_finished = contact_interrupt ||", step)
        self.assertLess(step.index("CheckReactionFire(unit, this_pos)"),
                        step.index("if (movement_finished)"))
        finish = step.split("if (movement_finished)", 1)[1]
        self.assertIn("unit->move_nodes.clear()", finish)
        self.assertIn("StopGroupMoveCommand(false)", finish)
        self.assertLess(finish.index("unit->PlayStop()"), finish.index("unit->PlayContact()"))

    def test_contact_not_historical_discovery(self):
        for source in tactical_sources():
            self.assertNotIn("HideEnemiesOutsidePlayerView", source.read_text(encoding="utf-8-sig"))
        worker = definition("void SpellMap::ViewRange::Worker()")
        self.assertIn("IsNewEnemyContact(previous_contact)", worker)
        self.assertIn("observe_tile(ref_mxy)", worker)
        self.assertEqual(worker.count("observe_tile(next_mxy)"), 2)
        self.assertIn("observe_tile(hnext_mxy)", worker)
        self.assertEqual(TURN.count("ReconcileEnemyContactsAtPhaseBoundary(this, unit_view)"), 2)

    def test_save_compatibility_and_shot_reveal(self):
        self.assertIn("scsave::write(os, (uint8_t)u->was_seen)", SAVE)
        self.assertIn("scsave::write(os, (int32_t)u->is_visible)", SAVE)
        self.assertNotIn("scsave::write(os, (int32_t)u->attack_contact_restore)", SAVE)
        self.assertIn("attacker->attack_contact_restore = attacker->is_visible", definition("bool SpellMap::StartAttack_NoHUD("))
        self.assertIn("FinishTemporaryEnemyReveal(this, unit_view, attacker)", definition("void SpellMap::AbortAttackOnMissingTarget("))

    def test_hover_contact_on_explored_terrain(self):
        panel = definition("void MainFrame::DrawTacticalInfoPanel(", main_sources())
        self.assertIn("view->view[tileIndex] >= 1;", panel)
        self.assertIn("hovered->is_enemy && hovered->is_visible != 2", panel)
        picker = MAP.split("MapUnit* SpellMap::GetCursorUnit(", 1)[1]
        picker = picker.split("MapUnit* SpellMap::GetGroupCursorUnit(", 1)[0]
        self.assertIn("!show_map_cheat && unit->is_visible < 2", picker)


if __name__ == "__main__":
    unittest.main()
