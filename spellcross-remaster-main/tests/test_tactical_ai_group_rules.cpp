//=============================================================================
// Spellcross Reloaded
// https://github.com/luboshorak/spellcross-reloaded
// CPAL-1.0 applies only to designated project-owned contributions.
// Previously granted MIT and third-party rights remain in force.
//=============================================================================
/*
 * The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
 * Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
 * The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
 * The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
 * Contributor: see docs/legal/AUTHORS.md and the Git history.
 * SPDX-License-Identifier: CPAL-1.0
 * Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.
 */

#include "../source/tactical_ai_group_rules.h"
#include "../source/tactical_navigation_rules.h"

#include <cmath>
#include <iostream>

using namespace spellcross_tactical;

static_assert(AIOrderRequiresAllianceTarget(2));
static_assert(AIOrderRequiresAllianceTarget(3));
static_assert(AIOrderRequiresAllianceTarget(9));
static_assert(AIOrderRequiresAllianceTarget(11));
static_assert(!AIOrderRequiresAllianceTarget(7));
static_assert(!AIOrderRequiresAllianceTarget(8));
static_assert(!AIOrderRequiresAllianceTarget(10));
static_assert(!AIOrderRequiresAllianceTarget(12));
static_assert(!AIOrderRequiresAllianceTarget(13));
static_assert(!AIOrderRequiresAllianceTarget(14));
static_assert(AIValidateAttackOrder(2, true) == AIAttackOrderLifecycle::Keep);
static_assert(AIValidateAttackOrder(3, true) == AIAttackOrderLifecycle::Keep);
static_assert(AIValidateAttackOrder(2, false) == AIAttackOrderLifecycle::Release);
static_assert(AIValidateAttackOrder(3, false) == AIAttackOrderLifecycle::Release);
static_assert(AIValidateAttackOrder(9, false) == AIAttackOrderLifecycle::Release);
static_assert(AIValidateAttackOrder(11, false) == AIAttackOrderLifecycle::Release);
static_assert(AIValidateAttackOrder(9, true) == AIAttackOrderLifecycle::Ordinary);
static_assert(AIValidateAttackOrder(11, true) == AIAttackOrderLifecycle::Ordinary);
static_assert(AIValidateAttackOrder(8, false) == AIAttackOrderLifecycle::Ordinary);
static_assert(AIValidateAttackOrder(10, false) == AIAttackOrderLifecycle::Ordinary);
static_assert(AIValidateAttackOrder(13, false) == AIAttackOrderLifecycle::Ordinary);
static_assert(AIValidateAttackOrder(14, false) == AIAttackOrderLifecycle::Ordinary);
static_assert(AIContactAttackOrder(0.79) == 0);
static_assert(AIContactAttackOrder(0.8) == 0);
static_assert(AIContactAttackOrder(0.80001) == 3);
static_assert(AIContactAttackOrder(1.2) == 3);
static_assert(AIContactAttackOrder(1.20001) == 2);
// DOS stores the computed ratio as a float, then compares it to
// double thresholds. Retain the same promotion at that boundary.
static_assert(AIContactAttackOrder(static_cast<double>(0.8f)) == 3);
static_assert(AIContactAttackOrder(static_cast<double>(1.2f)) == 2);

static_assert(AISelectGroupWaypoints(20, 4, true).leader == 4);
static_assert(AISelectGroupWaypoints(20, 4, true).followers == 8);
static_assert(AISelectGroupWaypoints(20, 4, false).followers == 7);
static_assert(AISelectGroupWaypoints(3, 10, true).leader == 2);
static_assert(AISelectGroupWaypoints(3, 10, true).followers == 2);
static_assert(AISelectGroupWaypoints(0, 4, true).leader == 0);
static_assert(AISelectGroupWaypoints(10, 0, true).followers == 0);

static_assert(AIChooseDefenceOrder(true, true) == 4);
static_assert(AIChooseDefenceOrder(true, false) == 4);
static_assert(AIChooseDefenceOrder(false, false) == 4);
static_assert(AIChooseDefenceOrder(false, true) == 5);
static_assert(AIOrderUsesSharedWaypoints(7));
static_assert(AIOrderUsesSharedWaypoints(10));
static_assert(AIOrderUsesSharedWaypoints(11));
static_assert(AIOrderUsesSharedWaypoints(14));
static_assert(!AIOrderUsesSharedWaypoints(2));
static_assert(!AIOrderUsesSharedWaypoints(3));
static_assert(!AIOrderUsesSharedWaypoints(5));
static_assert(!AIOrderUsesSharedWaypoints(8));
static_assert(AIOrderUsesAttackWaypoints(11));
static_assert(AIOrderUsesAttackWaypoints(14));
static_assert(!AIOrderUsesAttackWaypoints(10));
static_assert(!AIOrderUsesAttackWaypoints(7));
static_assert(!AIOrderUsesAttackWaypoints(3));
static_assert(AIOrderLeaderFirst(1));
static_assert(AIOrderLeaderFirst(7));
static_assert(AIOrderLeaderFirst(8));
static_assert(AIOrderLeaderFirst(10));
static_assert(AIOrderLeaderFirst(11));
static_assert(AIOrderLeaderFirst(14));
static_assert(!AIOrderLeaderFirst(0));
static_assert(!AIOrderLeaderFirst(2));
static_assert(!AIOrderLeaderFirst(3));
static_assert(!AIOrderLeaderFirst(4));
static_assert(!AIOrderLeaderFirst(5));
static_assert(!AIOrderLeaderFirst(6));
static_assert(!AIOrderLeaderFirst(9));
static_assert(!AIOrderLeaderFirst(12));
static_assert(!AIOrderLeaderFirst(13));
static_assert(AIJoinLeaderMovementAP(4, 7, 70, 70) == 28);
static_assert(AIJoinLeaderMovementAP(4, 7, 70, 63) == 21);
static_assert(AIJoinLeaderMovementAP(4, 7, 70, 42) == 0);
static_assert(AIJoinLeaderMovementAP(4, 7, 70, 30) == 0);
static_assert(AIJoinLeaderMovementAP(4, 7, 21, 14) == 14);
static_assert(AIJoinLeaderMovementAP(0, 7, 70, 70) == 0);
static_assert(AIJoinLeaderMovementAP(4, 0, 70, 70) == 0);
static_assert(AIJoinLeaderMovementAP(4, 7, 70, 0) == 0);
static_assert(AIEligiblePrincipal(true, false, true));
static_assert(!AIEligiblePrincipal(true, true, true));
static_assert(!AIEligiblePrincipal(false, false, true));
static_assert(AIEligiblePrincipal(false, false, false));
static_assert(!AIEligiblePrincipal(false, true, false));
static_assert(AICompanyPower(10, 20, 30) == 110);
static_assert(AICompanyPower(20, 0, 0) < AICompanyPower(0, 11, 0));
static_assert(AICompanyPower(0, 0, 0) == 0);
static_assert(AIGroupLeaderPriority(0x20) == 0); // ordinary armoured vehicle
static_assert(AIGroupLeaderPriority(0x12) == 2); // walking infantry
static_assert(AIGroupLeaderPriority(0x28) == 2); // hover
static_assert(AIGroupLeaderPriority(0x2a) == 3); // combined movement
static_assert(AIGroupLeaderPriority(0x04) == 4); // flight
static_assert(AIGroupLeaderPriority(0x86) == 0); // default DOS mode
static_assert(AIUseKamikaze(1, 8, true));
static_assert(!AIUseKamikaze(1, 8, false));
static_assert(AIUseKamikaze(1, 2, false));
static_assert(AIUseKamikaze(15, 2, false));
static_assert(!AIUseKamikaze(2, 3, true));
static_assert(!AIUseKamikaze(0, 0, true));
static_assert(AIPreferSoleGroupTarget(90, 60, 0.81));
static_assert(!AIPreferSoleGroupTarget(90, 60, 0.8));
static_assert(!AIPreferSoleGroupTarget(90, 100, 2.0));

static_assert(AIBaseTilesPerTurn(49, 7) == 7);
static_assert(AIBaseTilesPerTurn(49, 6) == 8);
static_assert(AIBaseTilesPerTurn(6, 7) == 0);
static_assert(AIBaseTilesPerTurn(49, 0) == 0);
static_assert(AIBaseTilesPerTurn(-7, 7) == 0);

static_assert(AICompanyStrengthFraction(1, 10) == 0.5);
static_assert(AICompanyStrengthFraction(5, 10) == 0.5);
static_assert(AICompanyStrengthFraction(8, 10) == 0.8);
static_assert(AICompanyStrengthFraction(20, 10) == 1.0);
static_assert(AICompanyStrengthFraction(1, 0) == 1.0);

static_assert(AIGroupStrengthRatio(20.0, 20.0, 10, 1) == 10.0);
static_assert(AIGroupStrengthRatio(20.0, 20.0, 1, 10) == 1.0);
static_assert(AIGroupStrengthRatio(12.0, 8.0, 2, 2) == 1.5);
static_assert(AIGroupStrengthRatio(0.0, 0.0, 4, 1) == 0.0);
static_assert(AIGroupPairScore(0, 0) == 0);
static_assert(AIGroupPairScore(10, 10) == 16);
static_assert(AIGroupPairScore(17, 10) == 37);
static_assert(AIGroupPairScore(24, 10) == 100);
static_assert(AIGroupPairScore(1, 25) == 4);
static_assert(AIGroupPairScore(1, 25, true) == 11);
static_assert(AIGroupPairScore(10, 10, true) == 26);
static_assert(AIGroupPairScore(25, 10, true) == 100);
static_assert(AIAllianceCompanyFraction(1, 1, 0) == 1.0f);
static_assert(AIAllianceCompanyFraction(1, 1, 750) == 0.5f);
static_assert(AIAllianceCompanyFraction(8, 10, 999) == 0.8f);
static_assert(AIAlliancePairContribution(37, 0.5f) == 18);
static_assert(AIAlliancePairContribution(4, 0.5f) == 2);
static_assert(AIAlliancePairContribution(0, 0.8f) == 0);
static_assert(AIAlternateFormContribution(20, 12) == 8);
static_assert(AIAlternateFormContribution(0, 0) == 0);
static_assert(AIAlternateFormContribution(12, 20) == 0);
static_assert(AIGroupStrengthRatio(0.0, 2.0, 4, 1) == 0.0);
static_assert(AIGroupStrengthRatio(2.0, 0.0, 1, 4) == 2.0);
static_assert(AIGroupStrengthRatio(0.0, 0.0, 0, 4) == 1.0);
static_assert(AIGroupStrengthRatio(0.0, 0.0, 4, 0) == 1.0);

static_assert(!IsMovementTerrainPassable(0x90, false, false, false)); // vehicle in forest
static_assert(IsMovementTerrainPassable(0x90, false, false, true));   // infantry
static_assert(IsMovementTerrainPassable(0x70, false, false, false));  // bridge
static_assert(!IsMovementTerrainPassable(0x60, false, false, true));  // water
static_assert(IsMovementTerrainPassable(0x60, true, false, false));   // hover
static_assert(IsMovementTerrainPassable(0x60, false, true, false));   // air/teleport

static bool TestShortRoutes()
{
    auto neighbor = [](MapXY p, int dir) {
        switch (dir)
        {
        case 0: return MapXY(p.x + 1, p.y);
        case 1: return MapXY(p.x - 1, p.y);
        case 2: return MapXY(p.x, p.y + 1);
        case 3: return MapXY(p.x, p.y - 1);
        default: return MapXY{};
        }
    };
    auto open = [](MapXY p) { return p.x < 10 && p.y < 10; };
    auto wall = [&](MapXY p) { return open(p) && p.x != 3; };
    auto gap_at = [&](int row) {
        return [&, row](MapXY p) { return open(p) && (p.x != 3 || p.y == row); };
    };
    auto double_y = [](MapXY p, int dir) {
        return dir == 0 ? MapXY(p.x, p.y + 2) : MapXY{};
    };
    auto tall = [](MapXY p) { return p.x < 10 && p.y < 25; };

    return HasShortAIGroupRoute({0, 2}, {5, 2}, neighbor, open) &&   // exactly five steps
        !HasShortAIGroupRoute({0, 2}, {6, 2}, neighbor, open) &&
        !HasShortAIGroupRoute({2, 2}, {4, 2}, neighbor, wall) &&    // close but separated
        HasShortAIGroupRoute({2, 2}, {4, 2}, neighbor, gap_at(3)) && // four-step detour
        !HasShortAIGroupRoute({2, 2}, {4, 2}, neighbor, gap_at(4)) && // six-step detour
        !HasShortAIGroupRoute({3, 2}, {4, 2}, neighbor, wall) &&    // impassable endpoint
        !HasShortAIGroupRoute({0, 2}, {-1, 2}, neighbor, open) &&  // off the map
        HasShortAIGroupRoute({0, 0}, {0, 10}, double_y, tall) &&    // staggered y edges
        !HasShortAIGroupRoute({0, 0}, {0, 12}, double_y, tall);
}

static bool TestRetreatRefugeSelection()
{
    const std::array candidates{-1, 35, 12, 12, 18};
    const auto best = SelectAIRetreatRefuge(candidates, [](int cost, int budget) {
        return cost <= budget ? cost : -1;
    });
    if (best != candidates.begin() + 2)
        return false; // blocked candidate skipped, cheapest route wins, tie is stable

    const std::array blocked{-1, -1};
    if (SelectAIRetreatRefuge(blocked, [](int cost, int) { return cost; }) != blocked.end())
        return false;

    const std::array near{7, 0, 5};
    int probes = 0;
    const auto already_near = SelectAIRetreatRefuge(near, [&](int cost, int budget) {
        ++probes;
        if (probes == 2 && budget != 7)
            return -1; // candidate route searches reuse the incumbent bound
        return cost;
    });
    return already_near == near.begin() + 1 && probes == 2;
}

static bool TestRetreatThreatCoverage()
{
    std::vector<int> threat(7, 0);
    AIAccumulateThreatCoverage(threat, {0, 5, 6, 0, 0, 0, 0});
    AIAccumulateThreatCoverage(threat, {0, 0, 5, 0, 0, 0, 0});
    AIAccumulateThreatCoverage(threat, {5}); // incompatible mask ignored
    if (threat != std::vector<int>{0, 1, 2, 0, 0, 0, 0})
        return false;
    const auto exposure = [&](int tile) {
        return tile >= 0 && static_cast<std::size_t>(tile) < threat.size() ? threat[tile] : -1;
    };
    const std::array<std::vector<int>, 5> candidates{{
        {0, 1},         // short but under fire
        {0, 3, 4, 5},   // safe detour
        {0, 3, 4},      // shorter safe route
        {0, 6, 5},      // equal safe route: keep first
        {}              // no route
    }};
    const auto best = SelectAIRetreatRefuge(candidates,
        [&](const auto& path, int) { return AIUnexposedRouteSteps(path, exposure); });
    return best == candidates.begin() + 2 &&
        AIUnexposedRouteSteps(std::vector<int>{0, 2}, exposure) == -1 &&
        AIUnexposedRouteSteps(std::vector<int>{1, 3}, exposure) == -1 &&
        AIUnexposedRouteSteps(std::vector<int>{0, 7}, exposure) == -1 &&
        AIUnexposedRouteSteps(std::vector<int>{0, 3}, exposure) == 1 &&
        AIUnexposedRouteSteps(std::vector<int>{0}, exposure) == -1 &&
        AIUnexposedRouteSteps(std::vector<int>{}, exposure) == -1;
}

static bool TestRetreatProgress()
{
    const MapXY refuge(5, 4);
    // Inside the former six-tile completion band, but not next to the
    // refuge. A route may detour around a river, or be blocked completely.
    const MapXY across_river(2, 4);
    if (GetAIRetreatProgress(across_river, refuge, [] { return true; }) != AIRetreatProgress::InProgress ||
        GetAIRetreatProgress(across_river, refuge, [] { return false; }) != AIRetreatProgress::Replan)
        return false;

    int route_probes = 0;
    auto unexpected_probe = [&] { ++route_probes; return false; };
    return GetAIRetreatProgress({4, 4}, refuge, unexpected_probe) == AIRetreatProgress::Arrived &&
        GetAIRetreatProgress(refuge, refuge, unexpected_probe) == AIRetreatProgress::Arrived &&
        GetAIRetreatProgress(across_river, {}, unexpected_probe) == AIRetreatProgress::Replan &&
        GetAIRetreatProgress({}, refuge, unexpected_probe) == AIRetreatProgress::Replan &&
        route_probes == 0;
}

static bool TestJoinRoutes()
{
    auto neighbor = [](MapXY p, int dir) {
        switch (dir)
        {
        case 0: return MapXY(p.x + 1, p.y);
        case 1: return MapXY(p.x - 1, p.y);
        case 2: return MapXY(p.x, p.y + 1);
        case 3: return MapXY(p.x, p.y - 1);
        default: return MapXY{};
        }
    };
    const MapXY from(2, 1), across(4, 1), farther(2, 4);
    auto wall = [](MapXY p) { return p.x != 3; };
    auto bridge = [](MapXY p) { return p.x != 3 || p.y == 8; };
    const auto blocked = BuildAIJoinDistances(from, 10, 10, neighbor, wall);
    const auto detour = BuildAIJoinDistances(from, 10, 10, neighbor, bridge);
    const int across_steps = AIJoinApproachSteps(detour, 10, 10, across, neighbor);
    const int nearer_route = AIJoinApproachSteps(detour, 10, 10, farther, neighbor);
    return AITacticalPostSteps(blocked, 10, 10, across) == -1 &&
        AITacticalPostSteps(detour, 10, 10, across) > AITacticalPostSteps(detour, 10, 10, farther) &&
        AITacticalPostSteps(detour, 10, 10, from) == 0 &&
        AITacticalPostSteps(detour, 10, 10, {-1, 0}) == -1 &&
        AITacticalPostSteps(detour, 10, 10, {10, 0}) == -1 &&
        AIJoinApproachSteps(blocked, 10, 10, across, neighbor) == -1 &&
        across_steps > nearer_route && nearer_route == 2 &&
        AIJoinApproachSteps(detour, 10, 10, {2, 2}, neighbor) == 0 &&
        AIJoinApproachSteps(detour, 10, 10, {-1, 0}, neighbor) == -1 &&
        AIJoinPairSteps(-1, -1) == -1 && AIJoinPairSteps(-1, 8) == 8 &&
        AIJoinPairSteps(10, -1) == 10 && AIJoinPairSteps(12, 5) == 5 &&
        !HasReachedAIGroupApproach(from, across) &&
        HasReachedAIGroupApproach(from, {2, 2});
}

static bool TestSharedGroupWaypoints()
{
    const MapXY leader(8, 8);
    // Staggered metric: horizontal and vertical steps are distinct.
    if (AIGroupTileDistance(leader, {8, 8}) != 0 ||
        AIGroupTileDistance(leader, {8, 10}) != 1 ||
        AIGroupTileDistance(leader, {9, 8}) != 1 ||
        AIGroupTileDistance({8, 8}, {8, 9}) != 1 ||
        AIGroupTileDistance({9, 8}, {8, 9}) != 2 ||
        AIGroupTileDistance({8, 9}, {9, 8}) != 2)
        return false;
    struct Step { MapXY pos; int ap; };
    const std::vector<Step> path{
        {{5, 8}, 0}, {{6, 8}, 7}, {{10, 8}, 14}, {{13, 8}, 21}, {{14, 8}, 28}
    };
    auto pos = [](const Step& step) { return step.pos; };
    auto ap = [](const Step& step) { return step.ap; };
    return AISelectFollowerAdvance(path, leader, 28, true, pos, ap) == 3 &&
        AISelectFollowerAdvance(path, leader, 28, false, pos, ap) == 2 &&
        AISelectFollowerAdvance(path, leader, 10, true, pos, ap) == 1 &&
        AISelectFollowerAdvance(path, leader, 0, false, pos, ap) == 0 &&
        AISelectFollowerAdvance(path, {30, 8}, 28, true, pos, ap) == -1 &&
        AISelectFollowerAdvance(std::vector<Step>{}, leader, 28, true, pos, ap) == -1 &&
        AISelectFollowerAdvance(path, {}, 28, true, pos, ap) == -1;
}

static bool TestAttackOrderTerrainSeparation()
{
    constexpr int width = 8, height = 8;
    const MapXY goal(6, 4);
    std::vector<int> separated(width * height, -1);
    separated[4 * width + 1] = 0;
    separated[4 * width + 2] = 1;
    const auto flat = [](MapXY) { return 0; };
    const auto hill = [](MapXY pos) { return pos.x == 2 ? 5 : 0; };
    auto bridge = separated;
    bridge[4 * width + 5] = 20; // a long but reachable detour
    return !AIHasPotentialFireTile(separated, width, height, goal, 2, flat) &&
        AIHasPotentialFireTile(separated, width, height, goal, 6, flat) &&
        AIHasPotentialFireTile(separated, width, height, goal, 2, hill) &&
        !AIHasPotentialFireTile(separated, width, height, goal, 1, hill) &&
        AIHasPotentialFireTile(bridge, width, height, goal, 1, flat) &&
        AIHasPotentialFireTile({}, width, height, goal, 1, flat) &&
        AIWithinPotentialFireRange({5, 4}, goal, 1, 0, 0);
}

static bool TestCombatPositionSelection()
{
    const MapXY goal(6, 4);
    // Neighboring melee position, artillery dead zone and elevation bonus.
    if (!AIPositionWithinWeaponRange({5, 4}, goal, 1, 0, 0, false) ||
        AIPositionWithinWeaponRange({5, 4}, goal, 6, 0, 0, true) ||
        AIPositionWithinWeaponRange({4, 4}, goal, 2, 0, 0, false) ||
        !AIPositionWithinWeaponRange({4, 4}, goal, 2, 2, 0, false) ||
        AIPositionWithinWeaponRange({4, 4}, goal, 1, 5, 0, false) ||
        !AIPositionWithinWeaponRange({3, 4}, goal, 6, 0, 0, true) ||
        AIPositionWithinWeaponRange(goal, goal, 6, 0, 0, false))
        return false;

    const AICombatAdvanceRank blocked_near{false, false, 1.0, 4};
    const AICombatAdvanceRank legal_no_shot{true, false, 4.0, 20};
    const AICombatAdvanceRank legal_shot{true, true, 5.0, 10};
    const AICombatAdvanceRank cheaper_shot{true, true, 6.0, 8};
    return AIPreferCombatAdvance(legal_no_shot, blocked_near) &&
        AIPreferCombatAdvance(legal_shot, legal_no_shot) &&
        AIPreferCombatAdvance(cheaper_shot, legal_shot) &&
        !AIPreferCombatAdvance(blocked_near, legal_shot) &&
        !AIPreferCombatAdvance(legal_shot, cheaper_shot) &&
        !AIPreferCombatAdvance(legal_shot, legal_shot);
}

static bool TestSafeRetreatAndAdvanceHistory()
{
    // A direct shortcut is exposed, but a longer zero-threat detour exists.
    const std::vector<int> threat{0, 1, 0, 0, 0, 0, 0, 0, 0};
    auto neighbor = [](MapXY p, int dir) {
        switch (dir)
        {
        case 0: return MapXY(p.x + 1, p.y);
        case 1: return MapXY(p.x - 1, p.y);
        case 2: return MapXY(p.x, p.y + 1);
        case 3: return MapXY(p.x, p.y - 1);
        default: return MapXY();
        }
    };
    const auto safe = BuildAIJoinDistances({0, 0}, 3, 3, neighbor,
        [&](MapXY p) {
            return AIThreatTileClear(threat, static_cast<std::size_t>(p.y) * 3 + p.x);
        });
    if (AITacticalPostSteps(safe, 3, 3, {2, 0}) != 4 ||
        AIThreatTileClear(threat, 1) || AIThreatTileClear(threat, 99) ||
        AIThreatTileClear({}, 0))
        return false;

    const std::vector<MapXY> visited{{1, 2}, {2, 3}};
    return AIHasVisitedAdvance(visited, {1, 2}) &&
        AIHasVisitedAdvance(visited, {2, 3}) &&
        !AIHasVisitedAdvance(visited, {2, 2}) &&
        !AIHasVisitedAdvance({}, {1, 2});
}

static bool TestGroupColumnOrderAndRetry()
{
    const std::vector<int> members{9, 3, 5, 6, 8};
    auto roster = AIGroupExecutionRoster(members, 5, 7);
    auto distance = [](int uid) {
        switch (uid)
        {
        case 5: return 100; // leader remains first despite being farther away
        case 3: return 2;
        case 8: return 2; // stable tie with 3
        case 6: return 4;
        default: return 8;
        }
    };
    AISortGroupFollowers(roster, 5, distance);
    return roster == std::vector<int>{5, 3, 8, 6, 9} &&
        members == std::vector<int>{9, 3, 5, 6, 8} &&
        AIShouldRetryGroupAdvance(false, 2, 3) &&
        !AIShouldRetryGroupAdvance(false, 2, 2) &&
        !AIShouldRetryGroupAdvance(true, 2, 3);
}

static bool TestAllianceTargetIdentity()
{
    const std::vector<int> old{10, 11, 12, 13};
    // Representative dies: retain the surviving cohort, not an unrelated cluster.
    if (AISelectAllianceTargetCluster(old, 10, {{90, 91}, {11, 12, 13}}) != 1 ||
        AISelectAllianceTargetCluster(old, 10, {{10}, {11, 12, 13}}) != 1 ||
        AISelectAllianceTargetCluster(old, 10, {{12, 13}, {10, 11}}) != 1 ||
        AISelectAllianceTargetCluster(old, 10, {{12}, {11}}) != 1 ||
        AISelectAllianceTargetCluster(old, 10, {{91, 92}}) != -1 ||
        AISelectAllianceTargetCluster(old, 10, {{91}, {10, 11, 12, 13, 90}}) != 1 ||
        AISelectAllianceTargetCluster({}, 10, {{11, 12}, {10, 13}}) != 1 ||
        AISelectAllianceTargetCluster({}, 10, {{11, 12}}) != -1)
        return false;
    return AIOrderTracksAllianceGroup(2) && AIOrderTracksAllianceGroup(3) &&
        AIOrderTracksAllianceGroup(11) && AIOrderTracksAllianceGroup(14) &&
        !AIOrderTracksAllianceGroup(7) && !AIOrderTracksAllianceGroup(8);
}

static bool TestContactMemory()
{
    AIContactMemory memory;
    if (memory.Known() || memory.HasPosition())
        return false;
    memory.Observe({2, 3});
    if (memory.recent != 2 || memory.remembered != 10 ||
        !memory.Known() || !memory.last_position.IsEqual(2, 3))
        return false;
    memory.Age();
    if (!memory.Known() || memory.recent != 1 || memory.remembered != 9)
        return false;
    memory.Age();
    if (memory.Known() || !memory.HasPosition() || memory.remembered != 8)
        return false;
    // Incoming fire refreshes a position, not the short visibility flag.
    memory.Observe({4, 5}, false);
    if (memory.Known() || memory.remembered != 10 || !memory.last_position.IsEqual(4, 5))
        return false;
    for (int i = 0; i < 10; ++i)
        memory.Age();
    if (memory.Known() || memory.HasPosition() || memory.last_position.IsSelected())
        return false;
    memory.Age();
    memory.Observe({6, 7});
    return memory.Known() && memory.HasPosition() && memory.recent == 2 &&
        memory.remembered == 10 && memory.last_position.IsEqual(6, 7);
}

static bool TestPartialAlliancePowerAndScoutFrontier()
{
    const int average = AIUnknownCompanyAverage(31, 2);
    if (average != 15 || AIUnknownCompanyAverage(0, 0) != 0 ||
        AIEstimatedAlliancePower(60, 3, 1, average) != 90 ||
        AIEstimatedAlliancePower(0, 2, 0, average) != 30 ||
        AIEstimatedAlliancePower(75, 2, 2, average) != 75)
        return false;
    // Unreachable groups do not consume claims; reuse only after all
    // reachable groups have been visited.
    if (AIChooseScoutGroup({{false, false}, {true, true}, {true, false}}) != 2 ||
        AIChooseScoutGroup({{false, false}, {true, true}, {true, true}}) != 1 ||
        AIChooseScoutGroup({{false, false}}) != -1)
        return false;
    const auto frontier = AIScoutFrontier({{1, 0}, {2, 0}, {3, 0}, {4, 0}}, {0, 0});
    if (frontier.size() != 2 || !frontier[0].IsEqual(3, 0) || !frontier[1].IsEqual(4, 0) ||
        !AIScoutFrontier({{0, 0}}, {0, 0}).empty())
        return false;
    std::vector<MapXY> many(60, MapXY(4, 0));
    return AIScoutFrontier(many, {0, 0}).size() == 50;
}

static bool TestAIIntegrationContracts()
{
    if (!AIIsKnownFiringObjective(true, {2, 3}, {2, 3}) ||
        AIIsKnownFiringObjective(false, {2, 3}, {2, 3}) ||
        AIIsKnownFiringObjective(true, {2, 3}, {2, 4}) ||
        AIIsKnownFiringObjective(true, {}, {}) ||
        AILandingMovementBudget(30, 12) != 18 ||
        AILandingMovementBudget(12, 12) != 0 ||
        AILandingMovementBudget(11, 12) != -1 ||
        AILandingMovementBudget(20, -1) != -1)
        return false;
    for (unsigned order = 0; order < 15; ++order)
    {
        if (AILateAttackAllowed(order, false) != (order != 12 && order != 13) ||
            AILateAttackAllowed(order, true) != (order != 12) ||
            AIOrderAllowsLandingRelocation(order) != (order != 4 && order != 12 && order != 13))
            return false;
    }
    return true;
}

int main()
{
    if (!TestAIIntegrationContracts())
    {
        std::cerr << "Unexpected tactical AI integration contract.\n";
        return 1;
    }
    if (!TestPartialAlliancePowerAndScoutFrontier())
    {
        std::cerr << "Unexpected partial Alliance power or scout frontier.\n";
        return 1;
    }
    if (!TestContactMemory())
    {
        std::cerr << "Unexpected Alliance contact memory lifecycle.\n";
        return 1;
    }
    if (!TestAllianceTargetIdentity())
    {
        std::cerr << "Unexpected Alliance target cohort identity.\n";
        return 1;
    }
    if (!TestGroupColumnOrderAndRetry())
    {
        std::cerr << "Unexpected group column order / retry result.\n";
        return 1;
    }
    if (!TestSafeRetreatAndAdvanceHistory())
    {
        std::cerr << "Unexpected safe retreat / advance history result.\n";
        return 1;
    }
    if (!TestCombatPositionSelection())
    {
        std::cerr << "Unexpected combat firing-position selection.\n";
        return 1;
    }
    if (!TestAttackOrderTerrainSeparation())
    {
        std::cerr << "Unexpected attack order terrain-separation result.\n";
        return 1;
    }
    if (!TestSharedGroupWaypoints())
    {
        std::cerr << "Unexpected shared AI group movement waypoint.\n";
        return 1;
    }
    const std::vector<int> roster{9, 3, 5, 6};
    const std::vector<int> leader_first{5, 9, 3, 6};
    if (AIGroupExecutionRoster(roster, 5, 7) != leader_first ||
        AIGroupExecutionRoster(roster, 5, 8) != leader_first ||
        AIGroupExecutionRoster(roster, 5, 11) != leader_first ||
        AIGroupExecutionRoster(roster, 5, 2) != roster ||
        AIGroupExecutionRoster(roster, -1, 7) != roster ||
        AIGroupExecutionRoster(roster, 9, 7) != roster ||
        roster != std::vector<int>{9, 3, 5, 6})
    {
        std::cerr << "Unexpected leader-first execution roster.\n";
        return 1;
    }
    const std::array known_routes{-1, 12, 3, 3};
    const auto closest = SelectAIRetreatRefuge(known_routes, [](int steps, int) { return steps; });
    if (closest != known_routes.begin() + 2)
    {
        std::cerr << "Unexpected late-battle route target.\n";
        return 1;
    }
    if (!TestJoinRoutes())
    {
        std::cerr << "Unexpected result from AI JOIN route selection/arrival.\n";
        return 1;
    }
    if (!TestShortRoutes())
    {
        std::cerr << "Unexpected result from short AI group route search.\n";
        return 1;
    }
    if (!TestRetreatRefugeSelection())
    {
        std::cerr << "Unexpected result from AI retreat refuge selection.\n";
        return 1;
    }
    if (!TestRetreatThreatCoverage())
    {
        std::cerr << "Unexpected result from AI retreat threat coverage.\n";
        return 1;
    }
    if (!TestRetreatProgress())
    {
        std::cerr << "Unexpected result from AI retreat arrival/continuation.\n";
        return 1;
    }

    // Six integer pair contributions. The advantage multiplier is applied
    // after accumulation, not separately to every pairing.
    const double own = 6.0 + 0.0 + 2.0 + 2.0 + 5.0 + 9.0;
    const double enemy = 1.0 + 3.0 + 0.0 + 4.0 + 2.0 + 8.0;
    const double ratio = AIGroupStrengthRatio(own, enemy, 3, 2);
    if (std::abs(ratio - 2.0) > 1e-9)
    {
        std::cerr << "Unexpected mixed-matchup force ratio: " << ratio << '\n';
        return 1;
    }
    // Same weapon/defence, but damaged Alliance contributes half its score;
    // OS damage is deliberately not part of this original planning quotient.
    const int score = AIGroupPairScore(15, 15);
    const int alliance = AIAlliancePairContribution(score, AIAllianceCompanyFraction(1, 10, 0));
    if (AIGroupStrengthRatio(score, alliance, 1, 1) != 2.0)
    {
        std::cerr << "Unexpected asymmetric health weighting.\n";
        return 1;
    }
    std::cout << "Tactical AI group rules passed.\n";
}
