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

// Keep Reloaded's per-matchup scoring and zero-effect fallbacks. The EN DOS
// evaluator boosts the Other Side only when its group outnumbers the target
// (file offsets 0xcb700..0xcb744 and 0xcb973..0xcb985).
constexpr double AIGroupStrengthRatio(double own_pair_total, double enemy_pair_total,
    std::size_t own_count, std::size_t enemy_count)
{
    if (!own_count || !enemy_count)
        return 1.0;
    constexpr double epsilon = 0.000001;
    if (own_pair_total <= epsilon)
        return enemy_pair_total <= epsilon ? 1.0 : 0.0;
    if (enemy_pair_total <= epsilon)
        return 2.0;
    const double numbers = own_count > enemy_count
        ? static_cast<double>(own_count) / static_cast<double>(enemy_count) : 1.0;
    return (own_pair_total / enemy_pair_total) * numbers;
}
}
