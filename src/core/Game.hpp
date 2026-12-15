#pragma once
#include <string>
#include <iostream>
#include "Player.hpp"
#include "CardLoader.hpp"
#include "../world/Terrain.hpp"
#include "../battle/BattleSystem.hpp"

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