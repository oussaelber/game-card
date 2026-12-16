#include <iostream>
#include <string>
#include <limits>
#include <cstdlib>
#include "core/Game.hpp"
#include "core/AttackDefenseCard.hpp"

// Reads an int safely; returns false (and clears the stream) on bad input
bool readInt(int& out) {
    if (!(std::cin >> out)) {
        if (std::cin.eof()) {
            std::cout << "Input closed. Exiting.\n";
            std::exit(0);
        }
        std::cin.clear();
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        return false;
    }
    return true;
}

// Prints all cards in a player's hand
void printHand(const Player& player) {
    std::cout << "\n--- " << player.name << "'s Hand ---\n";
    for (int i = 0; i < player.handSize(); i++) {
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(player.hand[i].get());
        if (card) {
            std::cout << i + 1 << ". [" << card->rarity << "] " << card->name
                      << " | ATK: " << card->attack
                      << " | HP: "  << card->hp
                      << (card->specialAbility != "none" ? " | Ability: " + card->specialAbility : "")
                      << (card->isTrap ? " | TRAP" : "") << "\n";
        }
    }
}

// Prints all monsters on a player's field
void printField(const Player& player) {
    std::cout << "\n--- " << player.name << "'s Field ---\n";
    if (player.fieldSize() == 0) {
        std::cout << "  (empty)\n";
        return;
    }
    for (int i = 0; i < player.fieldSize(); i++) {
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(player.field[i].get());
        if (card) {
            std::cout << i + 1 << ". " << card->name
                      << " | ATK: " << card->attack
                      << " | HP: "  << card->hp
                      << (card->specialAbility != "none" ? " | Ability: " + card->specialAbility : "")
                      << (card->poisonTurnsLeft > 0 ? " | (poisoned: " + std::to_string(card->poisonTurnsLeft) + " turns)" : "") << "\n";
        }
    }
}

// Prints action result messages
void printMessages(const ActionResult& result) {
    for (size_t i = 0; i < result.messages.size(); ++i) {
        std::cout << result.messages[i] << "\n";
    }
}

// Handles one player's turn interactively
void playTurn(Player& current, Player& opponent, Game& game) {
    std::cout << "\n=== " << current.name << "'s Turn ===\n";
    game.beginTurn(current);
    if (game.checkGameOver()) return;

    bool showState = true;
    while (current.actionsLeft > 0) {
        if (showState) {
            std::cout << "\n";
            std::cout << current.name << " HP: " << current.hp
                      << " | " << opponent.name << " HP: " << opponent.hp << "\n";
            std::cout << "Actions left: " << current.actionsLeft << "\n";
        }
        showState = true; // reset for next iteration

        std::cout << "\n1. Summon monster\n";
        std::cout << "2. Place trap\n";
        std::cout << "3. Attack\n";
        std::cout << "4. View field\n";
        std::cout << "5. End turn\n";
        std::cout << "Choice: ";

        int choice;
        if (!readInt(choice)) {
            std::cout << "Invalid input.\n";
            showState = false;
            continue;
        }

        if (choice == 1) {
            printHand(current);
            std::cout << "Choose card number (0 to cancel): ";
            int idx;
            if (!readInt(idx)) { std::cout << "Invalid input.\n"; showState = false; continue; }
            if (idx == 0) continue;
            ActionResult result = game.summonMonster(current, idx - 1);
            printMessages(result);
            if (result.ok) showState = true;
            else showState = false;

        } else if (choice == 2) {
            printHand(current);
            std::cout << "Choose trap number (0 to cancel): ";
            int idx;
            if (!readInt(idx)) { std::cout << "Invalid input.\n"; showState = false; continue; }
            if (idx == 0) continue;
            ActionResult result = game.placeTrap(current, idx - 1);
            printMessages(result);
            if (result.ok) showState = true;
            else showState = false;

        } else if (choice == 3) {
            if (current.fieldSize() == 0) {
                std::cout << "You have no monsters on the field!\n";
                showState = false;
                continue;
            }
            printField(current);
            std::cout << "Choose your monster (0 to cancel): ";
            int atkIdx;
            if (!readInt(atkIdx)) { std::cout << "Invalid input.\n"; showState = false; continue; }
            if (atkIdx == 0) continue;

            if (opponent.fieldSize() == 0) {
                std::cout << "Direct attack on " << opponent.name << "!\n";
                ActionResult result = game.attackPlayer(current, opponent, atkIdx - 1);
                printMessages(result);
                if (result.ok) showState = true;
                else showState = false;
            } else {
                printField(opponent);
                std::cout << "Choose target (0 to cancel): ";
                int defIdx;
                if (!readInt(defIdx)) { std::cout << "Invalid input.\n"; showState = false; continue; }
                if (defIdx == 0) continue;

                ActionResult result = game.attackMonster(current, opponent, atkIdx - 1, defIdx - 1);
                printMessages(result);
                if (result.ok) showState = true;
                else showState = false;
            }

        } else if (choice == 4) {
            printField(current);
            printField(opponent);
            showState = false;

        } else if (choice == 5) {
            std::cout << current.name << " ends their turn.\n";
            break;

        } else {
            std::cout << "Invalid choice.\n";
            showState = false;
        }
    }
}

int main() {
    std::cout << "Welcome to Card Battle!\n\n";
    std::cout << "Player 1 name: ";
    std::string name1;
    if (!(std::cin >> name1)) {
        std::cout << "Input closed. Exiting.\n";
        return 0;
    }
    std::cout << "Player 2 name: ";
    std::string name2;
    if (!(std::cin >> name2)) {
        std::cout << "Input closed. Exiting.\n";
        return 0;
    }

    Game game(name1, name2);
    game.terrain.loadRules("data/terrain_rules.json");
    int loaded = game.loadCards("data/cards/ocean_cards.json");
    if (loaded == 0) {
        std::cerr << "No cards were loaded from data/cards/ocean_cards.json. Run the game from the project folder (the one that contains data/).\n";
        return 1;
    }
    std::cout << "\nTerrain this match: " << game.terrain.getName() << "\n\n";

    while (!game.gameOver) {
        playTurn(game.player1, game.player2, game);
        if (game.checkGameOver()) break;
        if (game.checkDraw()) break;

        playTurn(game.player2, game.player1, game);
        if (game.checkGameOver()) break;
        if (game.checkDraw()) break;

        game.currentTurn++;
        if (game.checkDraw()) break;
    }

    std::cout << "\nThanks for playing!\n";
    return 0;
}
