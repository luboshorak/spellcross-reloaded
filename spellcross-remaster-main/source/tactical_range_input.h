#pragma once

// Standalone input policy: the held RMB is the retail movement overlay,
// while A/M are independent temporary keys with persistent SPACE fallback.
namespace spellcross_tactical
{
    enum class TemporaryRangeMode { None, Move, Attack };
    // SPACE cycles the persistent mode, never the temporary RMB/M/A view.
    constexpr int NextPersistentRangeMode(int current)
    {
        return current == 0 ? 1 : current == 1 ? 2 : 0;
    }
    inline TemporaryRangeMode RequestedRangeMode(bool rightPreview,
        bool moveKey, bool attackKey, bool groupMode)
    {
        if (groupMode) return TemporaryRangeMode::None;
        if (rightPreview) return TemporaryRangeMode::Move;
        if (attackKey) return TemporaryRangeMode::Attack;
        if (moveKey) return TemporaryRangeMode::Move;
        return TemporaryRangeMode::None;
    }
}
