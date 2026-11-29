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
