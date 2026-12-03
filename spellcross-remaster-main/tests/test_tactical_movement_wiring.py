"""The three presentation modes must share exactly one logical tile commit."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
def read(path):
    return (ROOT / path).read_text(encoding="utf-8")

class MovementPresentation(unittest.TestCase):
    def test_move_commit_after_interpolation(self):
        code = read("source/map.cpp").split("// Fast-forward only hidden enemies.", 1)[1]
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
        main = read("source/main.cpp")
        for key in ("movement_alliance", "movement_other_side"):
            self.assertIn(f'ini.GetLongValue("STATE", "{key}", 2)', main)
            self.assertIn(f'ini.SetLongValue("STATE", "{key}",', main)
        for file in ("source/main.cpp", "source/forms/form_mmenu.cpp", "source/forms/form_level.cpp"):
            self.assertNotIn("spellcross_movement_ui::AddMenu(", read(file))
        panel = read("source/forms/form_map_options.cpp")
        self.assertIn("OptionAt(event.GetX(), event.GetY())", panel)
        self.assertIn("Set(hit.enemy, hit.mode)", panel)
        self.assertIn("Current(enemy) == FromConfig(row)", panel)
        self.assertIn("MISSION OBJECTIVES", panel)
        self.assertIn("new FormMapOptions(canvas,ID_MAP_OPT_WIN,spell_map)", main)
        click = panel.split("void FormMapOptions::OnWinClick", 1)[1].split("void FormMapOptions::OnWinMouseMove", 1)[0]
        self.assertLess(click.index("Set(hit.enemy, hit.mode)"), click.index("form->Close()"))
        for file in ("locales/en.lang", "locales/cs.lang"):
            for key in ("movement.title", "movement.alliance", "movement.other_side", "movement.normal", "movement.fast", "movement.jump"):
                self.assertEqual(read(file).count(key + "="), 1)

if __name__ == "__main__":
    unittest.main()
