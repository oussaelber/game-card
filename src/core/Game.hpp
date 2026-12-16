#pragma once
#include <string>
#include <iostream>
#include <vector>
#include "Player.hpp"
#include "CardLoader.hpp"
#include "AttackDefenseCard.hpp"
#include "../world/Terrain.hpp"
#include "../battle/BattleSystem.hpp"

// Result of a player action: ok tells whether it was performed; messages are lines to show to the player
struct ActionResult {
    bool ok = false;
    std::vector<std::string> messages;
};

class Game{
public:
    Player player1;
    Player player2;
    Terrain terrain;
    int currentTurn; //tracks turn number
    bool gameOver;

    Game(const std::string& name1, const std::string& name2): player1(name1), player2(name2), terrain(), currentTurn(1), gameOver(false){}

    //loads all cards from a JSON file and distributes them to both players
    // Returns the number of cards loaded from the file (0 if none)
    int loadCards(const std::string& path){
        auto cards= CardLoader::loadFromFile(path);
        int count = static_cast<int>(cards.size());
        //distribute cards alternately between the tow players
        for (int i = 0; i < static_cast<int>(cards.size()); i++){
            if(i%2==0)
                player1.deck.addCard(std::move(cards[i]));
            
            else
                player2.deck.addCard(std::move(cards[i]));    
        }

        //shuffle both decks
        player1.deck.shuffle();
        player2.deck.shuffle();

        //each player draws 5 cards at the start
        player1.drawCards(5);
        player2.drawCards(5);

        return count;
    }

    // Removes dead monsters (hp <= 0) from a player's field and returns defeat messages.
    std::vector<std::string> removeDeadMonsters(Player& p) {
        std::vector<std::string> msgs;
        for (int i = static_cast<int>(p.field.size()) - 1; i >= 0; --i) {
            AttackDefenseCard* m = dynamic_cast<AttackDefenseCard*>(p.field[i].get());
            if (m && m->hp <= 0) {
                msgs.push_back(m->name + " has been defeated!");
                p.field.erase(p.field.begin() + i);
            }
        }
        return msgs;
    }

    // Summons a monster from hand to field (0-based handIndex). Action consumed only on success.
    ActionResult summonMonster(Player& current, int handIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back("No actions left!"); return r; }
        if (handIndex < 0 || handIndex >= current.handSize()) { r.messages.push_back("Invalid choice!"); return r; }
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(current.hand[handIndex].get());
        if (!card || card->isTrap) { r.messages.push_back("This is not a monster card!"); return r; }
        // Check the limit BEFORE moving the card so the card is never lost.
        if (current.fieldSize() >= Player::MAX_MONSTERS) { r.messages.push_back("Field is full (max 3)!"); return r; }
        card->summonedThisTurn = true;
        current.summonMonster(std::move(current.hand[handIndex]));
        current.hand.erase(current.hand.begin() + handIndex);
        current.useAction();
        r.ok = true;
        r.messages.push_back("Monster summoned!");
        return r;
    }

    // Places a trap from hand onto the trap field (0-based handIndex). Action consumed only on success.
    ActionResult placeTrap(Player& current, int handIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back("No actions left!"); return r; }
        if (handIndex < 0 || handIndex >= current.handSize()) { r.messages.push_back("Invalid choice!"); return r; }
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(current.hand[handIndex].get());
        if (!card || !card->isTrap) { r.messages.push_back("This is not a trap card!"); return r; }
        // Check the limit BEFORE moving the card so the card is never lost.
        if (static_cast<int>(current.traps.size()) >= Player::MAX_TRAPS) { r.messages.push_back("Trap field is full (max 2)!"); return r; }
        current.placeTrap(std::move(current.hand[handIndex]));
        current.hand.erase(current.hand.begin() + handIndex);
        current.useAction();
        r.ok = true;
        r.messages.push_back("Trap placed!");
        return r;
    }

    // Attacks an enemy monster (0-based field indexes). Action consumed only on success.
    ActionResult attackMonster(Player& current, Player& opponent, int fieldIndex, int targetIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back("No actions left!"); return r; }
        if (fieldIndex < 0 || fieldIndex >= current.fieldSize()) { r.messages.push_back("Invalid choice!"); return r; }
        if (targetIndex < 0 || targetIndex >= opponent.fieldSize()) { r.messages.push_back("Invalid choice!"); return r; }
        AttackDefenseCard* attacker = dynamic_cast<AttackDefenseCard*>(current.field[fieldIndex].get());
        AttackDefenseCard* target = dynamic_cast<AttackDefenseCard*>(opponent.field[targetIndex].get());
        if (!attacker || !target) { r.messages.push_back("Invalid choice!"); return r; }
        if (attacker->hasAttackedThisTurn) { r.messages.push_back("This monster already attacked this turn!"); return r; }

        int oppTrapsBefore = static_cast<int>(opponent.traps.size());
        BattleSystem::attack(current, opponent, *attacker, *target, terrain);
        // Mark as attacked right after the attack and BEFORE removing dead monsters.
        attacker->hasAttackedThisTurn = true;
        current.useAction();

        std::vector<std::string> deadOpp = removeDeadMonsters(opponent);
        std::vector<std::string> deadCur = removeDeadMonsters(current);
        for (size_t i = 0; i < deadOpp.size(); ++i) r.messages.push_back(deadOpp[i]);
        for (size_t i = 0; i < deadCur.size(); ++i) r.messages.push_back(deadCur[i]);
        if (static_cast<int>(opponent.traps.size()) < oppTrapsBefore) {
            r.messages.push_back("A trap was triggered!");
        }
        r.ok = true;
        return r;
    }

    // Direct attack against the enemy player (0-based field index). Action consumed only on success.
    ActionResult attackPlayer(Player& current, Player& opponent, int fieldIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back("No actions left!"); return r; }
        if (fieldIndex < 0 || fieldIndex >= current.fieldSize()) { r.messages.push_back("Invalid choice!"); return r; }
        AttackDefenseCard* attacker = dynamic_cast<AttackDefenseCard*>(current.field[fieldIndex].get());
        if (!attacker) { r.messages.push_back("Invalid choice!"); return r; }
        if (!opponent.field.empty()) { r.messages.push_back("The enemy still has monsters on the field!"); return r; }
        if (attacker->hasAttackedThisTurn) { r.messages.push_back("This monster already attacked this turn!"); return r; }
        if (attacker->summonedThisTurn) { r.messages.push_back("This monster was summoned this turn and cannot attack the player directly!"); return r; }

        int oppTrapsBefore = static_cast<int>(opponent.traps.size());
        int hpBefore = opponent.hp;
        BattleSystem::attackPlayer(current, opponent, *attacker, terrain);
        bool trapTriggered = static_cast<int>(opponent.traps.size()) < oppTrapsBefore;
        // Mark as attacked right after the attack and BEFORE removing dead monsters.
        attacker->hasAttackedThisTurn = true;
        current.useAction();

        r.messages.push_back(attacker->name + " attacks " + opponent.name + " directly!");
        int hpLost = hpBefore - opponent.hp;
        bool addedStopped = false;
        if (hpLost > 0) {
            r.messages.push_back(opponent.name + " loses " + std::to_string(hpLost) + " HP.");
        } else if (trapTriggered) {
            r.messages.push_back("The attack was stopped by a trap!");
            addedStopped = true;
        }

        std::vector<std::string> deadOpp = removeDeadMonsters(opponent);
        std::vector<std::string> deadCur = removeDeadMonsters(current);
        for (size_t i = 0; i < deadOpp.size(); ++i) r.messages.push_back(deadOpp[i]);
        for (size_t i = 0; i < deadCur.size(); ++i) r.messages.push_back(deadCur[i]);
        // Do not add "A trap was triggered!" if "The attack was stopped by a trap!" already explains it.
        if (trapTriggered && !addedStopped) {
            r.messages.push_back("A trap was triggered!");
        }
        r.ok = true;
        return r;
    }

    //prints current game state
    void printState() const{
        std::cout << "=== Turn " << currentTurn << " ===\n";
        std::cout << "Terrain: " << terrain.getName() << "\n";
        std::cout << player1.name << " HP: " << player1.hp << " | Hand: " << player1.handSize() << " | Field: " << player1.fieldSize() << "\n";
        std::cout << player2.name << " HP: " << player2.hp << " | Hand: " << player2.handSize() << " | Field: " << player2.fieldSize() << "\n";
    }

    //cheks if the game is over
    bool checkGameOver(){
        if (player1.isDefeated()){
            std::cout << player2.name << " wins!\n";
            gameOver=true;
            return true;
        }
        if (player2.isDefeated()){
            std::cout << player1.name << " wins!\n";
            gameOver=true;
            return true;
        }
        return false;
    }

    //starts a new turn for thr given player
    void beginTurn(Player& player){
        player.beginTurn();
        player.drawCard(); //draw one card pet turn 
        std::cout << "\n--- " << player.name << "'s turn ---\n";
    }

    //main game loop
    void run(){
        std::cout<<"Terrain this match: "<< terrain.getName()<<"\n\n";

        while (!gameOver){
            //player 1 turn
            beginTurn(player1);
            printState();
            if (checkGameOver()) break;
            // Stop if both deks are empty
            if (player1.deck.isEmpty() && player2.deck.isEmpty()){
                std::cout<< "Both decks are empty - Draw!\n";
                break;
            }

            //player 2 turn
            beginTurn(player2);
            printState();
            if(checkGameOver()) break;
            // same for second player
            if (player1.deck.isEmpty() && player2.deck.isEmpty()){
                std::cout<< "Both decks are empty - Draw!\n";
                break;
            }

            currentTurn++;
        }
    }
};
