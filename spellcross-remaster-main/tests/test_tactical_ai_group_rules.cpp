#include "../source/tactical_ai_group_rules.h"

#include <cmath>
#include <iostream>

using namespace spellcross_tactical;

static_assert(AIBaseTilesPerTurn(49, 7) == 7);
static_assert(AIBaseTilesPerTurn(49, 6) == 8);
static_assert(AIBaseTilesPerTurn(6, 7) == 0);
static_assert(AIBaseTilesPerTurn(49, 0) == 0);
static_assert(AIBaseTilesPerTurn(-7, 7) == 0);

static_assert(AICompanyStrengthFraction(1, 10) == 0.5);
static_assert(AICompanyStrengthFraction(5, 10) == 0.5);
static_assert(AICompanyStrengthFraction(8, 10) == 0.8);
static_assert(AICompanyStrengthFraction(20, 10) == 1.0);
static_assert(AICompanyStrengthFraction(1, 0) == 1.0);

static_assert(AIGroupStrengthRatio(20.0, 20.0, 10, 1) == 10.0);
static_assert(AIGroupStrengthRatio(20.0, 20.0, 1, 10) == 1.0);
static_assert(AIGroupStrengthRatio(12.0, 8.0, 2, 2) == 1.5);
static_assert(AIGroupStrengthRatio(0.0, 0.0, 4, 1) == 1.0);
static_assert(AIGroupStrengthRatio(0.0, 2.0, 4, 1) == 0.0);
static_assert(AIGroupStrengthRatio(2.0, 0.0, 1, 4) == 2.0);
static_assert(AIGroupStrengthRatio(0.0, 0.0, 0, 4) == 1.0);
static_assert(AIGroupStrengthRatio(0.0, 0.0, 4, 0) == 1.0);

int main()
{
    // Six pairings. The advantage multiplier does not replace the original
    // Reloaded matchup estimate, which must still affect the result.
    const double own = 6.0 + 0.0 + 2.0 + 2.0 + 5.0 + 9.0;
    const double enemy = 1.0 + 3.0 + 0.0 + 4.0 + 2.0 + 8.0;
    const double ratio = AIGroupStrengthRatio(own, enemy, 3, 2);
    if (std::abs(ratio - 2.0) > 1e-9)
    {
        std::cerr << "Unexpected mixed-matchup force ratio: " << ratio << '\n';
        return 1;
    }
    std::cout << "Tactical AI group rules passed.\n";
}
