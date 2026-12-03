#pragma once

namespace spellcross_tactical::movement
{
enum class Mode : int { Normal = 0, Fast = 1, Jump = 2 };
constexpr Mode FromConfig(long value)
{
    return value == 0 ? Mode::Normal : value == 1 ? Mode::Fast : Mode::Jump;
}

// EN SPELCROS.EXE 0x9DD4D..0x9DD64: normal step 2, fast step 4.
// Normalize the retail sub-tile coordinate to 16 phase units. The SR
// 30 ms animation clock is not a calibrated DOS wall-clock measurement.
inline constexpr int TilePhase = 16;
constexpr int Advance(int phase, Mode mode)
{
    const int increment = mode == Mode::Normal ? 2 : mode == Mode::Fast ? 4 : TilePhase;
    const int next = phase + increment;
    return next >= TilePhase ? TilePhase : next;
}
constexpr bool ShouldInterpolate(Mode mode, bool tactical, bool source_visible,
                                 bool destination_visible)
{
    return tactical && mode != Mode::Jump && source_visible && destination_visible;
}
constexpr int Offset(int displacement, int phase)
{
    return displacement * phase / TilePhase;
}

struct Preferences { Mode alliance = Mode::Jump; Mode other_side = Mode::Jump; };
inline Preferences& MutablePreferences()
{
    static Preferences value;
    return value;
}
inline Mode Current(bool enemy)
{
    return enemy ? MutablePreferences().other_side : MutablePreferences().alliance;
}
inline void Set(bool enemy, Mode mode)
{
    (enemy ? MutablePreferences().other_side : MutablePreferences().alliance) = mode;
}
}
