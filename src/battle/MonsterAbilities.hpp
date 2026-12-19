#pragma once
#include <cmath>
#include <string>
#include <vector>
#include "../core/AttackDefenseCard.hpp"
#include "../core/Player.hpp"
#include "../core/Localization.hpp"

// Data-driven monster special abilities. Abilities only affect living monsters on a field.
class MonsterAbilities {
private:
    // Returns the largest matching value from living monsters with the given ability.
    static int strongestValue(const Player& owner, const std::string& ability,
                              const std::string& key, const AttackDefenseCard* exclude,
                              int fallback = 0) {
        int best = fallback;
        for (size_t i = 0; i < owner.field.size(); ++i) {
            AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(owner.field[i].get());
            if (!card || card->isTrap || card->hp <= 0) continue;
            if (card == exclude || card->specialAbility != ability) continue;
            int value = card->param(key);
            if (value > best) best = value;
        }
        return best;
    }

    static bool isLivingMonster(const AttackDefenseCard& card) {
        return !card.isTrap && card.hp > 0;
    }

public:
    // Extra attack percent from monster auras; can be negative. Terrain is added by BattleSystem.
    static int attackPercentModifier(const Player& attackerOwner, const Player& defenderOwner,
                                     const AttackDefenseCard& attackerCard,
                                     const AttackDefenseCard* target) {
        int percent = 0;

        // Ocean Pressure: the defender's aura weakens common/rare/legendary attackers.
        if (isLivingMonster(attackerCard)) {
            int pressure = 0;
            if (attackerCard.rarity == "common") {
                pressure = strongestValue(defenderOwner, "Ocean Pressure", "commonPercent", nullptr);
            } else if (attackerCard.rarity == "rare" || attackerCard.rarity == "legendary") {
                pressure = strongestValue(defenderOwner, "Ocean Pressure", "otherPercent", nullptr);
            }
            percent -= pressure;
        }

        // Abyss Command: another living monster on the attacker's field boosts the attack.
        if (isLivingMonster(attackerCard)) {
            percent += strongestValue(attackerOwner, "Abyss Command", "attackPercent", &attackerCard);
        }

        // Hunt: only monster attacks, and only against a target below the HP threshold.
        if (isLivingMonster(attackerCard) && attackerCard.specialAbility == "Hunt" &&
            target != nullptr && isLivingMonster(*target) &&
            target->hp * 100 < target->maxHp * attackerCard.param("belowHpPercent")) {
            percent += attackerCard.param("bonusPercent");
        }

        return percent;
    }

    // Tide Shell reduces damage dealt to a monster by an attack (including reflected damage).
    static int reduceIncomingDamage(const AttackDefenseCard& target, int damage) {
        if (isLivingMonster(target) && target.specialAbility == "Tide Shell") {
            int reduced = static_cast<int>(std::lround(
                damage * (100 - target.param("reducePercent")) / 100.0));
            return reduced < 0 ? 0 : reduced;
        }
        return damage < 0 ? 0 : damage;
    }

    // Balance changes only the target's CURRENT hp, before damage is applied.
    static void beforeDamage(const AttackDefenseCard& attacker, AttackDefenseCard& target) {
        if (isLivingMonster(attacker) && isLivingMonster(target) &&
            attacker.specialAbility == "Balance") {
            target.hp = attacker.maxHp;
        }
    }

    // Drowning Poison refreshes (never stacks) on a living target after a monster attack.
    static void afterDamage(const AttackDefenseCard& attacker, AttackDefenseCard& target) {
        if (isLivingMonster(attacker) && isLivingMonster(target) &&
            attacker.specialAbility == "Drowning Poison") {
            target.poisonDamage = attacker.param("damage");
            target.poisonTurnsLeft = attacker.param("turns");
        }
    }

    // Applies one poison tick to every poisoned monster on the owner's field.
    // Poison ignores Tide Shell and does not remove monsters; Game does that.
    static std::vector<Message> tickPoison(Player& owner) {
        std::vector<Message> messages;
        for (size_t i = 0; i < owner.field.size(); ++i) {
            AttackDefenseCard* monster = dynamic_cast<AttackDefenseCard*>(owner.field[i].get());
            if (!monster || monster->isTrap || monster->poisonTurnsLeft <= 0) continue;

            monster->hp -= monster->poisonDamage;
            monster->poisonTurnsLeft--;
            messages.push_back({"msg.poison_damage", {monster->name, std::to_string(monster->poisonDamage)}});

            if (monster->hp <= 0) {
                monster->hp = 0;
                owner.onMonsterDeath(monster->maxHp, monster->deathPenaltyPercent);
            }
        }
        return messages;
    }
};
