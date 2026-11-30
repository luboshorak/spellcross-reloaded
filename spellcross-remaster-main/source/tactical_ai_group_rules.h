#pragma once

#include <algorithm>
#include <cstddef>

namespace spellcross_tactical
{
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
