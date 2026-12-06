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
#include <string>
#include <cctype>

// The DTA grid extends beyond the authored combat area. Original retail
// mission coordinates were audited across 79 English maps. The original
// SPELCROS.EXE EN (SHA-256 ff6b6554...) routine 0x746FF excludes
// x < 2 and x >= mapWidth - 3 by writing 0xFFFF into its traversal mask.
// Separately, the original map initialization routine 0x169a3..0x169ef
// sets bit 0x80 in the per-tile flags for y < 8, and at 0x16a02..0x16a7f
// for y >= height - 14. The movement mask rejects this bit at 0x74880.
// These are the ORIGINAL non-playable margins, not guesses from scenarios.
// A separate game-mode check keeps the map editor fully navigable.
// Render and editor access must continue to cover the full DTA grid.
namespace spellcross_tactical
{
    // Retail keeps the company contact bit independently of the tile's
    // current sight counter (EN EXE file offsets 0x898cc, 0x90cc4, 0x91c15).
    // 0 = unknown, 1 = historically known, 2 = current/retained contact.
    constexpr bool CanTargetVisibleOpponent(bool show_map, bool hidden,
        int unit_visibility, int tile_visibility)
    {
        return !hidden && (show_map ||
            (unit_visibility >= 2 && tile_visibility >= 1));
    }

    // Reconcile at faction phase boundaries or when an enemy changes tile.
    // Ordinary allied movement recalculates tile sight, not retained contact.
    constexpr int ReconciledEnemyContact(bool historically_seen, bool tile_in_sight)
    {
        return tile_in_sight ? 2 : (historically_seen ? 1 : 0);
    }

    constexpr bool IsNewEnemyContact(int contact_before_observation)
    {
        return contact_before_observation < 2;
    }

    constexpr bool InterruptPlayerMovementOnContact(bool game_mode, bool enemy,
        bool panic, bool new_contact)
    {
        return game_mode && !enemy && !panic && new_contact;
    }

    // Static terrain eligibility only. Occupancy, slope/road AP costs and
    // per-order movement restrictions are handled by their respective callers.
    constexpr bool IsMovementTerrainPassable(int flags, bool hover,
        bool ignoresGroundTerrain, bool walks)
    {
        if (hover)
            return flags == 0 || flags == 0x70 || flags == 0x60;
        if (ignoresGroundTerrain)
            return true;
        return flags == 0 || flags == 0x70 || (flags == 0x90 && walks);
    }

    // All 75 classic EN tactical DTAs use MNN_NN or MNN_NNX names.
    // In particular, M06_06, M06_12, M06_13 and M09_13 have LESS THAN
    // 80% PLA00 tiles on their boundary rows. A grey-tile quota is not a
    // reliable way to identify original maps: apply recovered DOS limits
    // by original mission map identity, and leave DLC names (SNOW, etc.)
    // unrestricted by default.
    inline bool IsOriginalMissionMapStem(const std::string& stem)
    {
        if (stem.size() != 6 && stem.size() != 7) return false;
        auto asciiUpper = [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        };
        if (asciiUpper(stem[0]) != 'M' ||
            !std::isdigit(static_cast<unsigned char>(stem[1])) ||
            !std::isdigit(static_cast<unsigned char>(stem[2])) ||
            stem[3] != '_' ||
            !std::isdigit(static_cast<unsigned char>(stem[4])) ||
            !std::isdigit(static_cast<unsigned char>(stem[5])))
            return false;
        if (stem[1] == '0' && stem[2] == '0') return false; // DLC level 00
        return stem.size() == 6 || asciiUpper(stem[6]) == 'X';
    }

    inline bool IsWithinRetailNavigationEnvelope(int x, int y,
        int width, int height, bool hasRetailPadding)
    {
        if (x < 0 || y < 0 || x >= width || y >= height) return false;
        if (!hasRetailPadding || width < 10 || height < 25) return true;
        return x >= 2 && x < width - 3 &&
               y >= 8 && y < height - 14;
    }

    // SPELCROS.EXE 0x9c867 compares the ratios of expected attack strength
    // against retaliation for the AIR and GROUND portions of a player group.
    // It returns 1 iff AIR's ratio is strictly greater; otherwise 2.
    // Each damage contribution is max(0, 0x9b6c1(attacker, defender)).
    struct TacticalGroupFormEffect
    {
        int airAttack = 0, airRetaliation = 0, groundAttack = 0,
            groundRetaliation = 0;
        int airUnits = 0, groundUnits = 0;
    };

    inline int OriginalFormPreference(const TacticalGroupFormEffect& e)
    {
        auto ratio = [](int attack, int retaliation, int count) -> float
        {
            if (retaliation > 0)
                return static_cast<float>(attack) /
                       static_cast<float>(retaliation);
            return attack > 0 || count > 0 ? 1000000.0f : 0.0f;
        };
        return ratio(e.airAttack, e.airRetaliation, e.airUnits) >
               ratio(e.groundAttack, e.groundRetaliation, e.groundUnits) ?
               1 : 2;
    }

    // 0x7c9b8 without the random +/-5 rolls (AI estimation path passes 0):
    // quadratic hit chance for effective attack minus effective defence.
    inline int OriginalEstimatedHitChance(int attack, int defence)
    {
        if (attack <= 0) return 0;
        const int delta = attack - defence;
        if (delta > 14) return 100;
        if (delta >= 0)
            return 16 + (delta * delta * 84) / 196;
        if (delta < -10) return 1;
        const int mag = -delta;
        return 16 - (mag * mag * 16) / 100;
    }

    // Original branches 0x918f7 and 0x92dbe: action 7 (ground -> air)
    // when form comparison returns 1; action 8 (air -> ground) when 2.
    // A legal landing tile and enough AP are checked separately.
    enum class MagotarDecision { None, Land, TakeOff };

    // EN DOS file offsets (not LE object offsets): 0xbef01 (scout),
    // 0xbf551 (random/10/11/14), 0xc3202 (7/8) call the action-7
    // eligibility helper 0x5af23. The 2/3 and defence paths instead
    // call 0xcb467 before committing a combat form.
    enum class AIFlightPolicy { Disabled, Travel, Combat };

    constexpr bool AIFlightMayEngageDuringTravel(unsigned order)
    {
        // The DOS random/10/11/14 shared branch can become order 3
        // before selecting a flight action (0xbf47e..0xbf528).
        return order == 1 || order == 10 || order == 11 || order == 14;
    }

    constexpr AIFlightPolicy AIFlightPolicyForOrder(unsigned order, bool engaged)
    {
        if (order == 13)
            return AIFlightPolicy::Disabled;
        if (order == 6 || order == 7 || order == 8)
            return AIFlightPolicy::Travel;
        if (AIFlightMayEngageDuringTravel(order))
            return engaged ? AIFlightPolicy::Combat : AIFlightPolicy::Travel;
        // Preserve the existing combat behavior for the unresolved 0/9
        // paths and ordinary attack/defence. Do not invent new transitions.
        return AIFlightPolicy::Combat;
    }

    // DOS uses action 7/8, not a hardcoded Magotar type ID. The caller
    // must verify the reciprocal aircraft definition and action legality.
    constexpr MagotarDecision AIFlightAction(unsigned action_id, AIFlightPolicy policy,
        int current_preference = 0, int projected_preference = 0)
    {
        if (policy == AIFlightPolicy::Disabled)
            return MagotarDecision::None;
        if (policy == AIFlightPolicy::Travel)
            return action_id == 7 ? MagotarDecision::TakeOff : MagotarDecision::None;
        if (current_preference != projected_preference)
            return MagotarDecision::None;
        if (action_id == 7 && current_preference == 1)
            return MagotarDecision::TakeOff;
        if (action_id == 8 && current_preference == 2)
            return MagotarDecision::Land;
        return MagotarDecision::None;
    }

    // Do not let the generic offensive prepass interrupt joining or
    // retreating. Other orders keep their existing special behavior
    // until separately validated. Ordinary legal fire stays independent.
    constexpr bool AIAllowOffensiveSpecial(unsigned order)
    {
        return order != 7 && order != 8 && order != 13;
    }
    inline MagotarDecision OriginalMagotarAction(
        int typeId, int formPreference)
    {
        if (typeId == 47 && formPreference == 1)
            return MagotarDecision::TakeOff;
        if (typeId == 48 && formPreference == 2)
            return MagotarDecision::Land;
        return MagotarDecision::None;
    }
    // Reloaded safeguard: if the group comparator would reverse its advice
    // immediately after a morph, neither form has a stable advantage. Keep
    // the current form instead of paying AP for a landing/take-off loop.
    // This is a stability correction, NOT a claim of byte-exact DOS AI parity.
    inline MagotarDecision NonOscillatingMagotarAction(
        int typeId, int currentPreference, int projectedPreference)
    {
        return currentPreference == projectedPreference
            ? OriginalMagotarAction(typeId, currentPreference)
            : MagotarDecision::None;
    }
}
