#pragma once
#include<string>
#include <map>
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
    std::map<std::string,int> abilityParams; // numbers of the special ability, read from JSON
    int deathPenaltyPercent = 10;            // percent of maxHp the owner loses when this monster dies
    int poisonDamage = 0;                    // active poison: damage per turn start (0 = none)
    int poisonTurnsLeft = 0;                 // active poison: remaining ticks

    AttackDefenseCard(int id, const std::string& name, const std::string& description, TerrainType terrainType, int attack, int hp, bool isTrap, const std::string& specialAbility,const std::string& rarity, const std::map<std::string,int>& abilityParams = {}, int deathPenaltyPercent = 10):Card(id,name,description,terrainType), attack(attack), hp(hp), maxHp(hp), isTrap(isTrap), specialAbility(specialAbility), rarity(rarity), abilityParams(abilityParams), deathPenaltyPercent(deathPenaltyPercent){}

    void onTurnStart() override {
        hasAttackedThisTurn = false;
        summonedThisTurn = false;
    }

    std::string getType() const override{
        return "AttackDefenseCard";
    }

    // Returns abilityParams[key] or fallback when the key is absent
    int param(const std::string& key, int fallback = 0) const {
        std::map<std::string,int>::const_iterator it = abilityParams.find(key);
        return it == abilityParams.end() ? fallback : it->second;
    }
};

