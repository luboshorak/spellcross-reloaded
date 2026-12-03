#pragma once
#include <algorithm>

namespace spellcross_tactical::healing
{
struct Result { int active, wounded, damage, healed; };

// EN retail SPELCROS.EXE file offsets 0x5AE45..0x5AEE4.
// Preserve present strength and never revive a dead company.
constexpr Result Apply(int active, int wounded, int damage, int maximum)
{
    if (maximum <= 0 || active <= 0) return {active, wounded, damage, 0};
    if (maximum == 1)
    {
        const int recovered = (std::min)((std::max)(0, damage), 300);
        return {active, wounded, damage - recovered, recovered};
    }
    const int recovered = (std::min)({active, (std::max)(0, wounded),
        (std::max)(0, maximum - active)});
    return {active + recovered, wounded - recovered,
        recovered > 0 ? 0 : damage, recovered};
}

// EN retail 0xAB4F1 and 0xAB519. Apply before difficulty and final clamp.
constexpr int HitModifier(bool attacker_healing, bool target_healing)
{
    return (target_healing ? 30 : 0) - (attacker_healing ? 20 : 0);
}

// EN 0xCA655/0xCA69C/0xCA796/0xCA81A/0xCA89B: positive AI
// target-selection weight, not a multiplier of actual combat damage.
constexpr int AITargetWeight(int positive_score, bool target_healing)
{
    return target_healing ? 2 * positive_score : positive_score;
}
}
