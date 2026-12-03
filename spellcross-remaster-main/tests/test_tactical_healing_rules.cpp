#include "../source/tactical_healing_rules.h"
#include <cassert>
using namespace spellcross_tactical::healing;
int main()
{
    auto a = Apply(2, 15, 987, 20);
    assert(a.active == 4 && a.wounded == 13 && a.damage == 0 && a.healed == 2);
    a = Apply(6, 11, 0, 20);
    assert(a.active == 12 && a.wounded == 5 && a.healed == 6);
    a = Apply(a.active, a.wounded, a.damage, 20);
    assert(a.active == 17 && a.wounded == 0 && a.healed == 5);
    for (int d = 0; d < 1000; ++d)
    {
        auto s = Apply(1, 0, d, 1);
        assert(s.active == 1 && s.wounded == 0);
        assert(s.healed == (d < 300 ? d : 300));
        assert(s.damage == d - s.healed);
    }
    assert(Apply(0, 15, 0, 20).healed == 0);
    assert(Apply(0, 0, 999, 1).healed == 0);
    assert(Apply(9, 0, 400, 20).damage == 400);
    assert(HitModifier(false, false) == 0);
    assert(HitModifier(false, true) == 30);
    assert(HitModifier(true, false) == -20);
    assert(HitModifier(true, true) == 10);
    for (int score = 0; score <= 100; ++score)
    {
        assert(AITargetWeight(score, false) == score);
        assert(AITargetWeight(score, true) == 2 * score);
    }
    // Exhaustive valid strength combinations: no dead men revived.
    for (int maximum = 2; maximum <= 100; ++maximum)
        for (int active = 1; active <= maximum; ++active)
            for (int wounded = 0; wounded <= maximum - active; ++wounded)
            {
                auto r = Apply(active, wounded, 999, maximum);
                assert(r.active + r.wounded == active + wounded);
                assert(r.healed == (std::min)(active, wounded));
                assert(r.damage == (wounded > 0 ? 0 : 999));
            }
}
