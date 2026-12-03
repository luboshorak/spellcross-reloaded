#include "../source/tactical_movement_presentation.h"
#include <cassert>
#include <initializer_list>
using namespace spellcross_tactical::movement;
int main()
{
    assert(Current(false) == Mode::Jump && Current(true) == Mode::Jump);
    Set(false, Mode::Normal); Set(true, Mode::Fast);
    assert(Current(false) == Mode::Normal && Current(true) == Mode::Fast);
    for (bool enemy : {false, true})
        for (int row = 0; row < 3; ++row)
        {
            const auto hit = OptionAt(OptionColumnX(enemy) + 41, OptionRowY(row) + 8);
            assert(hit.valid && hit.enemy == enemy && hit.mode == FromConfig(row));
        }
    assert(!OptionAt(99, 60).valid);
    assert(!OptionAt(10, 60).valid);
    assert(!OptionAt(16, 52).valid);
    assert(!OptionAt(16, 101).valid);
    assert(!OptionAt(200, 80).valid);
    assert(FromConfig(-1) == Mode::Jump && FromConfig(999) == Mode::Jump);
    assert(FromConfig(0) == Mode::Normal && FromConfig(1) == Mode::Fast && FromConfig(2) == Mode::Jump);
    for (auto mode : {Mode::Normal, Mode::Fast, Mode::Jump})
    {
        int phase = 0, ticks = 0;
        while (phase < TilePhase)
        {
            phase = Advance(phase, mode); ++ticks;
            assert(phase <= TilePhase);
            assert(Offset(80, phase) == -Offset(-80, phase));
        }
        assert(ticks == (mode == Mode::Normal ? 8 : mode == Mode::Fast ? 4 : 1));
        assert(Offset(80, phase) == 80 && Offset(-42, phase) == -42);
    }
    assert(ShouldInterpolate(Mode::Normal, true, true, true));
    assert(ShouldInterpolate(Mode::Fast, true, true, true));
    assert(!ShouldInterpolate(Mode::Jump, true, true, true));
    assert(!ShouldInterpolate(Mode::Normal, true, false, true));
    assert(!ShouldInterpolate(Mode::Normal, true, true, false));
    assert(!ShouldInterpolate(Mode::Normal, false, true, true));
}
