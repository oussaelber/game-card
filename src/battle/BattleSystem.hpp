#pragma once
#include <cstddef>
#include <cmath>
#include "../core/Player.hpp"
#include "../core/AttackDefenseCard.hpp"
#include "../world/Terrain.hpp"
#include "AbilitySystem.hpp"

class BattleSystem {
private:
    // Runs the defender's trap loop. Returns true when the attack is cancelled (blocked or stolen).
    static bool resolveTraps(Player& attacker, Player& defender, AttackDefenseCard& attackerCard, int damage) {
        // Check the defender's traps in order; the first one whose conditions are met triggers
        for (size_t i = 0; i < defender.traps.size(); i++) {
            AttackDefenseCard* trapCard = dynamic_cast<AttackDefenseCard*>(defender.traps[i].get());
            if (!trapCard) continue;

            TrapResult result = AbilitySystem::executeTrap(
                trapCard->specialAbility, defender, attackerCard, damage
            );
            if (!result.triggered) continue; // conditions not met: the trap stays on the field

            // Traps are single-use: remove it now (trapCard becomes invalid after this)
            defender.traps.erase(defender.traps.begin() + static_cast<std::ptrdiff_t>(i));

            if (result.stolen) {
                // Move the attacking monster from the attacker's field to the trap owner's field
                for (size_t j = 0; j < attacker.field.size(); j++) {
                    if (attacker.field[j].get() == &attackerCard) {
                        defender.summonMonster(std::move(attacker.field[j]));
                        attacker.field.erase(attacker.field.begin() + static_cast<std::ptrdiff_t>(j));
                        break;
                    }
                }
            } else if (result.reflected) {
                // Damage bounces back to the attacker's monster (full incoming damage)
                applyDamageToMonster(attacker, attackerCard, damage);
            }

            if (result.blocked) return true; // the attack is cancelled
            break;                          // a trap triggered but did not block: continue the attack
        }
        return false;
    }

public:
    //Executes one monster attacking another monster
    static void attack(Player& attacker, Player& defender, AttackDefenseCard& attackerCard, AttackDefenseCard& defenderCard, const Terrain& terrain){
        // Calculate base damage with terrain bonus
        float multiplier = terrain.getMultiplier(attackerCard.terrainType);
        int   damage     = static_cast<int>(std::lround(attackerCard.attack * multiplier));

        if (resolveTraps(attacker, defender, attackerCard, damage)) return;

        // Apply damage to the defending monster
        applyDamageToMonster(defender, defenderCard, damage);
    }

    // Executes a direct attack against the enemy player (only valid when defender.field is empty).
    // Traps trigger first; on a normal hit the defender player loses HP.
    static void attackPlayer(Player& attacker, Player& defender, AttackDefenseCard& attackerCard, const Terrain& terrain) {
        // Calculate base damage with terrain bonus (same rule as monster-vs-monster)
        float multiplier = terrain.getMultiplier(attackerCard.terrainType);
        int   damage     = static_cast<int>(std::lround(attackerCard.attack * multiplier));

        if (resolveTraps(attacker, defender, attackerCard, damage)) return;

        // No trap stopped the attack: damage goes to the defending player
        defender.takeDamage(damage);
    }

private:
    //applies damage to monster's hp, handles death and the 10% penalty
    static void applyDamageToMonster(Player& owner, AttackDefenseCard& monster, int damage){
        monster.hp-=damage;
        if (monster.hp<=0){
            monster.hp=0;
            owner.onMonsterDeath(monster.maxHp);//use original hp
        }
    }
};
