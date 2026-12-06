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

// Quick selection categories are weapon/role categories, not JEDNOTKY.DEF
// light/armored target classes. Retail IDs match both supported editions.
// In particular an armored chassis does not imply artillery.
namespace spellcross_tactical
{
    enum QuickUnitClass : int
    {
        QuickInfantry, QuickTransport, QuickTank, QuickArtillery,
        QuickAntiAir, QuickRadar, QuickAir, QuickOther
    };

    constexpr QuickUnitClass QuickCategory(int id, bool airborne, bool radar)
    {
        // Mobile infantry transforms between retail records 7 and 8.
        // Match the tactical engine's live air/ground layer, not purchase class.
        if (id == 7 || id == 8) return airborne ? QuickAir : QuickInfantry;
        if (id >= 0 && id <= 9) return QuickInfantry;
        if (id == 15 || id == 16 || (id >= 18 && id <= 20) ||
            id == 33 || id == 34) return QuickTransport;
        if ((id >= 10 && id <= 14) || id == 17 ||
            id == 35 || id == 36 || id == 73) return QuickTank;
        if (id >= 24 && id <= 28) return QuickArtillery;
        if (id >= 21 && id <= 23) return QuickAntiAir;
        if (id == 30 || id == 31) return QuickRadar;
        if (id == 32) return QuickAir;
        // Scenario/custom units without a known retail category: use only
        // unambiguous air/radar capabilities, never the armored target flag.
        if (radar) return QuickRadar;
        if (airborne) return QuickAir;
        return QuickOther;
    }

    // Transformations change a record ID, not the underlying company type.
    // These are explicit paired states from the original action definitions,
    // not comparisons of translated display names.
    constexpr int QuickTypeFamily(int id)
    {
        if (id == 8) return 7;   // Mobile infantry, airborne/landed
        if (id == 36) return 35; // UDES turret states
        if (id == 73) return 17; // Destructor fortress/mobile states
        return id;
    }

    constexpr bool QuickSameType(int left, int right)
    {
        return left >= 0 && right >= 0 &&
            QuickTypeFamily(left) == QuickTypeFamily(right);
    }

    // Scout is an overlapping role, not an exclusive unit category.
    // The player decides whether experience/upgrades make a scout suitable.
    constexpr int QuickScout = 10;
    constexpr int QuickSelectionCount = 11;
    constexpr bool QuickIsScout(int type)
    {
        const int family = QuickTypeFamily(type);
        return family == 2 || family == 29 || family == 32 || family == 35;
    }

    constexpr bool QuickSelectionMatches(int cell, QuickUnitClass category,
        int type, int reference)
    {
        return cell == 8 || (cell == 9 && QuickSameType(type, reference)) ||
            (cell == QuickScout && QuickIsScout(type)) ||
            (cell >= 0 && cell < 8 && cell == category);
    }

    static_assert(QuickIsScout(2), "Rangers");
    static_assert(QuickIsScout(29), "Hummer");
    static_assert(QuickIsScout(32), "MI24");
    static_assert(QuickIsScout(35) && QuickIsScout(36), "Both UDES states");
    static_assert(!QuickIsScout(17) && !QuickIsScout(73), "Destructor is not a scout");
    static_assert(!QuickIsScout(7) && !QuickIsScout(8), "Mobile infantry is not a scout");
    static_assert(!QuickIsScout(0) && !QuickIsScout(30) && !QuickIsScout(80), "Other units excluded");
    static_assert(QuickSelectionMatches(QuickScout, QuickTank, 36, -1), "Scout needs no reference");
    static_assert(QuickSelectionMatches(2, QuickTank, 36, -1), "UDES remains a tank");
    static_assert(QuickSelectionMatches(QuickScout, QuickOther, 29, -1) &&
        QuickSelectionMatches(7, QuickOther, 29, -1), "Hummer remains Other");
    static_assert(QuickSelectionMatches(QuickScout, QuickAir, 32, -1) &&
        QuickSelectionMatches(6, QuickAir, 32, -1), "MI24 remains Air");
    static_assert(QuickSelectionMatches(QuickScout, QuickInfantry, 2, -1) &&
        QuickSelectionMatches(0, QuickInfantry, 2, -1), "Rangers remain Infantry");

    static_assert(QuickCategory(7, false, false) == QuickInfantry, "Mobile infantry landed");
    static_assert(QuickCategory(8, true, false) == QuickAir, "Mobile infantry airborne");
    static_assert(QuickSameType(7, 8), "Mobile infantry remains the same type");
    static_assert(QuickSameType(35, 36), "UDES remains the same type");
    static_assert(QuickSameType(17, 73), "Destructor remains the same type");
    static_assert(!QuickSameType(11, 12), "Abrams is not Leopard");
    static_assert(!QuickSameType(30, 31), "Different radar models");
    static_assert(!QuickSameType(11, -1), "No reference means no selection");
    static_assert(QuickSelectionMatches(6, QuickCategory(8, true, false), 8, 7),
        "Air selection includes airborne mobile infantry");
    static_assert(!QuickSelectionMatches(0, QuickCategory(8, true, false), 8, 7),
        "Infantry selection excludes airborne mobile infantry");
    static_assert(QuickSelectionMatches(9, QuickAir, 8, 7),
        "Same type includes both mobile infantry states");

    static_assert(QuickCategory(23, false, false) == QuickAntiAir, "Roland");
    static_assert(QuickCategory(22, false, false) == QuickAntiAir, "Gepard");
    static_assert(QuickCategory(21, false, false) == QuickAntiAir, "AMX13");
    static_assert(QuickCategory(17, false, false) == QuickTank, "Destructor");
    static_assert(QuickCategory(73, false, false) == QuickTank, "Destructor fortress");
    static_assert(QuickCategory(35, false, false) == QuickTank, "UDES folded");
    static_assert(QuickCategory(36, false, false) == QuickTank, "UDES deployed");
    static_assert(QuickCategory(11, false, false) == QuickTank, "Abrams");
    static_assert(QuickCategory(25, false, false) == QuickArtillery, "Light artillery");
    static_assert(QuickCategory(28, false, false) == QuickArtillery, "MLRS");
    static_assert(QuickCategory(5, false, false) == QuickInfantry, "Mortar infantry");
    static_assert(QuickCategory(32, false, false) == QuickAir, "MI24");
    static_assert(QuickCategory(30, false, true) == QuickRadar, "Radar 1R");
    static_assert(QuickCategory(29, false, false) == QuickOther, "Hummer");
    static_assert(QuickCategory(80, false, false) == QuickOther, "Convoy");
    static_assert(QuickCategory(999, false, false) == QuickOther, "Unknown ground unit");
}
