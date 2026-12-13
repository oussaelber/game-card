#pragma once
#include <string>
#include <random>
#include "../core/Player.hpp"
#include "../core/AttackDefenseCard.hpp"

// Result of trying to activate a trap
struct TrapResult {
    bool triggered = false; // true if the trap conditions were met (trap is consumed)
    bool blocked   = false; // true if the attack is cancelled
    bool reflected = false; // true if the damage bounces back to the attacker
    bool stolen    = false; // true if the attacking monster is stolen by the trap owner
};

class AbilitySystem {
public:
    // trapName: the ability name stored in the trap card
    // owner: the player who placed the trap (the defender)
    // attacker: the monster that is attacking
    // incomingDamage: the damage about to be dealt
    static TrapResult executeTrap(const std::string& trapName,
                                  const Player& owner,
                                  const AttackDefenseCard& attacker,
                                  int incomingDamage)
    {
        if (trapName == "Bubble Shell")
            return bubbleShell(incomingDamage);
        if (trapName == "Black Sea Mist Entity")
            return blackSeaMist(incomingDamage);
        if (trapName == "Agulid lbiḥar")
            return agulidLbihar(owner, attacker);
        return TrapResult{}; // unknown trap: does nothing, stays on the field
    }

private:
    // Blocks the attack only if the damage is between 50 and 80
    static TrapResult bubbleShell(int damage) {
        TrapResult result;
        if (damage >= 50 && damage <= 80) {
            result.triggered = true;
            result.blocked   = true;
        }
        return result;
    }

    // Blocks the attack if damage is between 50 and 120, 5% chance to reflect it
    static TrapResult blackSeaMist(int damage) {
        TrapResult result;
        if (damage >= 50 && damage <= 120) {
            result.triggered = true;
            result.blocked   = true;

            std::random_device rd;
            std::mt19937 rng(rd());
            std::uniform_int_distribution<int> dist(1, 100);
            if (dist(rng) <= 5)
                result.reflected = true;
        }
        return result;
    }

    // Steals the attacking monster if ALL conditions are met:
    // - the attacker is an Ocean monster
    // - its rarity is common or rare
    // - the trap owner has less than MAX_MONSTERS monsters on the field
    static TrapResult agulidLbihar(const Player& owner, const AttackDefenseCard& attacker) {
        TrapResult result;
        bool isOcean     = attacker.terrainType == TerrainType::Ocean;
        bool isStealable = attacker.rarity == "common" || attacker.rarity == "rare";
        bool hasRoom     = owner.fieldSize() < Player::MAX_MONSTERS;

        if (isOcean && isStealable && hasRoom) {
            result.triggered = true;
            result.blocked   = true; // the attack is cancelled
            result.stolen    = true; // the monster changes owner
        }
        return result;
    }
};
