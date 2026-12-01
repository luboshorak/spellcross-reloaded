"""Wiring checks for independent tile sight and retained tactical contacts."""
from pathlib import Path
import unittest

SOURCE = Path(__file__).resolve().parents[1] / "source"
MAP = (SOURCE / "map.cpp").read_text(encoding="utf-8")
MAIN = (SOURCE / "main.cpp").read_text(encoding="utf-8")


class OriginalContactWiring(unittest.TestCase):
    def test_move_charges_actual_step_and_stops_after_reaction(self):
        step = MAP.split("unit->action_points -= (next_pos.g_cost - ap_prev);", 1)[1]
        step = step.split("++steps_this_tick;", 1)[0]
        self.assertIn("const bool movement_finished = contact_interrupt ||", step)
        self.assertLess(step.index("CheckReactionFire(unit, this_pos)"),
                        step.index("if (movement_finished)"))
        finish = step.split("if (movement_finished)", 1)[1]
        self.assertIn("unit->move_nodes.clear()", finish)
        self.assertIn("StopGroupMoveCommand(false)", finish)
        self.assertLess(finish.index("unit->PlayStop()"), finish.index("unit->PlayContact()"))

    def test_contact_not_historical_discovery(self):
        self.assertNotIn("HideEnemiesOutsidePlayerView", MAP)
        self.assertIn("IsNewEnemyContact(previous_contact)", MAP)
        self.assertIn("observe_tile(ref_mxy)", MAP)
        self.assertEqual(MAP.count("observe_tile(next_mxy)"), 2)
        self.assertIn("observe_tile(hnext_mxy)", MAP)
        self.assertEqual(MAP.count("ReconcileEnemyContactsAtPhaseBoundary(this, unit_view)"), 2)

    def test_save_compatibility_and_shot_reveal(self):
        self.assertIn("scsave::write(os, (uint8_t)u->was_seen)", MAP)
        self.assertIn("scsave::write(os, (int32_t)u->is_visible)", MAP)
        self.assertNotIn("scsave::write(os, (int32_t)u->attack_contact_restore)", MAP)
        self.assertIn("attacker->attack_contact_restore = attacker->is_visible", MAP)
        self.assertIn("FinishTemporaryEnemyReveal(this, unit_view, attacker)", MAP)

    def test_hover_contact_on_explored_terrain(self):
        self.assertIn("view->view[tileIndex] >= 1;", MAIN)
        self.assertIn("hovered->is_enemy && hovered->is_visible != 2", MAIN)
        picker = MAP.split("MapUnit* SpellMap::GetCursorUnit(", 1)[1]
        picker = picker.split("MapUnit* SpellMap::GetGroupCursorUnit(", 1)[0]
        self.assertIn("!show_map_cheat && unit->is_visible < 2", picker)


if __name__ == "__main__":
    unittest.main()
