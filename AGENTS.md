# AGENTS.md

## Project
- 1v1 card battle game in C++17; cards are loaded from JSON.
- Layout: `src/core/` (game/core types), `src/world/` (terrain), `src/battle/` (battle/abilities), `data/cards/` (card JSON files), `data/terrain_rules.json` (terrain bonus table), `include/nlohmann/json.hpp` (single-header JSON dependency), `tests/` (self-test suite).

## Build
- Build command (from project root): `g++ -std=c++17 -Wall -Wextra src/main.cpp -o game.exe`
- The build must produce **zero warnings**.

## Test
- Run: `tests\run_tests.bat nopause` (non-interactive). Run it after **every** change in `src/` or `data/` and report the result.

## Safety
- Never run `game.exe` interactively. Only run it with finite redirected stdin and a 5-second hard timeout, from the project root.
- Never commit or push unless asked.
- Never edit `data/cards/*.json` unless asked.
- Never touch anything outside `D:\game-card`.

## Conventions
- English code comments, CRLF line endings, UTF-8 without BOM.
- Keep the existing code style.

## Rules implemented
- Player HP: 200. 3 actions per turn.
- Each monster may attack only once per turn (per-card flag `hasAttackedThisTurn`, reset by `Card::onTurnStart()` through `Player::beginTurn()`).
- A monster may attack the enemy player directly only when the enemy field is empty and it was not summoned this turn (`summonedThisTurn`, reset in `onTurnStart()` together with `hasAttackedThisTurn`).
- Hand of 7: refilled right when a card leaves it (summon/trap); no per-turn draw.
- Field slots are separate from the hand: 3 monsters + 2 traps.
- Damage = `lround(attack * (100 + percent) / 100.0)`, where `percent` is terrain bonus plus monster auras, for monster-vs-monster and direct attacks.
- A dead monster costs its owner a per-card percent of the monster's `maxHp` (default 10%).
- Traps are single-use and stay on the field if their conditions are not met; traps also trigger on direct attacks (block/reflect/steal as defined).
- Reflected damage = the full incoming damage (the 5% is only the chance of reflecting).
- Terrain bonuses come from `data/terrain_rules.json` (same +5, friendly pairs +2, hostile pairs -5, symmetric).
- Actions live in `Game` (`summonMonster, placeTrap, attackMonster, attackPlayer, removeDeadMonsters`) and `main.cpp` only handles input/output.
- Draw only when nobody can act (empty hands and fields) or after 100 rounds; otherwise the game goes on until a player reaches 0 HP.

## Monster abilities
- Data-driven monster abilities live in `src/battle/MonsterAbilities.hpp`: Ocean Pressure (`commonPercent`, `otherPercent`), Tide Shell (`reducePercent`), Balance (no params), Drowning Poison (`damage`, `turns`), Abyss Command (`attackPercent`), Hunt (`bonusPercent`, `belowHpPercent`).
- Percent bonuses are additive: `terrain bonus + auras`; damage is `lround(attack * (100 + percent) / 100.0)`. Ocean Pressure and Abyss Command take the largest matching source and do not stack.
- Tide Shell reduces attack damage (including reflected damage) by `reducePercent`; Balance changes only the target's CURRENT hp; Drowning Poison ignores Tide Shell and never stacks (it refreshes).
- Every new ability must be added to `MonsterAbilities.hpp`, to the known-ability list in tests, and to this section.

## Not implemented yet (do not implement unless asked)
- Not implemented yet: king summon/sacrifice rules, other terrains' cards.
