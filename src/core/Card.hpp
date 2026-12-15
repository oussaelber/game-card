#pragma once
#include <string>
#include "../world/TerrainType.hpp"

class Card{
public:
    int id;
    std::string name;
    std::string description;
    TerrainType terrainType;

    Card(int id, const std::string& name, const std::string& description, TerrainType terrainType)
    : id(id),name(name),description(description),terrainType(terrainType){}

    virtual ~Card() = default;

    // Called at the start of the owner's turn so a card can reset its per-turn state
    virtual void onTurnStart() {}

    virtual std::string getType() const = 0;
};