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

"""Source guards for stable tactical group IDs and unchanged save wiring."""
from pathlib import Path
import re
import unittest
from source_scope import definition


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
        self.assertIn("static constexpr uint32_t VERSION = 9;", MAP)
        self.assertIn("if (version >= 9 && !scsave::read(is, healing)) return false;", MAP)
        self.assertIn("if (ver >= 8)", MAP)  # v8 group layout remains readable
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
        self.assertIn("!routed_join && g.behavior == MapUnitType::NormalUnit && dst->behavior == MapUnitType::NormalUnit", join)
        self.assertIn("!CanEnemyAIGroupRendezvous(g, *dst) && !CanEnemyAIGroupRendezvous(*dst, g)", join)
        reach = MAP.split("bool SpellMap::CanEnemyAIGroupRendezvous", 1)[1].split(
            "bool SpellMap::UsesRoutedAIJoin", 1)[0]
        self.assertIn("unit_range->FindPathToward(u, goal, max_ap)", reach)
        self.assertNotIn("action_points =", reach)

    def test_routed_join_selection_arrival_and_execution_agree(self):
        scope = MAP.split("bool SpellMap::UsesRoutedAIJoin", 1)[1].split(
            "std::vector<int> SpellMap::BuildEnemyAIJoinDistances", 1)[0]
        self.assertIn("group.behavior != MapUnitType::NormalUnit", scope)
        self.assertIn("u->unit->isAir() || u->unit->isFly() || u->unit->usingTeleportMove()", scope)
        selection = MAP.split("void SpellMap::ConsolidateIdleEnemyGroups()", 1)[1].split(
            "void SpellMap::PlanEnemyAIGroups()", 1)[0]
        self.assertIn("BuildEnemyAIJoinDistances(enemy_ai_groups[idle[i]])", selection)
        self.assertIn("AIJoinPairSteps(routes[ia][ib], routes[ib][ia])", selection)
        self.assertIn("if (steps >= 0)", selection)
        self.assertIn("ca.Distance(cb)", selection)
        self.assertIn("unit_ids.size() + b.unit_ids.size() > 20", selection)
        planning = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "// First resolve groups which already have contact", 1)[0]
        self.assertIn("UsesRoutedAIJoin(g) && UsesRoutedAIJoin(*dst)", planning)
        self.assertIn("HasReachedAIGroupApproach(", planning)
        self.assertIn("GetAIGroupLeaderPosition(g), GetAIGroupLeaderPosition(*dst)", planning)
        self.assertIn("if (!CanRouteEnemyAIJoin(g, *dst))", planning)
        self.assertIn("continue; // A route is permission to move, not evidence of arrival.", planning)
        self.assertIn("SetGroupOrder(*dst, AIGroupOrder::NONE, dst->target_unit_id);", planning)
        goal = MAP.split("MapXY SpellMap::ResolveEnemyGroupGoal", 1)[1].split(
            "MapUnit* SpellMap::SelectGroupAttackTarget", 1)[0]
        self.assertIn("group.order == AIGroupOrder::JOIN && UsesRoutedAIJoin(group) && UsesRoutedAIJoin(*target_group)", goal)
        executor = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "case AIGroupOrder::JOIN:", 1)[1].split("case AIGroupOrder::RETREAT:", 1)[0]
        self.assertIn("UsesRoutedAIJoin(*group) && UsesRoutedAIJoin(*destination)", executor)
        self.assertIn("MoveEnemyToRefuge(enemy, goal, movement_ap_limit)", executor)

    def test_dos_group_score_uses_asymmetric_integer_contributions(self):
        evaluator = MAP.split("double SpellMap::EstimateAIGroupStrengthRatio(", 1)[1].split(
            "bool SpellMap::CanEnemyAIGroupRendezvous", 1)[0]
        self.assertIn("int own_effect = 0;", evaluator)
        self.assertIn("int enemy_effect = 0;", evaluator)
        self.assertIn("AIAllianceCompanyFraction(", evaluator)
        self.assertIn("d->man, d->unit->GetHP(), d->damage_remainder", evaluator)
        self.assertIn("enemy_effect += spellcross_tactical::AIAlliancePairContribution(alliance_score, health)", evaluator)
        self.assertIn("own_effect += os_score;", evaluator)
        self.assertIn("AIAlternateFormContribution(raw_attack, d->GetDefence())", evaluator)
        self.assertIn("a->unit->isActionTakeOff() || a->unit->isActionLand()", evaluator)
        self.assertNotIn("a->man", evaluator)
        self.assertNotIn("MorphUnit(", evaluator)
        self.assertNotIn("rand(", evaluator)

    def test_original_group_power_and_movement_priority_leader(self):
        stats = MAP.split("void SpellMap::RefreshEnemyAIGroupStats()", 1)[1].split(
            "bool SpellMap::GroupHasDirectContact", 1)[0]
        self.assertIn("AICompanyPower(", stats)
        self.assertIn("group.strength += score;", stats)
        self.assertIn("AIGroupLeaderPriority(u->unit->utype)", stats)
        self.assertIn("if (lscore < leader_score)", stats)
        self.assertNotIn("experience_level", stats)
        self.assertNotIn("GetDefence()", stats)
        self.assertNotIn("u->man", stats)
        planning = MAP.split("// DOS planner pass around 0x9a38a", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        self.assertIn("AICompanyPower(", planning)

    def test_late_battle_uses_single_group_contact_and_known_routes(self):
        phase = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "// Complete pending JOINs", 1)[0]
        self.assertIn("enemy_ai_groups.size() == 1", phase)
        self.assertIn("GroupHasDirectContact(enemy_ai_groups.front())", phase)
        self.assertIn("AIUseKamikaze(enemy_ai_groups.size(), max_group_size, sole_contact)", phase)
        self.assertIn("AIPreferSoleGroupTarget(", phase)
        self.assertIn("EstimateAIGroupStrengthRatio(g, *candidate.members)", phase)
        self.assertIn("entry.memory.Known()", phase)
        self.assertIn("AIAllianceRecentlyKnown(u->id)", phase)
        self.assertIn("AIAlliancePlanningPosition(candidate.representative)", phase)
        self.assertIn("score > strongest", phase)
        self.assertIn("BuildEnemyAIJoinDistances(g)", phase)
        self.assertIn("AIJoinApproachSteps(distances, x_size, y_size, goal", phase)
        self.assertIn("FindNearestPlayerUnit(GetAIGroupCenter(g), false, nullptr)", phase)
        self.assertIn("SetGroupOrder(g, AIGroupOrder::KAMIKAZE_MOVE_ATTACK", phase)

    def test_idle_tactical_posts_and_assaults_rank_routes_and_claims(self):
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        self.assertIn("idle_routes[i] = BuildEnemyAIJoinDistances(g);", plan)
        self.assertIn("if (!idle_route_ready[i])", plan)
        self.assertIn("AITacticalPostSteps(idle_routes[i], x_size, y_size, goal)", plan)
        self.assertIn("AIJoinApproachSteps(idle_routes[i], x_size, y_size, goal", plan)
        self.assertIn("idle_distance(g, counter_attack_post_enemy[pi], false)", plan)
        self.assertIn("AIEligiblePrincipal(candidate.known, candidate.claimed, any_known)", plan)
        self.assertIn("idle_distance(g, goal, true)", plan)
        self.assertIn("EstimateAIGroupStrengthRatio(g, *principal->members) <= 0.8", plan)
        self.assertIn("SetGroupOrder(*assault, AIGroupOrder::MOVE_ATTACK, assault_target->id)", plan)
        self.assertIn("g.order != AIGroupOrder::FREE_ATTACK && g.order != AIGroupOrder::BOUND_ATTACK", plan)
        self.assertIn("AIValidateAttackOrder(", plan)
        self.assertIn("AIAttackOrderLifecycle::Release", plan)
        self.assertNotIn("center.Distance(counter_attack_post_enemy[pi])", plan)

    def test_group_motion_queues_leader_and_caps_only_routed_join_leader(self):
        turn = MAP.split("void SpellMap::StartEnemyTurn()", 1)[1].split(
            "void SpellMap::EndEnemyTurn()", 1)[0]
        self.assertIn("AIGroupExecutionRoster(", turn)
        self.assertIn("group.unit_ids, group.leader_unit_id, static_cast<unsigned>(group.order)", turn)
        self.assertIn("for (int uid : roster)", turn)
        self.assertNotIn("std::rotate(group.unit_ids", turn)
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1]
        join = step.split("case AIGroupOrder::JOIN:", 1)[1].split("case AIGroupOrder::RETREAT:", 1)[0]
        self.assertIn("enemy->id == group->leader_unit_id", join)
        self.assertIn("AIJoinLeaderMovementAP(group->speed,", join)
        self.assertIn("enemy->GetWalkAP(), enemy->GetMaxAP(), enemy->action_points", join)
        self.assertIn("MoveEnemyToRefuge(enemy, goal, movement_ap_limit)", join)
        retreat = step.split("case AIGroupOrder::RETREAT:", 1)[1].split("case AIGroupOrder::FREE_ATTACK:", 1)[0]
        self.assertIn("MoveEnemyToSafeRefuge(enemy, goal)", retreat)
        self.assertNotIn("AIJoinLeaderMovementAP", retreat)
        move = MAP.split("bool SpellMap::MoveEnemyToRefuge(", 1)[1].split(
            "bool SpellMap::MoveEnemyRandomly(", 1)[0]
        self.assertIn("path[i].g_cost > movement_ap_limit", move)
        self.assertIn("path[i].g_cost <= enemy->action_points", move)
        self.assertNotRegex(move, r"action_points\s*=(?!=)")

    def test_targeted_order_lifecycle_preserves_valid_attack_and_releases_invalid_target(self):
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        phase = plan.split("// First resolve groups which already have contact", 1)[1]
        self.assertLess(phase.index("AIValidateAttackOrder("),
                        phase.index("group.target_unit_id = seen_target->id"))
        self.assertIn("assigned && !assigned->is_enemy", phase)
        self.assertIn("!assigned->isDead() && assigned->unit", phase)
        self.assertRegex(phase, r"AIAttackOrderLifecycle::Keep\)\s*continue;")
        release = phase.split("AIAttackOrderLifecycle::Release", 1)[1].split("if (seen_target)", 1)[0]
        self.assertIn("SetGroupOrder(group, AIGroupOrder::NONE);", release)
        self.assertIn("group.contacted = direct_contact;", release)
        self.assertIn("AIContactAttackOrder(ratio)", phase)
        self.assertIn("SetGroupOrder(group, static_cast<AIGroupOrder>(attack_order), target->id)", phase)
        self.assertIn("FindNearestPlayerUnit(center, false, nullptr)", phase)
        self.assertIn("ConsolidateIdleEnemyGroups();", phase)
        self.assertIn("AIUseKamikaze(", plan)
        attack = MAP.split("// Being attacked is a real contact event.", 1)[1].split(
            "unit->attack_target = NULL;", 1)[0]
        self.assertIn("group->contacted = true;", attack)
        self.assertIn("AIValidateAttackOrder(", attack)
        self.assertIn("!= spellcross_tactical::AIAttackOrderLifecycle::Keep", attack)
        self.assertIn("SetGroupOrder(*group, AIGroupOrder::NONE, unit->id);", attack)
        self.assertIn("group->order == AIGroupOrder::WAIT_CONTACT", attack)

    def test_attack_order_terrain_separation_and_mid_phase_target_loss(self):
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        scope = plan.split("auto can_pursue =", 1)[1].split(
            "auto reachable_representative =", 1)[0]
        self.assertIn("if (!routed_ground)", scope)
        self.assertIn("group.unit_ids.size()", scope)
        self.assertIn("BuildAIJoinDistances(member->coor", scope)
        self.assertIn("AIHasPotentialFireTile(", scope)
        self.assertIn("isActionTakeOff()", scope)
        self.assertNotIn("action_points", scope)
        self.assertIn("SetAllianceRepresentative(group, replacement->id);", plan)
        self.assertIn("target = reachable_representative(target);", plan)
        self.assertIn("std::stable_sort(candidates.begin(), candidates.end()", plan)
        self.assertRegex(plan, r"if \(assault\)\s*\{\s*SetGroupOrder\([^;]+;\s*break;")
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// WAIT_FOR_CONTACT is genuinely dormant.", 1)[0]
        self.assertIn("AIOrderRequiresAllianceTarget(", step)
        self.assertIn("SetGroupOrder(*group, AIGroupOrder::KAMIKAZE_MOVE_ATTACK, replacement->id);", step)
        self.assertIn("SetGroupOrder(*group, AIGroupOrder::NONE, contact ? contact->id : -1);", step)
        self.assertNotIn("PlanEnemyAIGroups();", step)
        self.assertNotIn("enemy_turn_list.clear()", step)

    def test_alliance_cohort_identity_and_member_targeting(self):
        reconcile = MAP.split("bool SpellMap::ReconcileAllianceTarget(", 1)[1].split(
            "MapUnit* SpellMap::SelectAllianceMovementTarget", 1)[0]
        self.assertIn("AISelectAllianceTargetCluster(", reconcile)
        self.assertIn("group.alliance_target_members = std::move(ids[index]);", reconcile)
        self.assertIn("SetAllianceRepresentative(group, representative->id);", reconcile)
        self.assertNotIn("SetGroupOrder(", reconcile)
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        self.assertIn("ReconcileAllianceTarget(group, alliance)", plan)
        self.assertIn("AIContainsAllianceMember(g.alliance_target_members, member->id)", plan)
        self.assertIn("for (auto* member : *principal->members)", plan)
        self.assertIn("if (!cohort_contact)", plan)
        fire = MAP.split("MapUnit* SpellMap::SelectGroupAttackTarget(", 1)[1].split(
            "bool SpellMap::MoveEnemyToward", 1)[0]
        self.assertLess(fire.index("for (int id : group.alliance_target_members)"),
                        fire.index("for (auto* target : units)"))
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// Does the defending SIDE", 1)[0]
        self.assertIn("ReconcileAllianceTarget(*group, BuildAllianceClusters())", step)
        self.assertIn("SelectAllianceMovementTarget(enemy, *group)", step)
        attack = MAP.split("// Being attacked is a real contact event.", 1)[1].split(
            "unit->attack_target = NULL;", 1)[0]
        self.assertIn("!(tracks_cohort && valid_target)", attack)
        _, writer, reader = MAP.split(GROUP_STATE, 2)
        self.assertNotIn("alliance_target_members", writer)
        self.assertNotIn("alliance_target_members", reader.split("// apply saved state into current map", 1)[0])
        snapshot = MAP.split("int SpellMap::Saves::Save(", 1)[1].split(
            "int SpellMap::Saves::LoadByID", 1)[0]
        self.assertIn("for (auto& group : save->enemy_ai_groups)", snapshot)
        self.assertIn("map->ReconcileAllianceTarget(group, alliance)", snapshot)
        self.assertNotIn("for (auto& group : map->enemy_ai_groups)", snapshot)
        restored = MAP.split("// restore persistent Other Side tactical orders", 1)[1].split(
            "// AddUnit()", 1)[0]
        self.assertIn("map->ReconcileAllianceTarget(group, alliance)", restored)

    def test_contact_memory_uses_phase_cadence_and_actual_observations(self):
        refresh = MAP.split("void SpellMap::RefreshAIAllianceContacts()", 1)[1].split(
            "bool SpellMap::AIAllianceRecentlyKnown", 1)[0]
        self.assertIn("entry.memory.Age();", refresh)
        self.assertIn("unit_view->HasDirectSight(observer, target->coor)", refresh)
        self.assertIn("ObserveAIAllianceContact(target);", refresh)
        turn = MAP.split("void SpellMap::StartEnemyTurn()", 1)[1].split(
            "void SpellMap::EndEnemyTurn()", 1)[0]
        self.assertEqual(turn.count("RefreshAIAllianceContacts();"), 1)
        self.assertLess(turn.index("RefreshAIAllianceContacts();"), turn.index("PlanEnemyAIGroups();"))
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::PrepareEnemyScoutGoal", 1)[0]
        self.assertIn("AIAllianceRecentlyKnown(u->id)", plan)
        self.assertIn("FindAIAllianceContact(group.target_unit_id)", plan)
        self.assertIn("if (!memory || !memory->HasPosition())", plan)
        self.assertIn("AIAlliancePlanningPosition(member)", plan)
        self.assertIn("principal->known && (!memory || !memory->HasPosition())", plan)
        reaction = MAP.split("void SpellMap::CheckReactionFire(", 1)[1]
        self.assertIn("if (defending_is_enemy && seen_now)", reaction)
        self.assertIn("ObserveAIAllianceContact(moving_unit);", reaction)
        attack = MAP.split("// Being attacked is a real contact event.", 1)[1].split(
            "unit->attack_target = NULL;", 1)[0]
        self.assertIn("ObserveAIAllianceContact(unit, false);", attack)
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// Does the defending SIDE", 1)[0]
        self.assertIn("ObserveAIContactsFrom(enemy);", step)
        self.assertNotIn(".Age()", step)
        self.assertIn("goal = AIAlliancePlanningPosition(target);", step)
        fire = MAP.split("MapUnit* SpellMap::SelectGroupAttackTarget(", 1)[1].split(
            "bool SpellMap::MoveEnemyToward", 1)[0]
        self.assertIn("if (AIAllianceRecentlyKnown(target->id))", fire)
        self.assertIn("unit_view->HasDirectSight(observer, target->coor)", fire)
        self.assertIn("ObserveAIAllianceContact(target);", fire)
        self.assertLess(fire.index("enemy->attack_map[pos]"),
                        fire.index("AIAllianceRecentlyKnown(target->id)"))
        self.assertNotIn("HasPosition()", fire)
        self.assertIn("save->ai_alliance_contacts = map->ai_alliance_contacts;", MAP)
        self.assertIn("map->ai_alliance_contacts = save->ai_alliance_contacts;", MAP)

    def test_scout_goal_is_validated_once_and_terrain_reachable(self):
        scout = MAP.split("MapXY SpellMap::PrepareEnemyScoutGoal(", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        self.assertIn("if (group.phase_scout_checked)", scout)
        self.assertIn("group.phase_scout_checked = true;", scout)
        self.assertIn("BuildAIJoinDistances(leader->coor", scout)
        self.assertIn("IsMovementTerrainPassable(", scout)
        self.assertIn("AIJoinApproachSteps(distances, x_size, y_size,", scout)
        self.assertIn("memory->last_position", scout)
        self.assertIn("AIChooseScoutGroup(ranks)", scout)
        self.assertIn("if (ranks[index].claimed)", scout)
        self.assertIn("ai_scout_claimed_members.clear()", scout)
        self.assertIn("unit_range->FindScoutRange(leader)", scout)
        self.assertIn("AIScoutFrontier(reachable, leader->coor)", scout)
        goal = MAP.split("MapXY SpellMap::ResolveEnemyGroupGoal", 1)[1].split(
            "MapUnit* SpellMap::SelectGroupAttackTarget", 1)[0]
        self.assertIn("return PrepareEnemyScoutGoal(group);", goal)
        self.assertIn("return AIAlliancePlanningPosition(target);", goal)

    def test_partial_knowledge_priority_and_scout_range_use_recovered_rules(self):
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::PrepareEnemyScoutGoal", 1)[0]
        self.assertIn("AIUnknownCompanyAverage(unknown_power, unknown_count)", plan)
        self.assertIn("AIEstimatedAlliancePower(marked_power, total, marked, unknown_average)", plan)
        self.assertEqual(plan.count("AIEstimatedAlliancePower(marked_power, total, marked, unknown_average)"), 2)
        self.assertIn("if (!is_marked(u))", plan)
        self.assertIn("known_recently && representative", plan)
        self.assertIn("marked_representative ? marked_representative : fallback", plan)
        evaluator = MAP.split("double SpellMap::EstimateAIGroupStrengthRatio(", 1)[1].split(
            "bool SpellMap::CanEnemyAIGroupRendezvous", 1)[0]
        self.assertNotIn("AIUnknownCompanyAverage", evaluator)
        self.assertNotIn("FindAIAllianceContact", evaluator)
        scout_range = definition("std::vector<MapXY> SpellMap::MoveRange::FindScoutRange(")
        search = definition("vector<AStarNode> SpellMap::MoveRange::FindPathInternal(")
        self.assertIn("FindPathInternal(unit, unit->coor, unit->action_points, false, 0.0, nullptr, &reachable)", scout_range)
        self.assertIn("reachable->push_back(current_node->pos);", search)
        self.assertIn("int next_h = reachable ? 0", search)
        self.assertIn("next_g > max_ap", search)
        self.assertNotRegex(scout_range, r"action_points\s*=(?!=)")
        self.assertNotRegex(search, r"action_points\s*=(?!=)")
        turn = MAP.split("void SpellMap::StartEnemyTurn()", 1)[1].split(
            "void SpellMap::EndEnemyTurn()", 1)[0]
        self.assertIn("ai_scout_claimed_members.clear();", turn)

    def test_system_integration_shared_attacks_flight_and_intelligence(self):
        no_hud = MAP.split("bool SpellMap::StartAttack_NoHUD(", 1)[1].split(
            "// DOS helper used", 1)[0]
        self.assertIn("RecordEnemyIncomingAttack(attacker, target);", no_hud)
        self.assertIn("StartKamikazeAttack(attacker, target);", no_hud)
        self.assertIn("!attacker->coor.IsEqual(target->coor.x, target->coor.y)", no_hud)
        shared = MAP.split("void SpellMap::StartKamikazeAttack(", 1)[1].split(
            "int SpellMap::Attack(", 1)[0]
        self.assertIn("MapUnit::ACTION_STATE::KAMIKAZE", shared)
        self.assertIn("unit->ResetTurnsCounter();", shared)
        player = MAP.split("int SpellMap::Attack(", 1)[1].split(
            "MapUnit* SpellMap::GetSelectableUnit", 1)[0]
        self.assertIn("StartKamikazeAttack(unit, target);", player)
        self.assertIn("RecordEnemyIncomingAttack(unit, target);", player)
        contact = MAP.split("void SpellMap::RecordEnemyIncomingAttack(", 1)[1].split(
            "void SpellMap::StartKamikazeAttack(", 1)[0]
        self.assertIn("if (!enemy_turn_running)", contact)
        self.assertIn("EnsureEnemyAIGroups();", contact)
        self.assertIn("FindEnemyAIGroupForUnit(target)", contact)
        movement = MAP.split("bool SpellMap::MoveEnemyToward(", 1)[1].split(
            "bool SpellMap::MoveEnemyToRefuge(", 1)[0]
        self.assertIn("AIIsKnownFiringObjective(AIAllianceRecentlyKnown(target->id)", movement)
        self.assertIn("if (stop_in_attack_range && !combat_target)", movement)
        self.assertIn("stop_in_attack_range = false;", movement)
        self.assertIn("if (enemy->unit->isActionKamikaze())", movement)
        self.assertIn("const bool preview_fire = stop_in_attack_range &&", movement)
        hold = MAP.split("bool SpellMap::EnemyCanFireFromPosition(", 1)[1].split(
            "void SpellMap::PrepareEnemyGroupWaypoints(", 1)[0]
        self.assertIn("AIIsKnownFiringObjective(AIAllianceRecentlyKnown(target->id)", hold)
        flight = MAP.split("bool SpellMap::TryEnemyMagotarStance(", 1)[1].split(
            "bool SpellMap::EnemyTurnStep()", 1)[0]
        self.assertLess(flight.index("if (!enemy->CanSpecAction())"),
                        flight.index("if (landing && !siteClearFor"))
        self.assertIn("AILandingMovementBudget(", flight)
        self.assertIn("AIOrderAllowsLandingRelocation(order)", flight)
        self.assertIn("FindPath(enemy, candidate, apBudget)", flight)
        self.assertIn("StartMoveOnPreparedPath(enemy, cheapestPath)", flight)
        late = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "// Complete pending JOINs", 1)[0]
        self.assertIn("g.order == AIGroupOrder::WAIT_CONTACT &&", late)
        self.assertIn("AILateAttackAllowed(static_cast<unsigned>(g.order), local_contact)", late)
        goal = MAP.split("MapXY SpellMap::ResolveEnemyGroupGoal(", 1)[1].split(
            "MapUnit* SpellMap::SelectGroupAttackTarget", 1)[0]
        self.assertIn("return AIAlliancePlanningPosition(GetUnit(group.target_unit_id));", goal)

    def test_panic_movement_uses_own_synchronous_reachability(self):
        panic = MAP.split("bool SpellMap::MovePanickedEnemy(", 1)[1].split(
            "// Special-action state-machine integration", 1)[0]
        self.assertIn("unit_range->FindScoutRange(unit)", panic)
        self.assertIn("unit_range->FindPath(unit, dst, unit->action_points)", panic)
        self.assertIn("StartMoveOnPreparedPath(unit, path)", panic)
        self.assertIn("dst.Distance(nearest->coor) <= current_distance", panic)
        self.assertNotIn("unit_range->ap_left", panic)
        self.assertNotIn("unit_range->FindRange(unit);", panic)

    def test_final_integration_retired_roster_slots_and_saved_target_loss(self):
        invalidate = MAP.split("void SpellMap::InvalidateRuntimeReferencesToUnit(", 1)[1].split(
            "void SpellMap::CleanupDeadUnits()", 1)[0]
        self.assertIn("for (auto*& queued : enemy_turn_list)", invalidate)
        self.assertIn("if (queued == victim)", invalidate)
        self.assertIn("queued = nullptr;", invalidate)
        self.assertNotIn("enemy_turn_list.erase", invalidate)
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// Does the defending SIDE", 1)[0]
        self.assertIn("!_ptr_in_units_list(units, enemy) || !enemy->is_enemy", step)
        self.assertIn("!enemy->unit || enemy->isDead()", step)
        snapshot = MAP.split("int SpellMap::Saves::Save(", 1)[1].split(
            "int SpellMap::Saves::LoadByID", 1)[0]
        self.assertIn("!map->ReconcileAllianceTarget(group, alliance)", snapshot)
        self.assertIn("map->SetAllianceRepresentative(group, -1);", snapshot)
        self.assertIn("group.alliance_target_members.clear();", snapshot)
        self.assertNotIn("for (auto& group : map->enemy_ai_groups)", snapshot)

    def test_shared_group_waypoints_are_phase_local_and_scoped(self):
        prepare = MAP.split("void SpellMap::PrepareEnemyGroupWaypoints(", 1)[1].split(
            "bool SpellMap::MoveEnemyGroupFollower(", 1)[0]
        self.assertIn("if (group.phase_waypoints_prepared)", prepare)
        self.assertIn("group.unit_ids.size() < 2 || group.speed <= 0", prepare)
        self.assertIn("!UsesRoutedAIJoin(group)", prepare)
        self.assertIn("AIOrderUsesSharedWaypoints(static_cast<unsigned>(group.order))", prepare)
        self.assertIn("AIOrderUsesAttackWaypoints(static_cast<unsigned>(group.order))", prepare)
        self.assertIn("(joining || combat)", prepare)
        self.assertIn("AISelectGroupWaypoints(", prepare)
        self.assertIn("group.phase_leader_goal = path[indices.leader].pos;", prepare)
        self.assertIn("group.phase_follower_goal = path[indices.followers].pos;", prepare)
        follower = MAP.split("bool SpellMap::MoveEnemyGroupFollower(", 1)[1].split(
            "bool SpellMap::MoveEnemyRandomly(", 1)[0]
        self.assertIn("AISelectFollowerAdvance(path, leader->coor,", follower)
        self.assertIn("enemy->action_points, joining", follower)
        self.assertIn("MoveEnemyToRefuge(enemy, group.phase_follower_goal)", follower)
        self.assertIn("path.resize(static_cast<std::size_t>(index) + 1);", follower)
        self.assertIn("StartMoveOnPreparedPath(enemy, path)", follower)
        self.assertNotRegex(follower, r"action_points\s*=(?!=)")
        reset = MAP.split("void SpellMap::SetGroupOrder(", 1)[1].split("}", 1)[0]
        turn = MAP.split("void SpellMap::StartEnemyTurn()", 1)[1].split(
            "void SpellMap::EndEnemyTurn()", 1)[0]
        for source in (reset, turn):
            self.assertIn("group.phase_waypoints_prepared = false;", source)
            self.assertIn("group.phase_leader_goal.Clear();", source)
            self.assertIn("group.phase_follower_goal.Clear();", source)
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1]
        orders = step.split("case AIGroupOrder::MOVE_TO:", 1)[1].split(
            "case AIGroupOrder::RETREAT:", 1)[0]
        self.assertEqual(orders.count("PrepareEnemyGroupWaypoints(*group, goal)"), 2)
        self.assertEqual(orders.count("MoveEnemyGroupFollower(enemy, *group, goal)"), 2)
        self.assertIn("MoveEnemyToward(enemy, group->phase_leader_goal, false)", orders)
        retreat_and_direct = step.split("case AIGroupOrder::RETREAT:", 1)[1].split(
            "case AIGroupOrder::MOVE_ATTACK:", 1)[0]
        self.assertNotIn("PrepareEnemyGroupWaypoints", retreat_and_direct)
        self.assertNotIn("MoveEnemyGroupFollower", retreat_and_direct)
        assault = step.split("case AIGroupOrder::MOVE_ATTACK:", 1)[1].split(
            "case AIGroupOrder::MOBILE_DEFENCE:", 1)[0]
        self.assertIn("case AIGroupOrder::KAMIKAZE_MOVE_ATTACK:", assault)
        self.assertIn("group->unit_ids.size() < 2 || !UsesRoutedAIJoin(*group)", assault)
        self.assertIn("if (EnemyCanFireFromPosition(enemy, target))", assault)
        self.assertIn("PrepareEnemyGroupWaypoints(*group, goal)", assault)
        self.assertIn("MoveEnemyGroupFollower(enemy, *group, goal)", assault)
        self.assertIn("MoveEnemyToward(enemy, goal, true)", assault)
        self.assertIn("MoveEnemyToward(enemy, goal, combat)", follower)

    def test_column_order_leader_repair_and_bounded_retry(self):
        turn = MAP.split("void SpellMap::StartEnemyTurn()", 1)[1].split(
            "void SpellMap::EndEnemyTurn()", 1)[0]
        self.assertIn("AISortGroupFollowers(roster, group.leader_unit_id", turn)
        self.assertIn("UsesRoutedAIJoin(group)", turn)
        self.assertIn("AIGroupTileDistance(company->coor, goal)", turn)
        self.assertIn("ai_group_retry_pass_started = false;", turn)
        self.assertIn("ai_deferred_advances.clear();", turn)
        stats = MAP.split("void SpellMap::RefreshEnemyAIGroupStats(AITacticalGroup& group)", 1)[1].split(
            "bool SpellMap::GroupHasDirectContact", 1)[0]
        self.assertIn("previous_leader != group.leader_unit_id || previous_speed != group.speed", stats)
        self.assertIn("group.phase_waypoints_prepared = false;", stats)
        self.assertNotIn("SetGroupOrder(", stats)
        cleanup = MAP.split("void SpellMap::CleanupDeadUnits()", 1)[1].split(
            "bool SpellMap::TileIsVisible", 1)[0]
        self.assertIn("if (enemy_turn_running)", cleanup)
        self.assertIn("RefreshEnemyAIGroupStats();", cleanup)
        route = MAP.split("bool SpellMap::UsesRoutedAIJoin(", 1)[1].split(
            "std::vector<int> SpellMap::BuildEnemyAIJoinDistances", 1)[0]
        self.assertIn("if (!u || !u->is_enemy || u->isDead())", route)
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// Does the defending SIDE", 1)[0]
        self.assertIn("RefreshEnemyAIGroupStats(*group);", step)
        self.assertIn("GetUnit(deferred.unit_id)", step)
        self.assertIn("group->order != deferred.order", step)
        self.assertIn("AIShouldRetryGroupAdvance(ai_group_retry_pass_started,", step)
        self.assertIn("ai_group_retry_pass_started = true;", step)
        self.assertIn("++group->phase_motion_revision;", step)
        self.assertIn("if (!ai_group_retry_pass_started && IsTacticalMovementTile(goal)", step)
        self.assertNotIn("PlanEnemyAIGroups();", step)
        prepare = MAP.split("void SpellMap::PrepareEnemyGroupWaypoints(", 1)[1].split(
            "bool SpellMap::MoveEnemyGroupFollower(", 1)[0]
        self.assertIn("group.phase_waypoint_objective.IsEqual(goal.x, goal.y)", prepare)
        self.assertIn("group.phase_waypoint_revision == group.phase_motion_revision", prepare)
        follower = MAP.split("bool SpellMap::MoveEnemyGroupFollower(", 1)[1].split(
            "bool SpellMap::MoveEnemyRandomly(", 1)[0]
        self.assertIn("MoveEnemyToRefuge(enemy, leader->coor)", follower)
        self.assertIn("if (index == 0)", follower)

    def test_defence_uses_real_fire_positions_and_keeps_anti_stall_exception(self):
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        defend = plan.split("auto defensive_order = [&]()", 1)[1].split(
            "const unsigned attack_order", 1)[0]
        self.assertIn("EnemyCanFireFromPosition(defender, target)", defend)
        self.assertIn("defender->GetMaxFireCount() <= 0", defend)
        self.assertIn("defender->GetWalkAP() > 0", defend)
        self.assertIn("AIChooseDefenceOrder(", defend)
        self.assertEqual(plan.count("SetGroupOrder(group, defensive_order(), target->id)"), 2)
        fire = MAP.split("bool SpellMap::EnemyCanFireFromPosition(", 1)[1].split(
            "void SpellMap::PrepareEnemyGroupWaypoints(", 1)[0]
        self.assertIn("CanUnitFireFromTerrain(enemy)", fire)
        self.assertIn("enemy->unit->canAttack(target->unit)", fire)
        self.assertIn("unit_view->CalcAttackRange(enemy, true)", fire)
        self.assertIn("enemy->attack_map[index] != 0", fire)
        self.assertNotRegex(fire, r"action_points\s*=(?!=)")
        mobile = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "case AIGroupOrder::MOBILE_DEFENCE:", 1)[1].split(
            "case AIGroupOrder::NONE:", 1)[0]
        self.assertIn("!EnemyCanFireFromPosition(enemy, GetUnit(group->target_unit_id))", mobile)
        self.assertIn("MoveEnemyToward(enemy, goal, true)", mobile)
        self.assertNotIn("dist > fire_range", mobile)

    def test_combat_position_preview_uses_weapon_ray_and_live_ap(self):
        movement = MAP.split("bool SpellMap::MoveEnemyToward(", 1)[1].split(
            "bool SpellMap::MoveEnemyToRefuge(", 1)[0]
        self.assertIn("EnemyCanFireFromPosition(enemy, combat_target)", movement)
        self.assertIn("unit_view->HasFiringLineFrom(enemy, pos, goal)", movement)
        self.assertIn("firing = firing_tile(advance);", movement)
        self.assertIn("enemy->GetFireCount(enemy->action_points - cost)", movement)
        self.assertIn("AIPreferCombatAdvance(rank, best_rank)", movement)
        self.assertIn("unit_range->FindPath(enemy, candidate.pos, enemy->action_points)", movement)
        self.assertIn("path_probes >= 12", movement)
        self.assertIn("require_shot_this_turn && !best_rank.shot_this_turn", movement)
        self.assertNotRegex(movement, r"(?:coor|action_points)\s*=(?!=)")
        entry = definition("bool SpellMap::ViewRange::HasFiringLineFrom(")
        preview = definition("bool SpellMap::ViewRange::HasSightOrFireLineFrom(")
        self.assertIn("HasSightOrFireLineFrom(unit, from, pos, true)", entry)
        self.assertNotRegex(entry, r"(?:coor|action_points|attack_map|is_visible)\s*=(?!=)")
        self.assertIn("AIPositionWithinWeaponRange(ref_pos, pos, unit->GetFireRange()", preview)
        self.assertIn("SpellUnitRec::FIRE_NOT_SLOPES", preview)
        self.assertIn("if (indirect)", preview)
        self.assertIn("GetUnitsViewTileCenter(ref_pos)", preview)
        self.assertIn("GetUnitsViewMask(", preview)
        self.assertNotRegex(preview, r"(?:coor|action_points|attack_map|is_visible)\s*=(?!=)")
        assault = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "case AIGroupOrder::MOVE_ATTACK:", 1)[1].split("case AIGroupOrder::MOBILE_DEFENCE:", 1)[0]
        self.assertIn("if (!moved && group->phase_leader_goal.IsSelected())", assault)
        self.assertIn("MoveEnemyToward(enemy, goal, true, true)", assault)

    def test_flight_and_offensive_special_actions_respect_group_order(self):
        flight = MAP.split("bool SpellMap::TryEnemyMagotarStance(", 1)[1].split(
            "bool SpellMap::EnemyTurnStep()", 1)[0]
        self.assertIn("enemy->unit->isActionTakeOff()", flight)
        self.assertIn("enemy->unit->isActionLand()", flight)
        self.assertNotIn("type != 48", flight)
        self.assertIn("nextType->action_params[2] != type", flight)
        self.assertIn("AIFlightPolicyForOrder(order, false)", flight)
        self.assertIn("AIFlightPolicy::Combat || may_engage", flight)
        self.assertIn("AIGroupTileDistance(enemy->coor, u->coor) < 12", flight)
        self.assertIn("AIFlightPolicyForOrder(order, observed != nullptr)", flight)
        self.assertIn("AIFlightAction(", flight)
        self.assertIn("if (!enemy->CanSpecAction())", flight)
        self.assertIn("if (!landing && !siteClearFor(enemy->coor, false))", flight)
        self.assertIn("group.phase_waypoints_prepared = true;", flight)
        self.assertIn("group.phase_leader_goal.Clear();", flight)
        self.assertIn("group.phase_follower_goal.Clear();", flight)
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// Does the defending SIDE currently see this tile?", 1)[0]
        self.assertLess(step.index("if (enemy->panic_turns == 1)"),
                        step.index("TryEnemyMagotarStance(enemy, *group)"))
        self.assertLess(step.index("AIGroupOrder::WAIT_CONTACT"),
                        step.index("TryEnemyMagotarStance(enemy, *group)"))
        self.assertIn("AIAllowOffensiveSpecial(static_cast<unsigned>(group->order))", step)
        self.assertIn("TryEnemyMoraleSpecialAction(enemy)", step)
        self.assertIn("SelectGroupAttackTarget(enemy, *group)", step)

    def test_retail_target_evaluator_uses_whole_score_not_healing_priority(self):
        selector = MAP.split("MapUnit* SpellMap::SelectGroupAttackTarget(", 1)[1].split(
            "bool SpellMap::MoveEnemyToward", 1)[0]
        self.assertNotIn("AITargetWeight", MAP)
        self.assertNotIn("AIGroupPairScore(", selector)
        for marker in ("effect.attack = enemy->GetAttack(target)", "effect.defence = target->GetDefence()",
                       "effect.target_next_ap = target->GetMaxAP()", "effect.target_ap_per_shot = target->GetAPperFire()",
                       "effect.ap_draining = enemy->unit->stealsActionPoints()", "retail::WeaponEffect(effect)",
                       "value.counterattack = target->GetAttack(enemy)", "value.nominal = target->unit->cnt",
                       "value.active = target->man", "value.wounded = target->wounded",
                       "value.damage = target->damage_remainder", "value.healing = target->healing",
                       "value.special_slot = target->spec_type == MapUnitType::SpecUnit",
                       "value.commander = target->is_commander || target->formation_commander_mask != 0",
                       "retail::TargetScore(base_effect, value)", "retail_target::BetterCandidate("):
            self.assertIn(marker, selector)
        self.assertLess(selector.index("if (!attackable(target))"), selector.index("const int score = target_score(target)"))
        self.assertLess(selector.index("for (int id : group.alliance_target_members)"),
                        selector.index("for (auto* target : units)"))
        self.assertIn("if (best)\n        return best;", selector)
        # Keep hit chance, movement allocation and group planning independent.
        combat = (SOURCE / "spell_units.cpp").read_text(encoding="utf-8")
        self.assertIn("HitModifier(healing, target->healing)", combat)
        movement = MAP.split("MapUnit* SpellMap::SelectAllianceMovementTarget(", 1)[1].split(
            "bool SpellMap::CanFormInitialEnemyAIGroup", 1)[0]
        self.assertNotIn("TargetScore", movement)
        self.assertNotIn("healing", movement)

    def test_retail_healing_fallback_preserves_order_and_retry_priority(self):
        step = MAP.split("bool SpellMap::EnemyTurnStep()", 1)[1].split(
            "// Does the defending SIDE currently see this tile?", 1)[0]
        self.assertLess(step.index("AIGroupOrder::WAIT_CONTACT"),
                        step.index("const auto try_idle_heal"))
        self.assertLess(step.index("StartAttack_NoHUD(enemy, attack_target)"),
                        step.index("const auto try_idle_heal"))
        self.assertIn("kamikaze || group->order == AIGroupOrder::SUICIDE_DEFENCE", step)
        self.assertIn("!enemy->CanHeal()", step)
        self.assertIn("const int recovered = enemy->Heal()", step)
        self.assertLess(step.index("if (moved)"), step.rindex("try_idle_heal();"))
        self.assertRegex(step, r"ai_deferred_advances.push_back\(\{[\s\S]*?"
                               r"\}\);\s*\}\s*else\s*try_idle_heal\(\);")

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
        reinforcement = attach.split("void SpellMap::EnsureEnemyAIGroups()", 1)[0]
        self.assertIn("CanFormInitialEnemyAIGroup(unit, mate, behavior)", reinforcement)
        self.assertIn("if (group.behavior != behavior)", reinforcement)
        self.assertIn("if (d < best_dist && CanFormInitialEnemyAIGroup(unit, mate, behavior))", reinforcement)
        self.assertIn("FindEnemyAIGroupForUnit(unit)", reinforcement)
        self.assertIn("best->unit_ids.push_back(unit->id)", reinforcement)
        self.assertIn("enemy_ai_groups.push_back(std::move(group))", reinforcement)

    def test_route_preview_never_changes_enemy_ap(self):
        movement = MAP.split("bool SpellMap::MoveEnemyToward(", 1)[1].split(
            "bool SpellMap::MoveEnemyRandomly(", 1)[0]
        self.assertIn("unit_range->FindPath(enemy, dest, 200000)", movement)
        self.assertIn("path[i].g_cost > enemy->action_points", movement)
        self.assertNotRegex(movement, r"action_points\s*=(?!=)")

    def test_normal_retreat_uses_a_reachable_leader_and_preserves_fallback(self):
        planner = MAP.split("// USTUP stores a friendly group as the destination.", 1)[1].split(
            "// DOS planner pass around 0x9a243", 1)[0]
        self.assertIn("if (group.behavior == MapUnitType::NormalUnit)", planner)
        self.assertIn("SelectAIRetreatRefuge(enemy_ai_groups,", planner)
        self.assertIn("other.strength <= group.strength || other.order == AIGroupOrder::SCOUT", planner)
        self.assertIn("GetAIGroupLeaderPosition(other)", planner)
        self.assertIn("FindSafePathToNeighbor(leader, goal,", planner)
        self.assertIn("spellcross_tactical::kAIRetreatRouteBudget", planner)
        self.assertIn("AIUnexposedRouteSteps(path,", planner)
        self.assertIn("ensure_retreat_threat();", planner)
        self.assertNotIn("FindPathToNeighbor(leader, goal, max_ap)", planner)
        self.assertIn("SetGroupOrder(group, defensive_order(), target->id)", planner)
        goal = MAP.split("MapXY SpellMap::ResolveEnemyGroupGoal", 1)[1].split(
            "MapUnit* SpellMap::SelectGroupAttackTarget", 1)[0]
        self.assertIn("group.order == AIGroupOrder::RETREAT && group.behavior == MapUnitType::NormalUnit", goal)
        self.assertIn("GetAIGroupLeaderPosition(*target_group)", goal)
        self.assertIn("GetAIGroupCenter(*target_group)", goal)

    def test_retreat_threat_map_uses_alliance_fire_maps_once_without_live_ap_changes(self):
        plan = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1].split(
            "MapXY SpellMap::ResolveEnemyGroupGoal", 1)[0]
        cache = plan.split("auto ensure_retreat_threat = [&]() {", 1)[1].split(
            "// First resolve groups which already have contact", 1)[0]
        self.assertIn("if (retreat_threat_ready)", cache)
        self.assertIn("retreat_threat = BuildEnemyRetreatThreat();", cache)
        build = MAP.split("std::vector<int> SpellMap::BuildEnemyRetreatThreat()", 1)[1].split(
            "void SpellMap::PlanEnemyAIGroups()", 1)[0]
        self.assertIn("std::vector<int> retreat_threat(tiles.size(), 0)", build)
        self.assertIn("shooter->is_enemy || shooter->isDead()", build)
        self.assertIn("shooter->GetMaxFireCount() <= 0", build)
        self.assertIn("unit_view->CalcAttackRange(shooter, true)", build)
        self.assertIn("AIAccumulateThreatCoverage(retreat_threat, shooter->attack_map)", build)
        self.assertNotIn("GetFireCount()", build)
        self.assertNotRegex(build, r"action_points\s*=(?!=)")
        self.assertNotIn("HasDirectSight", build)
        self.assertIn("AIUnexposedRouteSteps(path,", plan)
        self.assertIn("return index < retreat_threat.size() ? retreat_threat[index] : -1;", plan)

    def test_retreat_executes_the_same_approach_using_live_ap(self):
        approach = definition("vector<AStarNode> SpellMap::MoveRange::FindPathToNeighbor(")
        self.assertIn("FindPathInternal(unit, target, max_ap, false, spellcross_tactical::kAIGroupApproachRadius)",
                      approach)
        move = MAP.split("bool SpellMap::MoveEnemyToRefuge(", 1)[1].split(
            "bool SpellMap::MoveEnemyRandomly(", 1)[0]
        self.assertIn("unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget)", move)
        self.assertIn("path[i].g_cost <= enemy->action_points", move)
        self.assertNotRegex(move, r"action_points\s*=(?!=)")
        self.assertIn("? MoveEnemyToSafeRefuge(enemy, goal) : MoveEnemyToward(enemy, goal, false)", MAP)

    def test_retreat_search_filters_exposure_and_executes_exact_safe_prefix(self):
        search = definition("vector<AStarNode> SpellMap::MoveRange::FindPathInternal(")
        self.assertIn("threat->size() != map->tiles.size()", search)
        self.assertIn("AIThreatTileClear(*threat, map->ConvXY(unit->coor))", search)
        self.assertIn("AIThreatTileClear(*threat, n_idx)", search)
        self.assertLess(search.index("AIThreatTileClear(*threat, n_idx)"),
                        search.index("AStarNode* neighbor_node"))
        move = MAP.split("bool SpellMap::MoveEnemyToSafeRefuge(", 1)[1].split(
            "// Test the nominal current firing position", 1)[0]
        self.assertIn("BuildEnemyRetreatThreat()", move)
        self.assertIn("FindSafePathToNeighbor(enemy, goal,", move)
        self.assertIn("path[end].g_cost <= enemy->action_points", move)
        self.assertIn("path.resize(end);", move)
        self.assertIn("StartMoveOnPreparedPath(enemy, path)", move)
        self.assertNotIn("StartMove_NoRangeCheck", move)
        prepared = MAP.split("bool SpellMap::StartMoveOnPreparedPath(", 1)[1].split(
            "bool SpellMap::StartAttack_NoHUD", 1)[0]
        self.assertIn("path.back().g_cost > unit->action_points", prepared)
        self.assertIn("unit->move_nodes.assign(path.begin() + 1, path.end())", prepared)
        self.assertNotIn("FindPath(", prepared)

    def test_advance_fallback_and_endpoint_history_are_phase_local(self):
        move = MAP.split("bool SpellMap::MoveEnemyToward(", 1)[1].split(
            "bool SpellMap::MoveEnemyToRefuge(", 1)[0]
        self.assertIn("ai_advance_unit_id != enemy->id", move)
        self.assertIn("!ai_advance_goal.IsEqual(goal.x, goal.y)", move)
        self.assertIn("AIHasVisitedAdvance(ai_advance_visited, advance)", move)
        self.assertIn("FindPathToward(enemy, goal,", move)
        self.assertIn("path.back().pos.Distance(goal) < enemy->coor.Distance(goal)", move)
        self.assertIn("best_path.assign(path.begin(), path.begin() + last_step + 1)", move)
        self.assertIn("StartMoveOnPreparedPath(enemy, best_path)", move)
        self.assertIn("ai_advance_visited.push_back(best_advance)", move)
        turn = MAP.split("void SpellMap::StartEnemyTurn()", 1)[1].split(
            "void SpellMap::EndEnemyTurn()", 1)[0]
        self.assertIn("ai_advance_visited.clear()", turn)

    def test_normal_retreat_cannot_complete_by_group_centres_or_replan_after_arrival(self):
        planning = MAP.split("void SpellMap::PlanEnemyAIGroups()", 1)[1]
        legacy, active = planning.split("// First resolve groups which already have contact", 1)
        self.assertIn("(g.order != AIGroupOrder::RETREAT || g.behavior == MapUnitType::NormalUnit)", legacy)
        active = active.split("if (group.order == AIGroupOrder::RETREAT && group.behavior == MapUnitType::NormalUnit)",
                              1)[1].split("// Fixed mission-start orders", 1)[0]
        self.assertIn("const MapXY from = GetAIGroupLeaderPosition(group);", active)
        self.assertIn("GetAIGroupLeaderPosition(*refuge)", active)
        self.assertIn("GetAIRetreatProgress(", active)
        self.assertRegex(active, r"AIRetreatProgress::Arrived\)\s*\{\s*"
                                 r"SetGroupOrder\(group, AIGroupOrder::STATIC_DEFENCE, group.target_unit_id\);"
                                 r"\s*continue;")
        self.assertRegex(active, r"AIRetreatProgress::InProgress\)\s*continue;")
        self.assertIn("SetGroupOrder(group, AIGroupOrder::NONE, group.target_unit_id);", active)
        self.assertRegex(planning, r"if \(already_at_refuge\)\s*\{\s*"
                                   r"SetGroupOrder\(group, AIGroupOrder::STATIC_DEFENCE, target->id\);"
                                   r"\s*\}\s*else if \(refuge\)")


if __name__ == "__main__":
    unittest.main()
