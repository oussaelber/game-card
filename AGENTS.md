## Localization
- All user-facing text goes through Localization::tr() / Localization::render() (src/core/Localization.hpp); Game/actions return Message {key,args} (no English text in game logic).
- To add a text: add the key to data/lang/en.json and to every other file in data/lang/ (copy the English text until translated). Placeholders are {0}, {1}, ...
- Language codes: en, ry (Darija, Latin letters), r (Arabic script, does not display in cmd.exe). Language files are UTF-8 without BOM; menuName must be ASCII-only for all languages.
- Tests check that all language files have the same keys and the same placeholders as en.json, and that keys used by main.cpp/Game.hpp/MonsterAbilities.hpp exist in en.json (dynamic terrain.<name> keys checked for all 7 terrains).

## UI
- Turn menu (numbers unchanged): 1 Summon monster, 2 Place trap, 3 Attack, 4 View hand and field, 5 End turn, 6 Sacrifice monster.
- Turn banner is printed by Game::beginTurn() (state.turn_banner); main.cpp does not print a separate turn header.
- State block is printed via Game::printState() (Turn, Terrain, one summary line per player with HP/Hand/Field/Deck, then one sacrifice line per player) at turn start and after a successful action that consumed an action point; it is not reprinted after view or invalid input. "Actions left" is printed after the state block.
- "View hand and field" shows current hand, current field, then opponent field and does not consume an action.
- Monsters that already attacked this turn show the localized "already attacked this turn" marker on their field line.

## King rules
- Constants live in Game: KING_RARE_SACRIFICES = 4, KING_LEGENDARY_SACRIFICES = 3.
- Sacrifice accepts only a living non-trap monster on the current player's own field; common, king and terrain None monsters are rejected. Only rare/legendary monsters count, in the counter for their own terrain (0..5); a successful sacrifice costs exactly one action, never applies a death penalty and never prints a defeat message.
- A king must be summoned from hand on its own terrain's counters: 4 rare or 3 legendary sacrifices. The legendary path is preferred when both are satisfied, and exactly that threshold is subtracted. A living king already on the current player's field blocks another king summon.
- A non-king summon is restricted only by living kings: if only the current player has one, no non-king summon is allowed; if both players have one, only a legendary monster can be summoned and only when no other living non-king monster is on the current player's field; if only the opponent has one, there is no restriction.
- Monsters obtained through the stealing trap are exempt: they do not go through Game::summonMonster, so they never trigger or count as a new summon for these king restrictions.
- When any removeDeadMonsters path removes a king, its owner gets skipNextTurn and a localized king-defeat message is returned. The skipped turn is consumed before playTurn/startTurn by Game::consumeSkipTurn() (clears the flag, returns true, prints nothing); main.cpp/Game::run print tr("msg.turn_skipped", {name}) exactly once when it returns true, do not call startTurn, and do not reset poison or per-turn flags.

## Not implemented yet (do not implement unless asked)
- Not implemented yet: other terrains' cards.
