#pragma once
#include <algorithm>
#include <limits>

namespace spellcross_tactical::retail_target
{
// 0xCA2C1 -> 0xAB5B8. The caller supplies the one difficulty roll
// (0..5 with the original side-dependent sign); no RNG in this helper.
// AP-draining weapons use next-phase AP after already queued AP loss,
// not the target's current AP (which may be zero simply from healing).
struct EffectInput
{
    int attack = 0;
    int defence = 0;
    bool disabled = false;
    bool ap_draining = false;
    int target_next_ap = 0;
    int target_ap_per_shot = 0;
    bool fire_bonus = false;
    int difficulty_adjustment = 0;
};

constexpr int WeaponEffect(const EffectInput& in)
{
    if (in.attack <= 0) return -100; // incompatible weapon, 0xCA318 etc.
    if (in.ap_draining)
        return in.target_ap_per_shot <= in.target_next_ap ? 10 : -100;
    if (in.disabled) return 0;
    const long long delta = static_cast<long long>(in.attack) - in.defence;
    int effect;
    if (delta > 14) effect = 100;
    else if (delta >= 0) effect = 16 + static_cast<int>(delta * delta * 84 / 196);
    else if (delta < -10) effect = 1;
    else effect = 16 - static_cast<int>(delta * delta * 16 / 100);
    return (std::clamp)(effect + (in.fire_bonus ? 10 : 0) + in.difficulty_adjustment, 4, 100);
}

// 0xCA540..0xCA633. Wounded counts are weighted with integer truncation
// BEFORE division. A fraction strictly above 0.5 becomes 1.0; the
// remaining interval is floored at 0.2. Valid single-member damage never
// falls below 0.6 on this particular retail curve.
constexpr float HealthFactor(int nominal, int active, int wounded, int damage)
{
    if (nominal <= 0) return 0.2f; // malformed/custom input guard
    float fraction;
    if (nominal == 1)
    {
        damage = (std::clamp)(damage, 0, 999);
        fraction = static_cast<float>(1000 - damage + damage * 60 / 100) / 1000.0f;
    }
    else
    {
        active = (std::clamp)(active, 0, nominal);
        wounded = (std::clamp)(wounded, 0, nominal - active);
        fraction = static_cast<float>(active + static_cast<long long>(wounded) * 60 / 100) /
            static_cast<float>(nominal);
    }
    return fraction > 0.5f ? 1.0f : (std::max)(0.2f, fraction);
}

struct TargetInput
{
    int type = -1;        // JEDNOTKY.DEF index, NOT tactical unit ID
    int nominal = 1;
    int active = 1;
    int wounded = 0;
    int damage = 0;
    int counterattack = 0; // TARGET's attack vs the evaluated SHOOTER's class
    int defence = 1;      // TARGET's own defence, no entrenchment
    bool healing = false;
    bool special_slot = false; // original reserved Alliance slots 48/49
    bool commander = false;    // original status 0x43E540 & 0x30
};

// 0xD72EE sets x87 round-towards-zero before conversion. For valid retail
// byte-valued inputs all products are small. Saturate malformed/modded
// values rather than invoking undefined float-to-int conversion.
inline int Truncate(float score)
{
    if (score >= static_cast<float>((std::numeric_limits<int>::max)()))
        return (std::numeric_limits<int>::max)();
    return static_cast<int>(score);
}

// 0xCA507..0xCA90B. The caller has already rejected nonpositive effect.
// All original nonnegative paths are covered. The negative ratio path is
// unreachable with the unsigned attack/defence bytes read at 0xAA7A8/7E0.
inline int TargetScore(int effect, const TargetInput& t)
{
    if (effect <= 0) return 0;
    const float health = HealthFactor(t.nominal, t.active, t.wounded, t.damage);
    float score;
    if (t.type == 30 || t.type == 31 || t.type == 71)
    {
        // Radars ignore health; Conjurer uses health. All three return
        // early, without the commander or special-slot multipliers.
        score = static_cast<float>(effect) * 4.0f;
        if (t.healing) score *= 2.0f;
        if (t.type == 71) score *= health;
        return Truncate(score);
    }
    if (t.counterattack <= 0)
    {
        // 0xCA87B: no counter-weapon against this attacker's class.
        score = static_cast<float>(effect) * 0.2f;
        score *= health;
    }
    else
    {
        // 0xCA73F..0xCA78C: return-fire attack / own defence,
        // then strength and attack/10, not the shooter's attack delta.
        const float weapon = static_cast<float>(t.counterattack);
        const float ratio = weapon / static_cast<float>((std::max)(1, t.defence));
        const float weapon_weight = weapon / 10.0f;
        score = static_cast<float>(effect) * ratio;
        score *= health;
        score *= weapon_weight;
    }
    if (t.healing) score *= 2.0f;
    if (t.special_slot) score *= 2.0f;
    if (t.commander) score *= 2.0f;
    return (std::max)(1, Truncate(score));
}

// The original direct-fire scan uses strict > and scans in slot order.
// SR's stable tactical IDs substitute for those slots when scores tie.
constexpr bool BetterCandidate(int score, int id, int best_score, int best_id)
{
    return score > 0 && (score > best_score || (score == best_score && id < best_id));
}
}
