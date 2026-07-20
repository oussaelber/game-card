#include<iostream>
#include"core/Game.hpp"

int main(){
    //Create the game with two player names
    Game game("Player1", "Player2");

    //load cards from ocean JSON file
    game.loadCards("data/cards/ocean_cards.json");

    //Print starting terrain
    std::cout << "=== Card Battle Game ===\n";
    std::cout <<"Terrain: "<< game.terrain.getName()<< "\n\n";

    //print initial state
    std::cout << "--- Initial State ---\n";
    game.printState();

    //Start the game loop
    game.run();

    return 0;
}