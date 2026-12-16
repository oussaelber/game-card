#pragma once
#include<string>
#include "Card.hpp"

class AttackDefenseCard : public Card{
public:
    int attack;
    int hp;
    int maxHp;// original HP, never changes, used for death penalty
    bool isTrap;
    std::string specialAbility;
    std::string rarity;
    bool hasAttackedThisTurn = false; // each monster attacks once per turn
    bool summonedThisTurn = false;    // cannot attack the player directly on its summon turn

    AttackDefenseCard(int id, const std::string& name, const std::string& description, TerrainType terrainType, int attack, int hp, bool isTrap, const std::string& specialAbility,const std::string& rarity):Card(id,name,description,terrainType), attack(attack), hp(hp), maxHp(hp), isTrap(isTrap), specialAbility(specialAbility), rarity(rarity){}

    void onTurnStart() override {
        hasAttackedThisTurn = false;
        summonedThisTurn = false;
    }

    std::string getType() const override{
        return "AttackDefenseCard";
    }
};

