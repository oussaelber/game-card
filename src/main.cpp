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
                      << (card->isTrap ? " | TRAP" : "") << "\n";
        }
    }
}

// Prints all monsters on a player's field
void printField(const Player& player) {
    std::cout << "\n--- " << player.name << "'s Field ---\n";
    if (player.field.empty()) { std::cout << "(empty)\n"; return; }
    for (int i = 0; i < player.fieldSize(); i++) {
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(player.field[i].get());
        if (card) {
            std::cout << i + 1 << ". " << card->name
                      << " | ATK: " << card->attack
                      << " | HP: "  << card->hp
                      << (card->hasAttackedThisTurn ? " | (already attacked)" : "") << "\n";
        }
    }
}

// Removes dead monsters (hp <= 0) from a player's field
void removeDeadMonsters(Player& player) {
    for (int i = player.fieldSize() - 1; i >= 0; i--) {
        AttackDefenseCard* m = dynamic_cast<AttackDefenseCard*>(player.field[i].get());
        if (m && m->hp <= 0) {
            std::cout << m->name << " has been defeated!\n";
            player.field.erase(player.field.begin() + i);
        }
    }
}

// Handles one player's full turn
void playTurn(Player& current, Player& opponent, Game& game) {
    game.beginTurn(current);

    bool showState = true;
    while (current.actionsLeft > 0) {
        if (showState) { game.printState(); showState = false; }
        std::cout << "\n[" << current.name << "] Actions left: " << current.actionsLeft << "\n";
        std::cout << "1. View hand\n2. Summon monster\n3. Place trap\n4. Attack\n5. End turn\nChoose: ";

        int choice;
        if (!readInt(choice)) { std::cout << "Invalid input!\n"; continue; }

        if (choice == 1) {
            // Viewing the hand does not use an action
            printHand(current);

        } else if (choice == 2) {
            printHand(current);
            std::cout << "Choose card number to summon (0 to cancel): ";
            int idx;
            if (!readInt(idx) || idx < 1 || idx > current.handSize()) continue;
            idx--;
            AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(current.hand[idx].get());
            if (!card || card->isTrap) { std::cout << "This is not a monster card!\n"; continue; }
            // Check the limit BEFORE moving the card, otherwise the card is lost
            if (current.fieldSize() >= Player::MAX_MONSTERS) {
                std::cout << "Field is full (max " << Player::MAX_MONSTERS << ")!\n";
                continue;
            }
            current.summonMonster(std::move(current.hand[idx]));
            current.hand.erase(current.hand.begin() + idx);
            current.useAction();
            std::cout << "Monster summoned!\n";
            showState = true;

        } else if (choice == 3) {
            printHand(current);
            std::cout << "Choose trap card number (0 to cancel): ";
            int idx;
            if (!readInt(idx) || idx < 1 || idx > current.handSize()) continue;
            idx--;
            AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(current.hand[idx].get());
            if (!card || !card->isTrap) { std::cout << "This is not a trap card!\n"; continue; }
            // Check the limit BEFORE moving the card, otherwise the card is lost
            if (static_cast<int>(current.traps.size()) >= Player::MAX_TRAPS) {
                std::cout << "Trap field is full (max " << Player::MAX_TRAPS << ")!\n";
                continue;
            }
            current.placeTrap(std::move(current.hand[idx]));
            current.hand.erase(current.hand.begin() + idx);
            current.useAction();
            std::cout << "Trap placed!\n";
            showState = true;

        } else if (choice == 4) {
            if (current.field.empty())  { std::cout << "No monsters on field!\n"; continue; }
            if (opponent.field.empty()) { std::cout << "No enemy monsters to attack!\n"; continue; }

            printField(current);
            std::cout << "Choose your monster (number): ";
            int atkIdx;
            if (!readInt(atkIdx) || atkIdx < 1 || atkIdx > current.fieldSize()) continue;
            atkIdx--;

            AttackDefenseCard* attacker = dynamic_cast<AttackDefenseCard*>(current.field[atkIdx].get());
            if (!attacker) continue;
            if (attacker->hasAttackedThisTurn) { std::cout << "This monster already attacked this turn!\n"; continue; }

            printField(opponent);
            std::cout << "Choose enemy monster to attack (number): ";
            int defIdx;
            if (!readInt(defIdx) || defIdx < 1 || defIdx > opponent.fieldSize()) continue;
            defIdx--;

            AttackDefenseCard* defender = dynamic_cast<AttackDefenseCard*>(opponent.field[defIdx].get());
            if (attacker && defender) {
                BattleSystem::attack(current, opponent, *attacker, *defender, game.terrain);
                attacker->hasAttackedThisTurn = true;
                current.useAction();
                // Both sides can lose a monster (reflected damage can kill the attacker)
                removeDeadMonsters(opponent);
                removeDeadMonsters(current);
                showState = true;
            }

        } else if (choice == 5) {
            break;
        }

        if (game.checkGameOver()) return;
    }
}

int main() {
    std::cout << "=== Card Battle Game ===\n";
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
        if (game.player1.deck.isEmpty() && game.player2.deck.isEmpty()) {
            std::cout << "Both decks are empty - Draw!\n";
            break;
        }

        playTurn(game.player2, game.player1, game);
        if (game.checkGameOver()) break;
        if (game.player1.deck.isEmpty() && game.player2.deck.isEmpty()) {
            std::cout << "Both decks are empty - Draw!\n";
            break;
        }

        game.currentTurn++;
    }
    return 0;
}
