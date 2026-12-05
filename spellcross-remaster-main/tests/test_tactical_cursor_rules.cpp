#include "../source/tactical_cursor_rules.h"
using namespace spellcross_tactical;
static_assert(ChooseTacticalCursor({0,0,0,0,0,0,0}) == TacticalCursor::Pointer);
static_assert(ChooseTacticalCursor({1,0,0,0,0,0,0}) == TacticalCursor::Move);
static_assert(ChooseTacticalCursor({0,1,0,0,0,0,0}) == TacticalCursor::Select);
static_assert(ChooseTacticalCursor({0,0,1,0,0,0,0}) == TacticalCursor::Attack);
static_assert(ChooseTacticalCursor({0,0,0,1,0,0,0}) == TacticalCursor::Attack);
static_assert(ChooseTacticalCursor({0,0,0,0,1,0,0}) == TacticalCursor::Attack);
static_assert(ChooseTacticalCursor({0,0,1,0,0,0,1}) == TacticalCursor::AttackGround);
static_assert(ChooseTacticalCursor({0,0,0,1,0,0,1}) == TacticalCursor::AttackAir);
static_assert(ChooseTacticalCursor({0,0,1,1,0,0,1}) == TacticalCursor::ChooseAttack);
static_assert(ChooseTacticalCursor({1,0,1,0,0,0,0}) == TacticalCursor::ChooseAction);
static_assert(ChooseTacticalCursor({0,1,0,1,0,0,1}) == TacticalCursor::ChooseAction);
static_assert(ChooseTacticalCursor({0,0,0,0,0,1,1}) == TacticalCursor::ChooseAction);
static_assert(ChooseTacticalCursor({1,0,1,1,0,0,1}) == TacticalCursor::ChooseAction);
// A normal player attack and a special kamikaze attack independently
// require WAIT; an idle shooter after its last shot must not get stuck.
static_assert(!TacticalCursorWaiting(false, false, false));
static_assert(TacticalCursorWaiting(true, false, false));
static_assert(TacticalCursorWaiting(false, true, false));
static_assert(TacticalCursorWaiting(false, false, true));
static_assert(TacticalCursorWaiting(true, true, false));
static_assert(!TacticalCursorWaiting(false, false, false)); // attack completed
int main() { return 0; }
