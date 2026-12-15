# AGENTS.md

## Project
- 1v1 card battle game in C++17; cards are loaded from JSON.
- Layout: src/core/ (game/core types), src/world/ (terrain), src/battle/ (battle/abilities), data/cards/ (card JSON files), data/terrain_rules.json (terrain bonus table), include/nlohmann/json.hpp (single-header JSON dependency), 	ests/ (self-test suite).

## Build
- Build command (from project root): g++ -std=c++17 -Wall -Wextra src/main.cpp -o game.exe
- The build must produce **zero warnings**.

## Test
- Run: 	ests\run_tests.bat nopause (non-interactive). Run it after **every** change in src/ or data/ and report the result.

## Safety
- Never run game.exe interactively. Only run it with finite redirected stdin and a 5-second hard timeout, from the project root.
- Never commit or push unless asked.
- Never edit data/cards/*.json unless asked.
- Never touch anything outside D:\game-card.

## Conventions
- English code comments, CRLF line endings, UTF-8 without BOM.
- Keep the existing code style.

## Rules implemented
- Player HP: 200. 3 actions per turn.
- Each monster may attack only once per turn (per-card flag hasAttackedThisTurn, reset by Card::onTurnStart() through Player::beginTurn()).
- Field limits: 3 monsters + 2 traps.
- Damage = ttack * terrain multiplier (rounded with std::lround).
- A dead monster costs its owner 10% of the monster's maxHp.
- Traps are single-use and stay on the field if their conditions are not met.
- Terrain bonuses come from data/terrain_rules.json (same +5, friendly pairs +2, hostile pairs -5, symmetric).

## Not implemented yet (do not implement unless asked)
- King summon/sacrifice rules.
- Win condition decision (beyond current basic behavior).
- Terrain effect on HP.
- Loading more than one card file.