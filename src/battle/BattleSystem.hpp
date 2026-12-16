#pragma once
#include <cstddef>
#include <cmath>
#include "../core/Player.hpp"
#include "../core/AttackDefenseCard.hpp"
#include "../world/Terrain.hpp"
#include "AbilitySystem.hpp"
#include "MonsterAbilities.hpp"

class BattleSystem {
private:
    // Total damage percent: terrain bonus plus monster auras.
    static int damagePercent(const Player& attacker, const Player& defender,
                             const AttackDefenseCard& attackerCard,
                             const AttackDefenseCard* target, const Terrain& terrain) {
        return terrain.getBonusPercent(attackerCard.terrainType) +
               MonsterAbilities::attackPercentModifier(attacker, defender, attackerCard, target);
    }

    // Computes damage with the same rounded percent formula for all attacks.
    static int computeDamage(const Player& attacker, const Player& defender,
                             const AttackDefenseCard& attackerCard,
                             const AttackDefenseCard* target, const Terrain& terrain) {
        int percent = damagePercent(attacker, defender, attackerCard, target, terrain);
        int damage = static_cast<int>(std::lround(attackerCard.attack * (100 + percent) / 100.0));
        return damage < 0 ? 0 : damage;
    }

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
                // Damage bounces back to the attacker's monster (full incoming damage, Tide Shell applies)
                applyDamageToMonster(attacker, attackerCard, MonsterAbilities::reduceIncomingDamage(attackerCard, damage));
            }

            if (result.blocked) return true; // the attack is cancelled
            break;                          // a trap triggered but did not block: continue the attack
        }
        return false;
    }

public:
    //Executes one monster attacking another monster
    static void attack(Player& attacker, Player& defender, AttackDefenseCard& attackerCard, AttackDefenseCard& defenderCard, const Terrain& terrain){
        // Traps see the damage with auras included, before Tide Shell.
        int damage = computeDamage(attacker, defender, attackerCard, &defenderCard, terrain);

        if (resolveTraps(attacker, defender, attackerCard, damage)) return;

        MonsterAbilities::beforeDamage(attackerCard, defenderCard);
        damage = MonsterAbilities::reduceIncomingDamage(defenderCard, damage);
        applyDamageToMonster(defender, defenderCard, damage);
        MonsterAbilities::afterDamage(attackerCard, defenderCard);
    }

    // Executes a direct attack against the enemy player (only valid when defender.field is empty).
    // Traps trigger first; on a normal hit the defender player loses HP.
    static void attackPlayer(Player& attacker, Player& defender, AttackDefenseCard& attackerCard, const Terrain& terrain) {
        // Direct attacks use terrain and auras only; target-only abilities do not apply.
        int damage = computeDamage(attacker, defender, attackerCard, nullptr, terrain);

        if (resolveTraps(attacker, defender, attackerCard, damage)) return;

        // No trap stopped the attack: damage goes to the defending player
        defender.takeDamage(damage);
    }

private:
    //applies damage to monster's hp, handles death and the per-card penalty
    static void applyDamageToMonster(Player& owner, AttackDefenseCard& monster, int damage){
        monster.hp-=damage;
        if (monster.hp<=0){
            monster.hp=0;
            owner.onMonsterDeath(monster.maxHp, monster.deathPenaltyPercent);//use original hp
        }
    }
};
