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

"""Guard the recovered DOS edge mask and Magotar stance against regressions.

The binary-equivalent decision inputs are independently exercised by
test_tactical_navigation_rules.cpp. These checks ensure the runtime actually
*uses* those rules, including AI and human A* search, without requiring ISO
assets or a running wxWidgets GUI.
"""
from pathlib import Path
import unittest
from source_scope import definition

BASE = Path(__file__).resolve().parents[1]
CPP = (BASE / "source/map.cpp").read_text(encoding="utf-8")
TURN = (BASE / "source/tactical/map_ai_turn.cpp").read_text(encoding="utf-8")
HEADER = (BASE / "source/tactical_navigation_rules.h").read_text(encoding="utf-8")


class OriginalTacticalNavigationWiring(unittest.TestCase):
    def test_retail_map_detection_not_grey_tile_percentage(self):
        load = CPP.split("int SpellMap::Load(", 1)[1].split(
            "//////////////\n\t///// L2", 1
        )[0]
        self.assertIn("IsOriginalMissionMapStem(", load)
        self.assertNotIn("paddedEdge", load)
        self.assertNotIn("filler * 10", load)

    def test_both_path_search_and_move_preview_reject_outside(self):
        worker = definition("void SpellMap::MoveRange::Worker()")
        path = definition("vector<AStarNode> SpellMap::MoveRange::FindPathInternal(")
        self.assertGreaterEqual(worker.count("map->IsTacticalMovementTile(") +
                                path.count("map->IsTacticalMovementTile("), 3)
        boundary = definition("bool SpellMap::IsTacticalMovementTile(")
        self.assertIn("IsWithinRetailNavigationEnvelope(", boundary)
        for name in ("start", "escape", "target"):
            self.assertIn("explicitSquare(" + name + ")", boundary)

    def test_generated_battle_seeds_and_fallbacks_remain_pathfindable(self):
        main = (BASE / "source/main.cpp").read_text(encoding="utf-8")
        create = main.split("bool MainFrame::LoadGeneratedStrategicBattleFromDtaPath(", 1)[1].split(
            "void MainFrame::StartTacticalGame()", 1
        )[0]
        # Spawning happens before SetGameMode(1): always request the full
        # combat boundary even though the editor/map loader is still active.
        self.assertIn("IsTacticalMovementTile(MapXY(x, y), true)", create)
        self.assertIn("spell_map->PlaceUnit(unit, true)", create)
        place = CPP.split("int SpellMap::PlaceUnit(", 1)[1].split(
            "// store new unit", 1
        )[0]
        self.assertIn("require_tactical_tile && !IsTacticalMovementTile(cand, true)", place)
        mask = definition("bool SpellMap::IsTacticalMovementTile(")
        self.assertIn("!game_mode && !enforce_combat_bounds", mask)
        self.assertIn("IsWithinRetailNavigationEnvelope(", mask)

    def test_scripted_runtime_spawn_paths_enforce_combat_navigation(self):
        creator = CPP.split("MapUnit* SpellMap::CreateUnit(", 1)[1].split(
            "// add unit to map list", 1
        )[0]
        self.assertIn("PlaceUnit(unit, isGameMode())", creator)

        mission_start = CPP.split("int SpellMap::MissionStartEvent()", 1)[1].split(
            "// execute list of given events", 1
        )[0]
        self.assertIn("PlaceUnit(new_unit, true)", mission_start)

        scripted_events = CPP.split("int SpellMap::ProcEventsList(", 1)[1].split(
            "// get first event at cursor", 1
        )[0]
        self.assertIn("PlaceUnit(new_unit, true)", scripted_events)
        self.assertIn("Scripted event spawn FAILED", scripted_events)

    def test_border_marker_requires_exit_to_regular_pathfinding_area(self):
        placement = CPP.split("int SpellMap::PlaceUnit(", 1)[1].split(
            "// store new unit", 1
        )[0]
        self.assertIn("require_tactical_tile && !IsTacticalMovementTile(cand, true)", placement)
        self.assertIn("auto has_navigation_exit =", placement)
        self.assertIn("IsWithinRetailNavigationEnvelope(", placement)
        self.assertIn("GetNeighborTile8D(current, dir)", placement)
        self.assertIn("if (!IsTacticalMovementTile(next, true))", placement)
        self.assertIn("if (!has_navigation_exit(cand))", placement)
        self.assertLess(placement.index("if (!has_navigation_exit(cand))"),
                        placement.index("unit->coor = cand;"))

    def test_dos_top_bottom_and_left_right_mask(self):
        self.assertIn("x >= 2 && x < width - 3", HEADER)
        self.assertIn("y >= 8 && y < height - 14", HEADER)

    def test_original_magotar_decision_replaces_distance_constants(self):
        code = TURN.split("bool SpellMap::TryEnemyMagotarStance(", 1)[1].split(
            "bool SpellMap::EnemyTurnStep()", 1
        )[0]
        self.assertIn("OriginalFormPreference(strength)", code)
        self.assertIn("AIFlightAction(", code)
        self.assertIn("AIFlightPolicyForOrder(order, false)", code)
        self.assertIn("current_preference != projected_preference", HEADER)
        self.assertIn("const auto projectedStrength = formEffect(nextType);", code)
        self.assertIn("OriginalFormPreference(projectedStrength)", code)
        self.assertIn("shooter == enemy ? projectedMagotar : shooter->unit", code)
        self.assertIn("target == enemy ? projectedMagotar : target->unit", code)
        self.assertLess(code.index("const auto projectedStrength = formEffect(nextType)"),
                        code.index("enemy->action_points -= enemy->unit->action_ap;"))
        self.assertIn("BuildAllianceClusters()", code)
        self.assertIn("path.back().g_cost", code)
        self.assertIn("StartMoveOnPreparedPath(enemy, cheapestPath)", code)
        self.assertIn("FindPath(enemy, candidate, apBudget)", code)
        self.assertIn("AILandingMovementBudget(", code)
        self.assertIn("unit->action_ap", code.replace("enemy->", "unit->"))
        self.assertNotIn("groundTargetDistance <= 1.5", code)
        self.assertNotIn("goalDistance >= 4.5", code)

    def test_player_attack_requires_current_shared_visibility(self):
        target = CPP.split("int SpellMap::CanUnitAttack(MapUnit* target)", 1)[1].split(
            "MapUnit* SpellMap::CanUnitAttackLand(", 1)[0]
        self.assertIn("unit_view->ResultLock(true)", target)
        self.assertIn("unit_view->view[pos]", target)
        self.assertIn("unit_view->attack_map[pos]", target)
        self.assertIn("CanTargetVisibleOpponent(show_map_cheat,", target)
        self.assertIn("target->hide, target->is_visible, tile_visibility", target)
        self.assertIn("!isGameMode() || attacker->is_enemy ||", target)
        self.assertIn("if (!visible || !in_range)", target)
        self.assertNotIn("HasDirectSight(attacker", target)
        self.assertNotIn("was_seen", target)
        self.assertLess(target.index("unit_view->ResultLock(false)"),
                        target.index("if (!visible || !in_range)"))

        # Both target layers share eligibility, both cursor and execution
        # recheck those layers. The object-attack route remains independent.
        for layer, end in (("Land", "MapUnit* SpellMap::CanUnitAttackAir("),
                           ("Air", "int SpellMap::CanUnitAttackObject(")):
            block = CPP.split("MapUnit* SpellMap::CanUnitAttack" + layer + "(", 1)[1].split(end, 1)[0]
            self.assertIn("&& CanUnitAttack(unit)", block)
        cursor = definition("int SpellMap::GetUnitOptions(")
        self.assertIn("CanUnitAttackLand(select_pos)", cursor)
        self.assertIn("CanUnitAttackAir(select_pos)", cursor)
        attack = CPP.split("int SpellMap::Attack(MapXY pos", 1)[1].split(
            "MapUnit* SpellMap::GetSelectableUnit(", 1)[0]
        for layer in ("Land", "Air"):
            self.assertIn("CanUnitAttack" + layer + "(pos)", attack)
        self.assertIn("CanUnitAttackObject(pos)", attack)
        self.assertLess(attack.index("CanUnitAttackLand(pos)"),
                        attack.index("unit->attack_target = NULL;"))
        obj = CPP.split("int SpellMap::CanUnitAttackObject(", 1)[1].split(
            "int SpellMap::FinishUnits()", 1)[0]
        self.assertNotIn("CanTargetVisibleOpponent", obj)

    def test_animation_and_ap_not_instant_morph(self):
        code = TURN.split("bool SpellMap::TryEnemyMagotarStance(", 1)[1].split(
            "bool SpellMap::EnemyTurnStep()", 1
        )[0]
        self.assertIn("enemy->CanSpecAction()", code)
        self.assertIn("enemy->action_points -= enemy->unit->action_ap;", code)
        self.assertIn("MapUnit::ACTION_STATE::AIR_LAND", code)
        self.assertIn("MapUnit::ACTION_STATE::AIR_TAKEOFF", code)
        self.assertIn("enemy->PlayAction()", code)
        enemy = TURN.split("bool SpellMap::EnemyTurnStep()", 1)[1]
        self.assertLess(enemy.index("TryEnemyMagotarStance(enemy, *group)"),
                        enemy.index("SelectGroupAttackTarget(enemy, *group)"))


if __name__ == "__main__":
    unittest.main()
