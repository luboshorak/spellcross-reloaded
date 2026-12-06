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

#pragma once

#include "map_types.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <vector>

namespace spellcross_tactical
{
// The original startup check rejects distance or route length >= 6.
constexpr int kAIInitialGroupDistanceLimit = 6;
constexpr double kAIGroupApproachRadius = 1.5; // Includes all eight neighbor tiles.
constexpr int kAIRetreatRouteBudget = 200000; // Multi-turn search, not spendable AP.

inline bool HasReachedAIGroupApproach(MapXY pos, MapXY goal)
{
    return pos.IsSelected() && goal.IsSelected() && pos.Distance(goal) <= kAIGroupApproachRadius;
}

enum class AIRetreatProgress { Replan, InProgress, Arrived };

template <typename HasRoute>
AIRetreatProgress GetAIRetreatProgress(MapXY leader, MapXY refuge, HasRoute has_route)
{
    if (!leader.IsSelected() || !refuge.IsSelected())
        return AIRetreatProgress::Replan;
    if (HasReachedAIGroupApproach(leader, refuge))
        return AIRetreatProgress::Arrived;
    return has_route() ? AIRetreatProgress::InProgress : AIRetreatProgress::Replan;
}

// Negative means no route. A candidate already in reach costs zero. With
// equal costs, retain the first candidate for deterministic planning.
template <typename Range, typename RouteCost>
auto SelectAIRetreatRefuge(Range& candidates, RouteCost route_cost)
{
    auto best = candidates.end();
    int max_cost = (std::numeric_limits<int>::max)();
    for (auto it = candidates.begin(); it != candidates.end(); ++it)
    {
        const int cost = route_cost(*it, max_cost);
        if (cost < 0 || cost >= max_cost)
            continue;
        best = it;
        max_cost = cost;
        if (cost == 0)
            break;
    }
    return best;
}

// DOS keeps one bit per Alliance company in each tile. Accumulating one
// contribution per company reproduces the bit-count without a fixed 50-unit
// limit. Attack-map values are markers, not different weights.
inline void AIAccumulateThreatCoverage(std::vector<int>& coverage,
    const std::vector<int>& attack_map)
{
    if (coverage.size() != attack_map.size())
        return;
    for (std::size_t i = 0; i < coverage.size(); ++i)
        if (attack_map[i] != 0)
            ++coverage[i];
}

// Safe search is fail-closed: a missing/invalid footprint is not proof of
// an unexposed tile. The same predicate applies to source and every step.
inline bool AIThreatTileClear(const std::vector<int>& coverage, std::size_t index)
{
    return index < coverage.size() && coverage[index] == 0;
}

// A company may legitimately move away from a goal to follow a detour,
// but not repeatedly end at the same tiles under the same phase objective.
inline bool AIHasVisitedAdvance(const std::vector<MapXY>& visited, MapXY tile)
{
    return std::any_of(visited.begin(), visited.end(), [&](const MapXY& pos) {
        return pos.IsEqual(tile.x, tile.y);
    });
}

// DOS selects the lowest exposure then the shortest route, but only
// authorizes order 8 when the exposure is exactly zero. Rejecting exposed
// paths before ranking the zero-exposure candidates is equivalent.
// Our path includes the source and the actual attainable approach tile.
template <typename Path, typename Exposure>
int AIUnexposedRouteSteps(const Path& path, Exposure exposure)
{
    if (path.size() < 2)
        return -1;
    for (const auto& step : path)
        if (exposure(step) != 0)
            return -1; // negative also rejects an invalid tile
    return static_cast<int>(path.size() - 1);
}

// Terrain-only hop distances for dynamic JOIN. A single flood per leader
// supplies all candidate destinations; transient unit occupancy is ignored.
template <typename Neighbor, typename Passable>
std::vector<int> BuildAIJoinDistances(MapXY from, int width, int height,
    Neighbor neighbor, Passable passable)
{
    if (width <= 0 || height <= 0)
        return {};
    std::vector<int> distance(static_cast<std::size_t>(width) * height, -1);
    auto inside = [&](MapXY pos) {
        return pos.IsSelected() && pos.x < width && pos.y < height;
    };
    auto index = [&](MapXY pos) {
        return static_cast<std::size_t>(pos.y) * width + pos.x;
    };
    if (!inside(from))
        return distance;
    std::vector<MapXY> queue{from};
    distance[index(from)] = 0;
    for (std::size_t head = 0; head < queue.size(); ++head)
    {
        const MapXY pos = queue[head];
        for (int dir = 0; dir < 8; ++dir)
        {
            const MapXY next = neighbor(pos, dir);
            if (!inside(next) || !passable(next) || distance[index(next)] >= 0)
                continue;
            distance[index(next)] = distance[index(pos)] + 1;
            queue.push_back(next);
        }
    }
    return distance;
}

template <typename Neighbor>
int AIJoinApproachSteps(const std::vector<int>& distance, int width, int height,
    MapXY goal, Neighbor neighbor)
{
    auto at = [&](MapXY pos) {
        if (!pos.IsSelected() || pos.x >= width || pos.y >= height)
            return -1;
        const auto i = static_cast<std::size_t>(pos.y) * width + pos.x;
        return i < distance.size() ? distance[i] : -1;
    };
    if (!goal.IsSelected() || goal.x >= width || goal.y >= height)
        return -1;
    int best = at(goal);
    for (int dir = 0; dir < 8; ++dir)
    {
        const int steps = at(neighbor(goal, dir));
        if (steps >= 0 && (best < 0 || steps < best))
            best = steps;
    }
    return best;
}

// A deliberately optimistic firing envelope for order invalidation only.
// The real fire-map worker still decides whether a shot is legal. Match
// its half-tile tolerance and downhill range bonus, ignoring LOS, AP,
// temporary blockers, minimum range and weapon/target compatibility.
// A false result can prove terrain separation; true does not prove a shot.
inline bool AIWithinPotentialFireRange(MapXY from, MapXY goal, int base_range,
    int from_elevation, int goal_elevation)
{
    const int height_bonus = base_range <= 1 ? 0 :
        (std::max)(0, from_elevation - goal_elevation);
    return from.Distance(goal) - 0.5 <= (std::max)(1, base_range) + height_bonus;
}

// Match the normal FIRE worker's range envelope. A direct shot also
// requires its terrain ray; an indirect shot needs no ray but must clear
// the worker's minimum range, including the half-tile tolerance.
inline bool AIPositionWithinWeaponRange(MapXY from, MapXY goal, int base_range,
    int from_elevation, int goal_elevation, bool indirect)
{
    if (!from.IsSelected() || !goal.IsSelected() || from == goal)
        return false;
    const double distance = from.Distance(goal);
    if (indirect && distance - 0.5 <= 2.0)
        return false;
    if (base_range <= 1 && distance > 1.5)
        return false;
    return AIWithinPotentialFireRange(from, goal, base_range, from_elevation, goal_elevation);
}

struct AICombatAdvanceRank
{
    bool firing_position = false;
    bool shot_this_turn = false;
    double remaining = (std::numeric_limits<double>::max)();
    int cost = (std::numeric_limits<int>::max)();
};

// A legal firing tile beats merely getting closer. Among firing tiles
// preserve a shot first, then minimize movement cost. No new combat
// strength, terrain cover or opponent-value heuristics are introduced.
inline bool AIPreferCombatAdvance(const AICombatAdvanceRank& candidate,
    const AICombatAdvanceRank& incumbent)
{
    if (candidate.firing_position != incumbent.firing_position)
        return candidate.firing_position;
    if (candidate.firing_position)
    {
        if (candidate.shot_this_turn != incumbent.shot_this_turn)
            return candidate.shot_this_turn;
        return candidate.cost < incumbent.cost;
    }
    return candidate.remaining < incumbent.remaining ||
        (candidate.remaining == incumbent.remaining && candidate.cost < incumbent.cost);
}

template <typename Elevation>
bool AIHasPotentialFireTile(const std::vector<int>& distances, int width, int height,
    MapXY goal, int base_range, Elevation elevation)
{
    // An incomplete search is unknown, not proof of an impossible attack.
    if (width <= 0 || height <= 0 || !goal.IsSelected() ||
        goal.x >= width || goal.y >= height ||
        distances.size() != static_cast<std::size_t>(width) * height)
        return true;
    const int goal_elevation = elevation(goal);
    for (std::size_t i = 0; i < distances.size(); ++i)
    {
        if (distances[i] < 0)
            continue;
        const MapXY pos(static_cast<int>(i % width), static_cast<int>(i / width));
        if (AIWithinPotentialFireRange(pos, goal, base_range, elevation(pos), goal_elevation))
            return true;
    }
    return false;
}

// Exact tile distance for an authored tactical post, as distinct from the
// occupied-target approach used for a company or a group.
inline int AITacticalPostSteps(const std::vector<int>& distances, int width, int height, MapXY goal)
{
    if (!goal.IsSelected() || width <= 0 || height <= 0 || goal.x >= width || goal.y >= height)
        return -1;
    const auto i = static_cast<std::size_t>(goal.y) * width + goal.x;
    return i < distances.size() ? distances[i] : -1;
}

// DOS idle assault pass prefers known groups not already claimed by attack
// orders. Keep the legacy global fallback only when no group is known.
constexpr bool AIEligiblePrincipal(bool known, bool claimed, bool any_known)
{
    return !claimed && (known || !any_known);
}

// A rendezvous is feasible if at least one of the reciprocal leaders can
// approach the other. The reachable leader can close the gap even if the
// other movement class cannot cross the same terrain.
constexpr int AIJoinPairSteps(int a_to_b, int b_to_a)
{
    if (a_to_b < 0)
        return b_to_a;
    if (b_to_a < 0)
        return a_to_b;
    return (std::min)(a_to_b, b_to_a);
}

// Test terrain connectivity within five neighbor steps. This is intentionally
// based on hop count, not current AP or the cost of the cheapest AP route.
// Eight-direction neighbors on the staggered map shift x by at most 1 and y
// by at most 2, so a small local queue suffices regardless of map size.
template <typename Neighbor, typename Passable>
bool HasShortAIGroupRoute(MapXY from, MapXY to, Neighbor neighbor, Passable passable)
{
    if (!from.IsSelected() || !to.IsSelected())
        return false;
    if (!passable(from) || !passable(to))
        return false;
    if (from == to)
        return true;

    constexpr int max_steps = kAIInitialGroupDistanceLimit - 1;
    constexpr int width = 2 * max_steps + 1;
    constexpr int height = 4 * max_steps + 1;
    std::array<bool, width * height> seen{};
    struct Node { MapXY pos; int steps; };
    std::array<Node, width * height> queue;
    std::size_t tail = 0;
    auto enqueue = [&](MapXY pos, int steps) {
        const int x = pos.x - from.x + max_steps;
        const int y = pos.y - from.y + 2 * max_steps;
        if (x < 0 || x >= width || y < 0 || y >= height)
            return;
        auto& visited = seen[y * width + x];
        if (!visited)
        {
            visited = true;
            queue[tail++] = {pos, steps};
        }
    };
    enqueue(from, 0);
    for (std::size_t head = 0; head < tail; ++head)
    {
        const auto [pos, steps] = queue[head];
        if (steps == max_steps)
            continue;
        for (int dir = 0; dir < 8; ++dir)
        {
            MapXY next = neighbor(pos, dir);
            if (!next.IsSelected() || !passable(next))
                continue;
            if (next == to)
                return true;
            enqueue(next, steps + 1);
        }
    }
    return false;
}

// EN DOS 0xc74ee: the group's separate power statistic weights light,
// armour and air weapons 1:2:2. It is not the matchup ratio.
constexpr int AICompanyPower(int light, int armour, int air)
{
    return light + 2 * armour + 2 * air;
}

// EN DOS 0xc73d2..0xc7447: choose the first company with the
// lowest movement-mode priority, not the most experienced company.
constexpr int AIGroupLeaderPriority(int unit_type)
{
    switch (unit_type & 0x0e)
    {
        case 0x02:
        case 0x08: return 2;
        case 0x0a: return 3;
        case 0x04: return 4;
        default: return 0;
    }
}

constexpr bool AIUseKamikaze(std::size_t group_count, std::size_t largest_group,
    bool sole_group_has_contact)
{
    return group_count != 0 && largest_group != 0 &&
        (largest_group <= 2 || (group_count == 1 && sole_group_has_contact));
}

// EN DOS 0xc7e24..0xc7e8a: after the first known Alliance group,
// replace it with a strictly weaker group only if its ratio exceeds 0.8.
constexpr bool AIPreferSoleGroupTarget(int current_power, int candidate_power, double ratio)
{
    return candidate_power < current_power && ratio > 0.8;
}

// EN DOS 0xc7ce3..0xc7d6c and 0xc952d..0xc95b6 validate
// targeted orders separately from allocating fresh orders. Reloaded
// represents the Alliance group reference by a single company ID.
constexpr bool AIOrderRequiresAllianceTarget(unsigned order)
{
    return order == 2 || order == 3 || order == 9 || order == 11;
}

// EN DOS file 0x5458f..0x54631: seeing an Alliance company
// resets its short knowledge byte to 2 and its stored-position timer to 10.
// Group known bit 0x01 uses the short counter (0xc6ea4..0xc6ebf);
// the longer timer still marks remembered companies (0xc6eda..0xc6f03).
// Reloaded ages both once per enemy planning phase, not per animation tick.
struct AIContactMemory
{
    MapXY last_position;
    int recent = 0;
    int remembered = 0;

    bool Known() const { return recent > 0 && last_position.IsSelected(); }
    bool HasPosition() const { return remembered > 0 && last_position.IsSelected(); }

    void Observe(MapXY pos, bool direct_sight = true)
    {
        if (!pos.IsSelected())
            return;
        last_position = pos;
        remembered = 10;
        if (direct_sight)
            recent = 2;
    }

    void Age()
    {
        if (recent > 0)
            --recent;
        if (remembered > 0)
            --remembered;
        if (!remembered)
        {
            recent = 0;
            last_position.Clear();
        }
    }
};

// EN DOS 0xc6f39..0xc6fb3 averages the weighted power of all
// live unmarked Alliance companies (integer truncation). 0xc7192..0xc71c9
// adds that average once for each unmarked member of a particular group.
// This group-priority statistic is NOT the full pairwise combat ratio.
constexpr int AIUnknownCompanyAverage(int sum, int count)
{
    return count > 0 ? sum / count : 0;
}

constexpr int AIEstimatedAlliancePower(int marked_power, int total, int marked, int unknown_average)
{
    return marked_power + (std::max)(0, total - marked) * unknown_average;
}

// EN DOS order 6 (0xbcbad..0xbccfd) prefers the first marked group
// not already visited in this pass; when all have been picked it clears
// the visited flags and starts another cycle. The caller filters routes.
struct AIScoutGroupRank
{
    bool reachable = false;
    bool claimed = false;
};

inline int AIChooseScoutGroup(const std::vector<AIScoutGroupRank>& choices)
{
    int first_reachable = -1;
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        if (!choices[i].reachable)
            continue;
        if (first_reachable < 0)
            first_reachable = static_cast<int>(i);
        if (!choices[i].claimed)
            return static_cast<int>(i);
    }
    return first_reachable;
}

// A remembered coordinate is a navigation objective, not automatically
// a valid live firing target. Keep the two contracts separate.
inline bool AIIsKnownFiringObjective(bool recently_known, MapXY current, MapXY goal)
{
    return recently_known && current.IsSelected() && goal.IsSelected() &&
        current.IsEqual(goal.x, goal.y);
}

// A landing approach must leave enough AP to execute the intended action.
constexpr int AILandingMovementBudget(int remaining_ap, int action_ap)
{
    return action_ap >= 0 && remaining_ap >= action_ap ? remaining_ap - action_ap : -1;
}

// Fixed mission defence and dormant ambushes must survive the general
// late-battle allocation. A real local contact releases an ambush.
constexpr bool AILateAttackAllowed(unsigned order, bool local_contact)
{
    return order != 12 && (order != 13 || local_contact);
}

// A hold order may change form on its own tile, but must not turn a
// blocked landing site into an unrelated movement order.
constexpr bool AIOrderAllowsLandingRelocation(unsigned order)
{
    return order != 4 && order != 12 && order != 13;
}

// Runtime identity is a cohort of company IDs, independent of the
// representative used by movement and legacy disk saves.
constexpr bool AIOrderTracksAllianceGroup(unsigned order)
{
    return AIOrderRequiresAllianceTarget(order) || order == 14;
}

inline bool AIContainsAllianceMember(const std::vector<int>& members, int id)
{
    return std::find(members.begin(), members.end(), id) != members.end();
}

// Largest surviving overlap wins; the old representative breaks ties,
// then the lowest member ID. Empty history bootstraps only from the anchor.
inline int AISelectAllianceTargetCluster(const std::vector<int>& previous,
    int representative, const std::vector<std::vector<int>>& clusters)
{
    int best = -1;
    std::size_t best_overlap = 0;
    bool best_anchor = false;
    int best_min_id = (std::numeric_limits<int>::max)();
    for (std::size_t i = 0; i < clusters.size(); ++i)
    {
        const auto& members = clusters[i];
        if (members.empty())
            continue;
        const bool anchor = AIContainsAllianceMember(members, representative);
        std::size_t overlap = 0;
        if (previous.empty())
            overlap = anchor ? 1 : 0;
        else
            for (int id : members)
                if (AIContainsAllianceMember(previous, id))
                    ++overlap;
        if (!overlap)
            continue;
        const int min_id = *std::min_element(members.begin(), members.end());
        if (overlap > best_overlap ||
            (overlap == best_overlap && anchor && !best_anchor) ||
            (overlap == best_overlap && anchor == best_anchor && min_id < best_min_id))
        {
            best = static_cast<int>(i);
            best_overlap = overlap;
            best_anchor = anchor;
            best_min_id = min_id;
        }
    }
    return best;
}

enum class AIAttackOrderLifecycle { Ordinary, Release, Keep };

constexpr AIAttackOrderLifecycle AIValidateAttackOrder(unsigned order, bool valid_target)
{
    if (!AIOrderRequiresAllianceTarget(order))
        return AIAttackOrderLifecycle::Ordinary;
    if (!valid_target)
        return AIAttackOrderLifecycle::Release;
    // The main DOS contact allocator (0xc83fc) only examines order 0.
    // Preserve assigned orders 2/3; their specialized execution may
    // change them later. Do not infer persistence for other orders.
    if (order == 2 || order == 3)
        return AIAttackOrderLifecycle::Keep;
    return AIAttackOrderLifecycle::Ordinary;
}

// 0xc8982..0xc899c and 0xc9625..0xc9655 use strict comparisons
// to the stored double constants 0.8 and 1.2 respectively.
constexpr unsigned AIContactAttackOrder(double ratio)
{
    return ratio > 1.2 ? 2 : (ratio > 0.8 ? 3 : 0);
}

// DOS 0xc8ac9..0xc8b7d selects static defence in the normal
// intermediate-ratio branch. Retain the deliberate anti-stall exception
// only when an applicable mobile weapon cannot fire from here.
constexpr unsigned AIChooseDefenceOrder(bool can_hold_and_fire, bool can_advance_and_fire)
{
    return !can_hold_and_fire && can_advance_and_fire ? 5u : 4u;
}

constexpr bool AIOrderUsesSharedWaypoints(unsigned order)
{
    return order == 7 || order == 10 || order == 11 || order == 14;
}

constexpr bool AIOrderUsesAttackWaypoints(unsigned order)
{
    return order == 11 || order == 14;
}

// EN DOS 0xbde77..0xbdf1d (orders 10/11/14) and
// 0xbea8d..0xbeb33 (7/8) select two positions on the leader's route.
// Reloaded routes contain the source at index zero and the attainable
// endpoint at the last index. Clamp to that endpoint on short routes.
struct AIGroupWaypointIndices
{
    std::size_t leader = 0;
    std::size_t followers = 0;
};

constexpr AIGroupWaypointIndices AISelectGroupWaypoints(std::size_t path_size,
    int group_speed, bool joining)
{
    if (path_size <= 1 || group_speed <= 0)
        return {};
    const std::size_t end = path_size - 1;
    const auto speed = static_cast<std::size_t>(group_speed);
    return { (std::min)(end, speed),
        (std::min)(end, speed / 2 + (joining ? 6u : 5u)) };
}

// Original geometric helper 0xa4250 uses the staggered tile coordinates,
// not Euclidean distance. Opposite row parity adds one only when the
// even-row tile is at or to the left of the odd-row tile.
inline int AIGroupTileDistance(MapXY a, MapXY b)
{
    if (!a.IsSelected() || !b.IsSelected())
        return (std::numeric_limits<int>::max)();
    const int dy = std::abs(a.y - b.y) / 2;
    if ((a.y & 1) == (b.y & 1))
        return dy + std::abs(a.x - b.x);
    if ((a.y & 1) == 0)
        std::swap(a, b); // a is the odd-row tile
    return dy + (a.x > b.x ? a.x - b.x : b.x - a.x + 1);
}

// 0xcafa4..0xcb0e6: choose randomly from at most 50 legal movement
// candidates at distance >= maximum-1, using the staggered metric.
inline std::vector<MapXY> AIScoutFrontier(const std::vector<MapXY>& reachable, MapXY from)
{
    int farthest = 0;
    for (MapXY p : reachable)
        if (p.IsSelected())
            farthest = (std::max)(farthest, AIGroupTileDistance(from, p));
    std::vector<MapXY> choices;
    for (MapXY p : reachable)
        if (p.IsSelected() && !p.IsEqual(from.x, from.y) &&
            AIGroupTileDistance(from, p) >= farthest - 1)
        {
            choices.push_back(p);
            if (choices.size() == 50)
                break;
        }
    return choices;
}

// Followers prefer the last currently reachable path tile within the
// leader's cohesion radius (JOIN <6, MOVE_TO <5 in the DOS branches).
// An empty result requests the shared fallback waypoint; index zero
// means holding position is a valid result, not a path failure.
template <typename Path, typename Position, typename Cost>
int AISelectFollowerAdvance(const Path& path, MapXY leader, int remaining_ap,
    bool joining, Position position, Cost cost)
{
    if (!leader.IsSelected() || remaining_ap < 0)
        return -1;
    const int radius = joining ? 6 : 5;
    int selected = -1;
    for (std::size_t i = 0; i < path.size(); ++i)
    {
        if (cost(path[i]) > remaining_ap)
            break;
        if (AIGroupTileDistance(position(path[i]), leader) < radius)
            selected = static_cast<int>(i);
    }
    return selected;
}

// DOS group preparation queues the leader before other companies for
// orders 1, 7/8 and 10/11/14. Do not reorder the stored membership: roster
// order remains significant for leader/strongest ties and existing saves.
constexpr bool AIOrderLeaderFirst(unsigned order)
{
    return order == 1 || order == 7 || order == 8 ||
        order == 10 || order == 11 || order == 14;
}

inline std::vector<int> AIGroupExecutionRoster(const std::vector<int>& members,
    int leader, unsigned order)
{
    auto result = members;
    if (AIOrderLeaderFirst(order))
    {
        const auto it = std::find(result.begin(), result.end(), leader);
        if (it != result.end())
            std::rotate(result.begin(), it, it + 1);
    }
    return result;
}

// Preserve the original leader-first policy, but let the front of a
// routed column clear a narrow passage before its trailing companies.
// Only the transient execution roster is sorted; equal distances retain
// their saved membership order. The caller restricts this to ground moves.
template <typename Distance>
void AISortGroupFollowers(std::vector<int>& roster, int leader, Distance distance)
{
    auto first = roster.begin();
    if (first != roster.end() && *first == leader)
        ++first;
    std::stable_sort(first, roster.end(), [&](int a, int b) {
        return distance(a) < distance(b);
    });
}

// One deferred attempt, only after later movement in the same group.
// A scheduled move is sufficient to trigger the bounded retry; actual
// terrain, occupancy, status and remaining AP are checked on execution.
constexpr bool AIShouldRetryGroupAdvance(bool retry_pass, unsigned recorded_revision,
    unsigned current_revision)
{
    return !retry_pass && current_revision > recorded_revision;
}

// EN DOS JOIN at 0xbeb39..0xbebae clamps the leader's total AP
// allowance to group speed * leader normal-step AP. Reloaded tracks
// remaining AP rather than DOS allowance/spent bytes. Limit only the
// movement preview (not actual AP or fire eligibility). Counting spent
// AP also prevents successive animation callbacks from resetting the cap.
constexpr int AIJoinLeaderMovementAP(int group_speed, int leader_walk_ap,
    int max_ap, int remaining_ap)
{
    if (group_speed <= 0 || leader_walk_ap <= 0 || max_ap <= 0 || remaining_ap <= 0)
        return 0;
    const auto allowance = (std::min)(static_cast<long long>(max_ap),
        static_cast<long long>(group_speed) * leader_walk_ap);
    const auto spent = (std::max)(0LL,
        static_cast<long long>(max_ap) - remaining_ap);
    return static_cast<int>((std::min)(static_cast<long long>(remaining_ap),
        (std::max)(0LL, allowance - spent)));
}

// Base movement potential on a flat, ordinary tile. Actual paths still pay
// for terrain, diagonal steps and obstacles and use the AP left this turn.
constexpr int AIBaseTilesPerTurn(int max_ap, int walk_ap)
{
    return max_ap > 0 && walk_ap > 0 ? max_ap / walk_ap : 0;
}

constexpr double AICompanyStrengthFraction(int active, int nominal)
{
    return nominal > 0 ? (std::clamp)(double(active) / nominal, 0.5, 1.0) : 1.0;
}

// EN DOS 0xcb799..0xcb802: Alliance pair strength uses active men /
// nominal men, or remaining thousandths for a single-man company. OS
// pair scores are not multiplied by their own health fraction.
constexpr float AIAllianceCompanyFraction(int active, int nominal, int damage_remainder)
{
    if (nominal == 1)
        return active > 0
            ? (std::max)(0.5f, (1000 - (std::clamp)(damage_remainder, 0, 999)) / 1000.0f)
            : 0.5f;
    return static_cast<float>(AICompanyStrengthFraction(active, nominal));
}

// Deterministic normal branch of DOS 0xca2c1 -> 0xab5b8. Unlike the
// existing form-selection estimate, this branch clamps valid weapons to
// 4..100, including the +10 fire-sensitive matchup bonus. Zero attack
// still contributes zero. DOS difficulty RNG and special AP attacks are
// intentionally not reconstructed by this helper.
constexpr int AIGroupPairScore(int attack, int defence, bool fire_bonus = false)
{
    if (attack <= 0)
        return 0;
    const int delta = attack - defence;
    int score = 0;
    if (delta > 14)
        score = 100;
    else if (delta >= 0)
        score = 16 + (delta * delta * 84) / 196;
    else if (delta < -10)
        score = 1;
    else
        score = 16 - (delta * delta * 16) / 100;
    return (std::clamp)(score + (fire_bonus ? 10 : 0), 4, 100);
}

// DOS scales and truncates each positive Alliance pair contribution,
// rather than multiplying a summed score. The observed OS fallback for
// alternate air/ground forms uses the positive raw attack-defence delta.
constexpr int AIAlliancePairContribution(int score, float health)
{
    return score > 0 ? static_cast<int>(static_cast<float>(score) * health) : 0;
}

constexpr int AIAlternateFormContribution(int raw_attack, int defence)
{
    return raw_attack > 0 ? (std::max)(0, raw_attack - defence) : 0;
}

// EN DOS 0xcb700..0xcb744 and 0xcb973..0xcb99f: the numerical
// advantage applies only when OS outnumbers Alliance. Two nonempty
// groups with no positive effect yield zero, not a neutral ratio.
constexpr double AIGroupStrengthRatio(double own_pair_total, double enemy_pair_total,
    std::size_t own_count, std::size_t enemy_count)
{
    if (!own_count || !enemy_count)
        return 1.0;
    constexpr double epsilon = 0.000001;
    if (own_pair_total <= epsilon)
        return 0.0;
    if (enemy_pair_total <= epsilon)
        return 2.0;
    const float numbers = own_count > enemy_count
        ? static_cast<float>(own_count) / static_cast<float>(enemy_count) : 1.0f;
    return static_cast<float>((own_pair_total / enemy_pair_total) * numbers);
}
}
