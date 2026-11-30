"""Source guards for stable tactical group IDs and unchanged save wiring."""
from pathlib import Path
import re
import unittest


SOURCE = Path(__file__).resolve().parents[1] / "source"
MAP_H = (SOURCE / "map.h").read_text(encoding="utf-8")
MAP = (SOURCE / "map.cpp").read_text(encoding="utf-8")
GROUP_STATE = "// --- ORIGINAL OTHER SIDE GROUP/ORDER STATE (v5+) ---"


class TacticalAIGroupWiring(unittest.TestCase):
    def test_all_fifteen_order_ids_are_stable(self):
        enum = MAP_H.split("enum class AIGroupOrder : uint16_t", 1)[1].split("};", 1)[0]
        names = (
            "NONE RANDOM_MOVE FREE_ATTACK BOUND_ATTACK STATIC_DEFENCE MOBILE_DEFENCE "
            "SCOUT JOIN RETREAT DEEP_SCOUT MOVE_TO MOVE_ATTACK SUICIDE_DEFENCE "
            "WAIT_CONTACT KAMIKAZE_MOVE_ATTACK"
        ).split()
        self.assertEqual(re.findall(r"(\w+)\s*=\s*(\d+)", enum),
                         [(name, str(i)) for i, name in enumerate(names)])

    def test_legacy_group_payload_layout_and_refresh(self):
        self.assertIn("static constexpr uint32_t VERSION = 8;", MAP)
        _, writer, reader = MAP.split(GROUP_STATE, 2)
        writer = writer.split("return", 1)[0]
        self.assertEqual(re.findall(r"scsave::write(?:_string)?\(f, ([^;]+)\);", writer), [
            "(uint8_t)(tmp.enemy_ai_groups_initialized ? 1 : 0)",
            "(int32_t)tmp.next_enemy_ai_group_id", "gcnt", "(int32_t)g.id",
            "MapUnitTypeToString(beh)", "(uint16_t)g.order",
            "(int32_t)g.target_group_id", "(int32_t)g.target_unit_id",
            "(int32_t)g.target_point_index", "(int32_t)g.target_pos.x",
            "(int32_t)g.target_pos.y", "(int32_t)g.leader_unit_id",
            "(int32_t)g.strongest_unit_id", "(int32_t)g.speed", "(int32_t)g.strength",
            "(uint8_t)(g.contacted ? 1 : 0)", "ucnt", "(int32_t)uid",
        ])
        reader = reader.split("// apply saved state into current map", 1)[0]
        self.assertIn("if (ver >= 5)", reader)
        self.assertIn("? (AIGroupOrder)order : AIGroupOrder::NONE", reader)
        self.assertIn("tmp.enemy_ai_groups_initialized = false;", reader)
        restored = MAP.split("// restore persistent Other Side tactical orders", 1)[1]
        self.assertIn("map->RefreshEnemyAIGroupStats();",
                      restored.split("// AddUnit()", 1)[0])

    def test_scripted_orders_and_join_scope(self):
        start = MAP.split("// Original startup mapping recovered from SPELCROS.EXE.", 1)[1]
        start = start.split("used[seed] = 1;", 1)[0]
        for behavior, order in (("WaitForContact", "WAIT_CONTACT"),
                                ("ToughDefence", "SUICIDE_DEFENCE"),
                                ("PatrolUnit", "SCOUT")):
            self.assertRegex(start, rf"behavior == MapUnitType::{behavior}\)\s+"
                                    rf"group.order = AIGroupOrder::{order};")
        planner = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        self.assertIn("if (group.order == AIGroupOrder::SUICIDE_DEFENCE)\n            continue;", planner)
        self.assertIn("SetGroupOrder(*best_group, AIGroupOrder::MOVE_TO, -1, -1, pi);", planner)
        join = planner.split("if (g.order == AIGroupOrder::JOIN)", 1)[1].split("const int source_id", 1)[0]
        self.assertIn("g.behavior == MapUnitType::NormalUnit && dst->behavior == MapUnitType::NormalUnit", join)
        self.assertIn("!CanEnemyAIGroupRendezvous(g, *dst) && !CanEnemyAIGroupRendezvous(*dst, g)", join)
        reach = MAP.split("bool SpellMap::CanEnemyAIGroupRendezvous", 1)[1].split(
            "void SpellMap::ConsolidateIdleEnemyGroups", 1)[0]
        self.assertIn("unit_range->FindPathToward(u, goal, max_ap)", reach)
        self.assertNotIn("action_points =", reach)

    def test_initial_short_route_is_scoped_to_new_normal_ground_groups(self):
        route = MAP.split("bool SpellMap::CanFormInitialEnemyAIGroup(", 1)[1].split(
            "void SpellMap::BuildEnemyAIGroups()", 1)[0]
        self.assertIn("behavior != MapUnitType::NormalUnit || !mobile_ground(a) || !mobile_ground(b)", route)
        self.assertIn("!u->unit->isAir() && !u->unit->isFly()", route)
        self.assertIn("!u->unit->usingTeleportMove() && u->GetWalkAP() > 0", route)
        self.assertIn("HasShortAIGroupRoute(a->coor, b->coor,", route)
        self.assertIn("if (!IsTacticalMovementTile(pos))", route)
        self.assertIn("IsMovementTerrainPassable(flag, a_hover, false, a_walk)", route)
        self.assertIn("IsMovementTerrainPassable(flag, b_hover, false, b_walk)", route)
        builder, attach = MAP.split("void SpellMap::BuildEnemyAIGroups()", 1)[1].split(
            "void SpellMap::AttachUnassignedEnemyUnits()", 1)
        self.assertIn("CanFormInitialEnemyAIGroup(alive[i], alive[j], behavior)", builder)
        self.assertNotIn("CanFormInitialEnemyAIGroup",
                         attach.split("void SpellMap::EnsureEnemyAIGroups()", 1)[0])

    def test_route_preview_never_changes_enemy_ap(self):
        movement = MAP.split("bool SpellMap::MoveEnemyToward(", 1)[1].split(
            "bool SpellMap::MoveEnemyRandomly(", 1)[0]
        self.assertIn("unit_range->FindPath(enemy, dest, 200000)", movement)
        self.assertIn("path[i].g_cost > enemy->action_points", movement)
        self.assertNotRegex(movement, r"action_points\s*=(?!=)")


if __name__ == "__main__":
    unittest.main()
