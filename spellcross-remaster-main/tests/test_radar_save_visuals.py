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

"""Regression: a deployed tactical radar must stay visibly deployed after load.

The binary tactical save stores radar_up, but not FSU_resource pointers. This
test guards the deserializer-to-renderer wiring used by both Czech and English
radars (unit types 30 and 31) without requiring proprietary game assets.
"""
from pathlib import Path
import unittest
from source_scope import definition


SOURCE_ROOT = Path(__file__).resolve().parents[1] / "source"
MAP = (SOURCE_ROOT / "map.cpp").read_text(encoding="utf-8")
SAVE = (SOURCE_ROOT / "tactical/map_save.cpp").read_text(encoding="utf-8")
HUD = (SOURCE_ROOT / "tactical/map_hud.cpp").read_text(encoding="utf-8")
UNITS = (SOURCE_ROOT / "spell_units.cpp").read_text(encoding="utf-8")


class RadarSaveVisualRegressionTests(unittest.TestCase):
    def test_disk_save_still_persists_radar_state_and_frame(self):
        write = SAVE.split("static void scsave_write_unit(", 1)[1].split(
            "static bool scsave_read_unit(", 1
        )[0]
        self.assertIn("scsave::write(os, (uint8_t)u->radar_up);", write)
        self.assertIn("scsave::write(os, (int32_t)u->frame);", write)

    def test_load_reattaches_deployed_radar_sprite_without_cost(self):
        read = SAVE.split("static bool scsave_read_unit(", 1)[1].split(
            "bool SpellMap::CanSavePausedBattle()", 1
        )[0]
        self.assertIn("u->radar_up = radar_up;", read)
        self.assertIn("u->frame = frame;", read)
        restore = read.split("// The save stores the deployed radar flag", 1)[1].split(
            "u->spec_type = ", 1
        )[0]
        self.assertIn("u->radar_up && u->unit && u->unit->isActionToggleRadar()", restore)
        self.assertIn("u->unit->gr_action && u->unit->gr_action->anim.frames > 0", restore)
        self.assertIn("u->in_animation = u->unit->gr_action;", restore)
        self.assertIn("u->frame = u->frame_stop - 1;", restore)
        self.assertIn("(std::min)(u->unit->action_fsu_frames, u->in_animation->anim.frames)", restore)
        self.assertNotIn("action_points -=", restore)
        self.assertNotIn("PlayAction()", restore)

    def test_live_radar_and_renderer_use_same_action_sprite(self):
        toggle = HUD.split("void SpellMap::OnHUDradarToggle()", 1)[1].split(
            "// aircraft land/takeoff HUD button pressed", 1
        )[0]
        self.assertIn("unit->in_animation = unit->unit->gr_action;", toggle)
        self.assertIn("unit->action_state = MapUnit::ACTION_STATE::RADAR_UP;", toggle)
        render = UNITS.split("int MapUnit::Render(Terrain* data,", 1)[1].split(
            "// render unit preview for map units list", 1
        )[0]
        self.assertIn("if(!in_animation)", render)
        self.assertIn("loc_frame = -1;", render)
        self.assertIn("loc_frame, in_animation, altitude", render)

    def test_only_live_deployment_finishes_with_radar_flag(self):
        tick = definition("int SpellMap::Tick()").split("else if (unit->action_state == MapUnit::ACTION_STATE::RADAR_UP)", 1)[1].split(
            "else if (unit->action_state == MapUnit::ACTION_STATE::RADAR_DOWN)", 1
        )[0]
        self.assertIn("unit->radar_up = true;", tick)
        self.assertIn("unit->frame = unit->frame_stop - 1;", tick)


if __name__ == "__main__":
    unittest.main()
