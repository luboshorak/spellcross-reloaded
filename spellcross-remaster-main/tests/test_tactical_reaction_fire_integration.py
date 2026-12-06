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

"""Static wiring regressions for original side-wide tactical reaction fire (#188)."""
from pathlib import Path
import unittest

SRC = (Path(__file__).resolve().parents[1] / "source" / "map.cpp").read_text(encoding="utf-8")


class TestReactionSharedSightIntegration(unittest.TestCase):
    def test_contact_uses_defending_side_and_weapon_area(self):
        start = SRC.index("void SpellMap::CheckReactionFire(")
        end = SRC.index("bool SpellMap::ProcessReactionFire(", start)
        block = SRC[start:end]
        self.assertIn("ReactionSideHasSight(this, defending_is_enemy, moving_unit->coor)", block)
        self.assertIn("ReactionSideHasSight(this, defending_is_enemy, previous_pos)", block)
        self.assertIn("spellcross_tactical::EntersSideSight(seen_now, seen_before)", block)
        self.assertIn("unit_view->CalcAttackRange(shooter, true);", block)
        self.assertIn("shooter->attack_map[target_mxy]", block)
        self.assertNotIn("HasDirectSight(shooter, moving_unit->coor)", block)
        self.assertNotIn("HasDirectSight(shooter, previous_pos)", block)

    def test_delayed_shots_keep_side_contact_without_personal_los(self):
        start = SRC.index("bool SpellMap::ProcessReactionFire(")
        end = SRC.index("// attack target (unit or object)", start)
        block = SRC[start:end]
        self.assertIn("ReactionSideHasSight(this, entry.shooter->is_enemy, entry.target->coor)", block)
        self.assertIn("unit_view->CalcAttackRange(entry.shooter, true);", block)
        self.assertNotIn("HasDirectSight(entry.shooter, entry.target->coor)", block)

    def test_side_visibility_does_not_borrow_player_fog_for_enemy(self):
        start = SRC.index("static bool ReactionSideHasSight(")
        end = SRC.index("// Original Spellcross initiative", start)
        block = SRC[start:end]
        self.assertIn("spellcross_tactical::SideHasSight(map->units, observer_is_enemy,", block)
        self.assertIn("HasDirectSight(observer, pos)", block)
        self.assertNotIn("unit_view->view[", block)


if __name__ == "__main__":
    unittest.main()
