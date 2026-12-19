#include <iostream>
#include <string>
#include <limits>
#include <cstdlib>
#include <vector>
#include "core/Game.hpp"
#include "core/AttackDefenseCard.hpp"
#include "core/Localization.hpp"

static bool isInputClosed() {
    return std::cin.eof();
}

// Reads an int safely; returns false (and clears the stream) on bad input.
bool readInt(int& out) {
    if (!(std::cin >> out)) {
        if (std::cin.eof()) {
            return false;
        }
        std::cin.clear();
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        return false;
    }
    return true;
}

static std::string getArgValue(int argc, char* argv[], const std::string& name) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (argv[i] == name) return argv[i + 1];
    }
    return "";
}

static bool loadLanguage(const std::string& code, const std::vector<LanguageInfo>& languages) {
    std::string selectedPath;
    std::string fallbackPath;
    for (size_t i = 0; i < languages.size(); ++i) {
        if (languages[i].code == "en") fallbackPath = languages[i].path;
        if (languages[i].code == code) selectedPath = languages[i].path;
    }
    if (fallbackPath.empty() || selectedPath.empty()) return false;

    Localization& loc = Localization::get();
    if (!loc.loadFallback(fallbackPath)) return false;
    if (!loc.load(selectedPath)) return false;
    return true;
}

static std::string chooseLanguage(int argc, char* argv[]) {
    const std::string langDir = "data/lang";
    std::vector<LanguageInfo> languages = Localization::discover(langDir);

    std::string fallbackPath;
    for (size_t i = 0; i < languages.size(); ++i) {
        if (languages[i].code == "en") {
            fallbackPath = languages[i].path;
            break;
        }
    }
    if (fallbackPath.empty()) {
        std::cerr << "Error: could not load language file: " << langDir << "/en.json\n";
        std::exit(1);
    }

    std::string requested = getArgValue(argc, argv, "--lang");
    if (!requested.empty()) {
        bool known = false;
        for (size_t i = 0; i < languages.size(); ++i) {
            if (languages[i].code == requested) { known = true; break; }
        }
        if (known && loadLanguage(requested, languages)) return requested;
        // Unknown code: fall back to interactive menu.
    }

    if (languages.size() == 1) {
        if (!loadLanguage(languages[0].code, languages)) {
            std::cerr << "Error: could not load language file: " << languages[0].path << "\n";
            std::exit(1);
        }
        return languages[0].code;
    }

    while (true) {
        std::cout << "Choose your language / Khtar logha:\n";
        for (size_t i = 0; i < languages.size(); ++i) {
            std::cout << (i + 1) << ". " << languages[i].menuName << "\n";
        }
        std::cout << "Choose: ";
        int choice = 0;
        if (!readInt(choice)) {
            if (isInputClosed()) {
                std::cout << "Input closed. Exiting.\n";
                std::exit(0);
            }
            continue;
        }
        if (choice >= 1 && choice <= static_cast<int>(languages.size())) {
            const LanguageInfo& selected = languages[static_cast<size_t>(choice - 1)];
            if (loadLanguage(selected.code, languages)) return selected.code;
            std::cerr << "Error: could not load language file: " << selected.path << "\n";
            std::exit(1);
        }
    }
}

// Prints all cards in a player's hand
void printHand(const Player& player) {
    const Localization& loc = Localization::get();
    std::cout << "\n" << loc.tr("state.hand_header", {player.name}) << "\n";
    for (int i = 0; i < player.handSize(); i++) {
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(player.hand[i].get());
        if (card) {
            const std::string idx = std::to_string(i + 1);
            const std::string atk = std::to_string(card->attack);
            const std::string hp = std::to_string(card->hp);
            if (card->isTrap) {
                if (card->specialAbility != "none") {
                    std::cout << loc.tr("state.hand_card_ability_trap", {idx, card->rarity, card->name, atk, hp, card->specialAbility}) << "\n";
                } else {
                    std::cout << loc.tr("state.hand_card_trap", {idx, card->rarity, card->name, atk, hp}) << "\n";
                }
            } else {
                if (card->specialAbility != "none") {
                    std::cout << loc.tr("state.hand_card_ability", {idx, card->rarity, card->name, atk, hp, card->specialAbility}) << "\n";
                } else {
                    std::cout << loc.tr("state.hand_card", {idx, card->rarity, card->name, atk, hp}) << "\n";
                }
            }
        }
    }
}

// Prints all monsters on a player's field
void printField(const Player& player) {
    const Localization& loc = Localization::get();
    std::cout << "\n" << loc.tr("state.field_header", {player.name}) << "\n";
    if (player.fieldSize() == 0) {
        std::cout << loc.tr("state.field_empty") << "\n";
        return;
    }
    for (int i = 0; i < player.fieldSize(); i++) {
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(player.field[i].get());
        if (card) {
            const std::string idx = std::to_string(i + 1);
            const std::string atk = std::to_string(card->attack);
            const std::string hp = std::to_string(card->hp);
            const std::string attackedSuffix = card->hasAttackedThisTurn ? loc.tr("state.already_attacked") : "";
            if (card->poisonTurnsLeft > 0) {
                const std::string turns = std::to_string(card->poisonTurnsLeft);
                if (card->specialAbility != "none") {
                    std::cout << loc.tr("state.field_card_ability_poisoned", {idx, card->name, atk, hp, card->specialAbility, turns}) << attackedSuffix << "\n";
                } else {
                    std::cout << loc.tr("state.field_card_poisoned", {idx, card->name, atk, hp, turns}) << attackedSuffix << "\n";
                }
            } else {
                if (card->specialAbility != "none") {
                    std::cout << loc.tr("state.field_card_ability", {idx, card->name, atk, hp, card->specialAbility}) << attackedSuffix << "\n";
                } else {
                    std::cout << loc.tr("state.field_card", {idx, card->name, atk, hp}) << attackedSuffix << "\n";
                }
            }
        }
    }
}

// Prints action result messages
void printMessages(const ActionResult& result) {
    const Localization& loc = Localization::get();
    for (size_t i = 0; i < result.messages.size(); ++i) {
        std::cout << loc.render(result.messages[i]) << "\n";
    }
}

// Handles one player's turn interactively
void playTurn(Player& current, Player& opponent, Game& game) {
    const Localization& loc = Localization::get();
    game.beginTurn(current);
    if (game.checkGameOver()) return;

    bool showState = true;
    while (current.actionsLeft > 0) {
        if (showState) {
            std::cout << "\n";
            game.printState();
            std::cout << loc.tr("state.actions_left", {std::to_string(current.actionsLeft)}) << "\n";
        }
        showState = true; // reset for next iteration

        std::cout << "\n" << loc.tr("menu.summon_monster") << "\n";
        std::cout << loc.tr("menu.place_trap") << "\n";
        std::cout << loc.tr("menu.attack") << "\n";
        std::cout << loc.tr("menu.view_field") << "\n";
        std::cout << loc.tr("menu.end_turn") << "\n";
        std::cout << loc.tr("menu.sacrifice") << "\n";
        std::cout << loc.tr("menu.choice");

        int choice;
        if (!readInt(choice)) {
            if (isInputClosed()) {
                std::cout << loc.tr("error.input_closed") << "\n";
                std::exit(0);
            }
            std::cout << loc.tr("msg.invalid_input") << "\n";
            showState = false;
            continue;
        }

        if (choice == 1) {
            printHand(current);
            std::cout << loc.tr("prompt.choose_card_cancel");
            int idx;
            if (!readInt(idx)) {
                if (isInputClosed()) { std::cout << loc.tr("error.input_closed") << "\n"; std::exit(0); }
                std::cout << loc.tr("msg.invalid_input") << "\n"; showState = false; continue;
            }
            if (idx == 0) continue;
            ActionResult result = game.summonMonster(current, idx - 1);
            printMessages(result);
            showState = result.ok;

        } else if (choice == 2) {
            printHand(current);
            std::cout << loc.tr("prompt.choose_trap_cancel");
            int idx;
            if (!readInt(idx)) {
                if (isInputClosed()) { std::cout << loc.tr("error.input_closed") << "\n"; std::exit(0); }
                std::cout << loc.tr("msg.invalid_input") << "\n"; showState = false; continue;
            }
            if (idx == 0) continue;
            ActionResult result = game.placeTrap(current, idx - 1);
            printMessages(result);
            showState = result.ok;

        } else if (choice == 3) {
            if (current.fieldSize() == 0) {
                std::cout << loc.tr("msg.no_monsters_on_field") << "\n";
                showState = false;
                continue;
            }
            printField(current);
            std::cout << loc.tr("prompt.choose_monster_cancel");
            int atkIdx;
            if (!readInt(atkIdx)) {
                if (isInputClosed()) { std::cout << loc.tr("error.input_closed") << "\n"; std::exit(0); }
                std::cout << loc.tr("msg.invalid_input") << "\n"; showState = false; continue;
            }
            if (atkIdx == 0) continue;

            if (opponent.fieldSize() == 0) {
                std::cout << loc.tr("msg.direct_attack", {opponent.name}) << "\n";
                ActionResult result = game.attackPlayer(current, opponent, atkIdx - 1);
                printMessages(result);
                showState = result.ok;
            } else {
                printField(opponent);
                std::cout << loc.tr("prompt.choose_target_cancel");
                int defIdx;
                if (!readInt(defIdx)) {
                    if (isInputClosed()) { std::cout << loc.tr("error.input_closed") << "\n"; std::exit(0); }
                    std::cout << loc.tr("msg.invalid_input") << "\n"; showState = false; continue;
                }
                if (defIdx == 0) continue;

                ActionResult result = game.attackMonster(current, opponent, atkIdx - 1, defIdx - 1);
                printMessages(result);
                showState = result.ok;
            }

        } else if (choice == 4) {
            printHand(current);
            printField(current);
            printField(opponent);
            showState = false;

        } else if (choice == 5) {
            std::cout << loc.tr("msg.ends_turn", {current.name}) << "\n";
            break;

        } else if (choice == 6) {
            printField(current);
            std::cout << loc.tr("prompt.choose_sacrifice_cancel");
            int idx;
            if (!readInt(idx)) {
                if (isInputClosed()) { std::cout << loc.tr("error.input_closed") << "\n"; std::exit(0); }
                std::cout << loc.tr("msg.invalid_input") << "\n"; showState = false; continue;
            }
            if (idx == 0) continue;
            ActionResult result = game.sacrificeMonster(current, idx - 1);
            printMessages(result);
            showState = result.ok;

        } else {
            std::cout << loc.tr("msg.invalid_choice") << "\n";
            showState = false;
        }
    }
}

int main(int argc, char* argv[]) {
    chooseLanguage(argc, argv);
    const Localization& loc = Localization::get();

    std::cout << loc.tr("game.welcome") << "\n\n";
    std::cout << loc.tr("prompt.player1_name");
    std::string name1;
    if (!(std::cin >> name1)) {
        std::cout << loc.tr("error.input_closed") << "\n";
        return 0;
    }
    std::cout << loc.tr("prompt.player2_name");
    std::string name2;
    if (!(std::cin >> name2)) {
        std::cout << loc.tr("error.input_closed") << "\n";
        return 0;
    }

    Game game(name1, name2);
    game.terrain.loadRules("data/terrain_rules.json");
    int loaded = game.loadCards("data/cards/ocean_cards.json");
    if (loaded == 0) {
        std::cerr << loc.tr("error.no_cards_loaded") << "\n";
        return 1;
    }
    std::cout << "\n" << loc.tr("game.terrain_this_match", {loc.tr("terrain." + game.terrain.getName())}) << "\n\n";

    while (!game.gameOver) {
        if (game.consumeSkipTurn(game.player1)) {
            std::cout << loc.tr("msg.turn_skipped", {game.player1.name}) << "\n";
        } else {
            playTurn(game.player1, game.player2, game);
            if (game.checkGameOver()) break;
            if (game.checkDraw()) break;
        }

        if (game.consumeSkipTurn(game.player2)) {
            std::cout << loc.tr("msg.turn_skipped", {game.player2.name}) << "\n";
        } else {
            playTurn(game.player2, game.player1, game);
            if (game.checkGameOver()) break;
            if (game.checkDraw()) break;
        }

        game.currentTurn++;
        if (game.checkDraw()) break;
    }

    std::cout << "\n" << loc.tr("game.thanks") << "\n";
    return 0;
}
