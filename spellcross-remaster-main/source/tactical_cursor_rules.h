#pragma once

namespace spellcross_tactical
{
enum class TacticalCursor { Pointer, Move, Select, Attack, AttackGround, AttackAir, ChooseAttack, ChooseAction };

struct CursorChoices
{
    bool move, select, ground, air, attack, layered_select, stacked;
};

// Separate two valid fire layers from a genuine choice between different
// actions. An unambiguous single target uses the plain retail crosshair;
// layer-specific arrows identify which occupant can be fired upon.
constexpr TacticalCursor ChooseTacticalCursor(CursorChoices c)
{
    const bool fire = c.ground || c.air || c.attack;
    const int types = int(c.move) + int(c.select || c.layered_select) + int(fire);
    if (types > 1 || c.layered_select) return TacticalCursor::ChooseAction;
    if (c.ground && c.air) return TacticalCursor::ChooseAttack;
    if (fire)
    {
        if (c.stacked && c.ground) return TacticalCursor::AttackGround;
        if (c.stacked && c.air) return TacticalCursor::AttackAir;
        return TacticalCursor::Attack;
    }
    if (c.select) return TacticalCursor::Select;
    if (c.move) return TacticalCursor::Move;
    return TacticalCursor::Pointer;
}
}
