#pragma once
#include <string>
#include <random>
#include "../core/Player.hpp"
#include "../core/AttackDefenseCard.hpp"

// Result of activating a trap
struct TrapResult{
    bool blocked = false;
    bool reflected = false;
};

class AbilitySystem {
public:
    static TrapResult executeTrap(const std::string& trapName, Player& owner, Player& opponent, int incomingDamage){
        if(trapName == "Bubble Shell")
            return bubbleShell(incomingDamage);
        if(trapName=="Black Sea Mist Entity")
            return blackSeaMist(incomingDamage);
        return TrapResult{};
    }
private:
    static TrapResult bubbleShell(int damage){
        TrapResult result;
        if(damage >= 50 && damage <= 80)
            result.blocked = true;
        return result;
    }
    static TrapResult blackSeaMist(int damage){
        TrapResult result;
        if (damage >= 50 && damage <= 120){
            result.blocked = true; 
            std::random_device rd;
            std::mt19937 rng(rd());
            std::uniform_int_distribution<int> dist(1, 100);
            if (dist(rng) <= 5)
                result.reflected = true;
        }
        return result;
    }
};