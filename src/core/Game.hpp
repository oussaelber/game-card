#pragma once
#include <string>
#include <iostream>
#include <vector>
#include "Player.hpp"
#include "CardLoader.hpp"
#include "AttackDefenseCard.hpp"
#include "Localization.hpp"
#include "../world/Terrain.hpp"
#include "../battle/BattleSystem.hpp"
#include "../battle/MonsterAbilities.hpp"

// Result of a player action: ok tells whether it was performed; messages are language-independent lines to show to the player
struct ActionResult {
    bool ok = false;
    std::vector<Message> messages;
};

class Game{
public:
    Player player1;
    Player player2;
    Terrain terrain;
    int currentTurn; //tracks turn number
    bool gameOver;

    // Maximum rounds before the game is declared a draw
    static constexpr int MAX_ROUNDS = 100;

    // Sacrifices required before a king can be summoned
    static constexpr int KING_RARE_SACRIFICES = 4;
    static constexpr int KING_LEGENDARY_SACRIFICES = 3;

    Game(const std::string& name1, const std::string& name2): player1(name1), player2(name2), terrain(), currentTurn(1), gameOver(false){}

    // Index 0..5 matches Ocean..Ice; TerrainType::None has no sacrifice counter.
    static int terrainIndex(TerrainType type) {
        int index = static_cast<int>(type);
        return (index >= 0 && index < 6) ? index : -1;
    }

    // Returns a localization key, never display text.
    static std::string terrainKey(TerrainType type) {
        switch (type) {
            case TerrainType::Ocean:    return "terrain.Ocean";
            case TerrainType::Jungle:   return "terrain.Jungle";
            case TerrainType::Mountain: return "terrain.Mountain";
            case TerrainType::Desert:   return "terrain.Desert";
            case TerrainType::Volcano:  return "terrain.Volcano";
            case TerrainType::Ice:      return "terrain.Ice";
            case TerrainType::None:     return "terrain.None";
        }
        return "terrain.None";
    }

    static bool isKingCard(const AttackDefenseCard* card) {
        return card && !card->isTrap && card->rarity == "king";
    }

    static bool isLivingKing(const AttackDefenseCard* card) {
        return isKingCard(card) && card->hp > 0;
    }

    static bool hasLivingKing(const Player& player) {
        for (size_t i = 0; i < player.field.size(); ++i) {
            const AttackDefenseCard* m = dynamic_cast<const AttackDefenseCard*>(player.field[i].get());
            if (isLivingKing(m)) return true;
        }
        return false;
    }

    static bool hasLivingNonKingMonster(const Player& player) {
        for (size_t i = 0; i < player.field.size(); ++i) {
            const AttackDefenseCard* m = dynamic_cast<const AttackDefenseCard*>(player.field[i].get());
            if (m && !m->isTrap && m->hp > 0 && m->rarity != "king") return true;
        }
        return false;
    }

    Player* opponentOf(Player& player) {
        if (&player == &player1) return &player2;
        if (&player == &player2) return &player1;
        return nullptr;
    }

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

        //each player refills their hand at the start
        player1.refillHand();
        player2.refillHand();

        return count;
    }

    // Removes dead monsters (hp <= 0) from a player's field and returns defeat messages.
    std::vector<Message> removeDeadMonsters(Player& p) {
        std::vector<Message> msgs;
        for (int i = static_cast<int>(p.field.size()) - 1; i >= 0; --i) {
            AttackDefenseCard* m = dynamic_cast<AttackDefenseCard*>(p.field[i].get());
            if (m && m->hp <= 0) {
                msgs.push_back({"msg.defeated", {m->name}});
                if (isKingCard(m)) {
                    p.skipNextTurn = true;
                    msgs.push_back({"msg.king_defeated_skip", {p.name}});
                }
                p.field.erase(p.field.begin() + i);
            }
        }
        return msgs;
    }

    // Sacrifices one living rare/legendary monster from the current player's field.
    // Action consumed only on success; there is no death penalty and no defeat message.
    ActionResult sacrificeMonster(Player& current, int fieldIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back({"msg.no_actions", {}}); return r; }
        if (fieldIndex < 0 || fieldIndex >= current.fieldSize()) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        AttackDefenseCard* m = dynamic_cast<AttackDefenseCard*>(current.field[fieldIndex].get());
        if (!m || m->isTrap || m->hp <= 0) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        if (isKingCard(m)) { r.messages.push_back({"msg.sacrifice_king_forbidden", {}}); return r; }

        const bool rare = m->rarity == "rare";
        const bool legendary = m->rarity == "legendary";
        const int ti = terrainIndex(m->terrainType);
        if ((!rare && !legendary) || ti < 0) {
            r.messages.push_back({"msg.sacrifice_only_rare_legendary", {}});
            return r;
        }

        const std::string name = m->name;
        const std::string terrainName = Localization::get().tr(terrainKey(m->terrainType));
        current.field.erase(current.field.begin() + fieldIndex);
        if (rare) current.sacrificedRare[ti]++;
        else current.sacrificedLegendary[ti]++;
        current.useAction();
        r.ok = true;
        r.messages.push_back({"msg.sacrificed", {name, terrainName,
            std::to_string(current.sacrificedRare[ti]),
            std::to_string(KING_RARE_SACRIFICES),
            std::to_string(current.sacrificedLegendary[ti]),
            std::to_string(KING_LEGENDARY_SACRIFICES)}});
        return r;
    }

    // Summons a monster from hand to field (0-based handIndex). Action consumed only on success.
    ActionResult summonMonster(Player& current, int handIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back({"msg.no_actions", {}}); return r; }
        if (handIndex < 0 || handIndex >= current.handSize()) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(current.hand[handIndex].get());
        if (!card || card->isTrap) { r.messages.push_back({"msg.not_monster", {}}); return r; }

        const Localization& loc = Localization::get();
        const std::string summonedName = card->name;
        const bool king = isKingCard(card);

        if (king) {
            if (hasLivingKing(current)) { r.messages.push_back({"msg.king_already", {}}); return r; }

            const int ti = terrainIndex(card->terrainType);
            const int rare = ti >= 0 ? current.sacrificedRare[ti] : 0;
            const int legendary = ti >= 0 ? current.sacrificedLegendary[ti] : 0;
            const bool rareReady = ti >= 0 && rare >= KING_RARE_SACRIFICES;
            const bool legendaryReady = ti >= 0 && legendary >= KING_LEGENDARY_SACRIFICES;
            if (!rareReady && !legendaryReady) {
                r.messages.push_back({"msg.king_not_ready", {std::to_string(KING_RARE_SACRIFICES),
                    std::to_string(KING_LEGENDARY_SACRIFICES), loc.tr(terrainKey(card->terrainType)),
                    std::to_string(rare), std::to_string(legendary)}});
                return r;
            }
            // Check the limit BEFORE moving the card so the card is never lost.
            if (current.fieldSize() >= Player::MAX_MONSTERS) { r.messages.push_back({"msg.field_full", {}}); return r; }

            // The legendary path is preferred when both are available.
            if (legendaryReady) current.sacrificedLegendary[ti] -= KING_LEGENDARY_SACRIFICES;
            else current.sacrificedRare[ti] -= KING_RARE_SACRIFICES;
            card->summonedThisTurn = true;
            current.summonMonster(std::move(current.hand[handIndex]));
            current.hand.erase(current.hand.begin() + handIndex);
            current.useAction();
            current.refillHand();
            r.ok = true;
            r.messages.push_back({"msg.king_summoned", {summonedName}});
            return r;
        }

        Player* opponent = opponentOf(current);
        const bool ownKing = hasLivingKing(current);
        const bool bothKings = ownKing && opponent && hasLivingKing(*opponent);
        if (bothKings) {
            if (card->rarity != "legendary" || hasLivingNonKingMonster(current)) {
                r.messages.push_back({"msg.summon_only_legendary", {}});
                return r;
            }
        } else if (ownKing) {
            r.messages.push_back({"msg.summon_blocked_by_king", {}});
            return r;
        }

        // Check the limit BEFORE moving the card so the card is never lost.
        if (current.fieldSize() >= Player::MAX_MONSTERS) { r.messages.push_back({"msg.field_full", {}}); return r; }
        card->summonedThisTurn = true;
        current.summonMonster(std::move(current.hand[handIndex]));
        current.hand.erase(current.hand.begin() + handIndex);
        current.useAction();
        current.refillHand();
        r.ok = true;
        r.messages.push_back({"msg.monster_summoned", {}});
        return r;
    }

    // Places a trap from hand onto the trap field (0-based handIndex). Action consumed only on success.
    ActionResult placeTrap(Player& current, int handIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back({"msg.no_actions", {}}); return r; }
        if (handIndex < 0 || handIndex >= current.handSize()) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        AttackDefenseCard* card = dynamic_cast<AttackDefenseCard*>(current.hand[handIndex].get());
        if (!card || !card->isTrap) { r.messages.push_back({"msg.not_trap", {}}); return r; }
        // Check the limit BEFORE moving the card so the card is never lost.
        if (static_cast<int>(current.traps.size()) >= Player::MAX_TRAPS) { r.messages.push_back({"msg.trap_field_full", {}}); return r; }
        current.placeTrap(std::move(current.hand[handIndex]));
        current.hand.erase(current.hand.begin() + handIndex);
        current.useAction();
        current.refillHand();
        r.ok = true;
        r.messages.push_back({"msg.trap_placed", {}});
        return r;
    }

    // Attacks an enemy monster (0-based field indexes). Action consumed only on success.
    ActionResult attackMonster(Player& current, Player& opponent, int fieldIndex, int targetIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back({"msg.no_actions", {}}); return r; }
        if (fieldIndex < 0 || fieldIndex >= current.fieldSize()) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        if (targetIndex < 0 || targetIndex >= opponent.fieldSize()) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        AttackDefenseCard* attacker = dynamic_cast<AttackDefenseCard*>(current.field[fieldIndex].get());
        AttackDefenseCard* target = dynamic_cast<AttackDefenseCard*>(opponent.field[targetIndex].get());
        if (!attacker || !target) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        if (attacker->hasAttackedThisTurn) { r.messages.push_back({"msg.already_attacked", {}}); return r; }

        bool targetPoisonedBefore = target->poisonTurnsLeft > 0;
        std::string targetName = target->name;
        int oppTrapsBefore = static_cast<int>(opponent.traps.size());
        BattleSystem::attack(current, opponent, *attacker, *target, terrain);
        bool poisonStarted = !targetPoisonedBefore && target->poisonTurnsLeft > 0;
        // Mark as attacked right after the attack and BEFORE removing dead monsters.
        attacker->hasAttackedThisTurn = true;
        current.useAction();
        if (poisonStarted) r.messages.push_back({"msg.poisoned", {targetName}});

        std::vector<Message> deadOpp = removeDeadMonsters(opponent);
        std::vector<Message> deadCur = removeDeadMonsters(current);
        for (size_t i = 0; i < deadOpp.size(); ++i) r.messages.push_back(deadOpp[i]);
        for (size_t i = 0; i < deadCur.size(); ++i) r.messages.push_back(deadCur[i]);
        if (static_cast<int>(opponent.traps.size()) < oppTrapsBefore) {
            r.messages.push_back({"msg.trap_triggered", {}});
        }
        r.ok = true;
        return r;
    }

    // Direct attack against the enemy player (0-based field index). Action consumed only on success.
    ActionResult attackPlayer(Player& current, Player& opponent, int fieldIndex) {
        ActionResult r;
        if (current.actionsLeft <= 0) { r.messages.push_back({"msg.no_actions", {}}); return r; }
        if (fieldIndex < 0 || fieldIndex >= current.fieldSize()) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        AttackDefenseCard* attacker = dynamic_cast<AttackDefenseCard*>(current.field[fieldIndex].get());
        if (!attacker) { r.messages.push_back({"msg.invalid_choice", {}}); return r; }
        if (!opponent.field.empty()) { r.messages.push_back({"msg.enemy_has_monsters", {}}); return r; }
        if (attacker->hasAttackedThisTurn) { r.messages.push_back({"msg.already_attacked", {}}); return r; }
        if (attacker->summonedThisTurn) { r.messages.push_back({"msg.summoned_this_turn", {}}); return r; }

        int oppTrapsBefore = static_cast<int>(opponent.traps.size());
        int hpBefore = opponent.hp;
        BattleSystem::attackPlayer(current, opponent, *attacker, terrain);
        bool trapTriggered = static_cast<int>(opponent.traps.size()) < oppTrapsBefore;
        // Mark as attacked right after the attack and BEFORE removing dead monsters.
        attacker->hasAttackedThisTurn = true;
        current.useAction();

        r.messages.push_back({"msg.attacks_directly", {attacker->name, opponent.name}});
        int hpLost = hpBefore - opponent.hp;
        bool addedStopped = false;
        if (hpLost > 0) {
            r.messages.push_back({"msg.loses_hp", {opponent.name, std::to_string(hpLost)}});
        } else if (trapTriggered) {
            r.messages.push_back({"msg.stopped_by_trap", {}});
            addedStopped = true;
        }

        std::vector<Message> deadOpp = removeDeadMonsters(opponent);
        std::vector<Message> deadCur = removeDeadMonsters(current);
        for (size_t i = 0; i < deadOpp.size(); ++i) r.messages.push_back(deadOpp[i]);
        for (size_t i = 0; i < deadCur.size(); ++i) r.messages.push_back(deadCur[i]);
        // Do not add "A trap was triggered!" if "The attack was stopped by a trap!" already explains it.
        if (trapTriggered && !addedStopped) {
            r.messages.push_back({"msg.trap_triggered", {}});
        }
        r.ok = true;
        return r;
    }

    //prints current game state
    void printState() const{
        const Localization& loc = Localization::get();
        std::cout << loc.tr("state.turn", {std::to_string(currentTurn)}) << "\n";
        std::cout << loc.tr("state.terrain", {loc.tr("terrain." + terrain.getName())}) << "\n";
        const std::string terrainName = loc.tr(terrainKey(terrain.current));
        const int ti = terrainIndex(terrain.current);
        const int rare1 = ti >= 0 ? player1.sacrificedRare[ti] : 0;
        const int legendary1 = ti >= 0 ? player1.sacrificedLegendary[ti] : 0;
        const int rare2 = ti >= 0 ? player2.sacrificedRare[ti] : 0;
        const int legendary2 = ti >= 0 ? player2.sacrificedLegendary[ti] : 0;
        std::cout << loc.tr("state.player_summary", {player1.name, std::to_string(player1.hp), std::to_string(player1.handSize()), std::to_string(player1.fieldSize()), std::to_string(player1.deck.size())}) << "\n";
        std::cout << loc.tr("state.sacrifices", {player1.name, terrainName, std::to_string(rare1), std::to_string(KING_RARE_SACRIFICES), std::to_string(legendary1), std::to_string(KING_LEGENDARY_SACRIFICES)}) << "\n";
        std::cout << loc.tr("state.player_summary", {player2.name, std::to_string(player2.hp), std::to_string(player2.handSize()), std::to_string(player2.fieldSize()), std::to_string(player2.deck.size())}) << "\n";
        std::cout << loc.tr("state.sacrifices", {player2.name, terrainName, std::to_string(rare2), std::to_string(KING_RARE_SACRIFICES), std::to_string(legendary2), std::to_string(KING_LEGENDARY_SACRIFICES)}) << "\n";
    }

    //cheks if the game is over
    bool checkGameOver(){
        const Localization& loc = Localization::get();
        if (player1.isDefeated()){
            std::cout << loc.tr("game.wins", {player2.name}) << "\n";
            gameOver=true;
            return true;
        }
        if (player2.isDefeated()){
            std::cout << loc.tr("game.wins", {player1.name}) << "\n";
            gameOver=true;
            return true;
        }
        return false;
    }

    //checks whether the game is a draw
    bool checkDraw(){
        const Localization& loc = Localization::get();
        if (player1.hand.empty() && player1.field.empty() && player2.hand.empty() && player2.field.empty()){
            std::cout << loc.tr("game.draw_no_actions") << "\n";
            gameOver=true;
            return true;
        }
        if (currentTurn > MAX_ROUNDS){
            std::cout << loc.tr("game.draw_round_limit") << "\n";
            gameOver=true;
            return true;
        }
        return false;
    }

    // Clears a pending king-death skip. Returns true when the turn must be skipped.
    // Skipping never calls startTurn, so poison and per-turn flags are untouched.
    bool consumeSkipTurn(Player& player){
        if (!player.skipNextTurn) return false;
        player.skipNextTurn = false;
        return true;
    }

    // Performs the silent part of a turn start: reset flags, tick poison, remove dead monsters.
    std::vector<Message> startTurn(Player& player){
        std::vector<Message> messages;
        player.beginTurn();

        std::vector<Message> poisonMessages = MonsterAbilities::tickPoison(player);
        for (size_t i = 0; i < poisonMessages.size(); ++i) messages.push_back(poisonMessages[i]);

        std::vector<Message> defeatMessages = removeDeadMonsters(player);
        for (size_t i = 0; i < defeatMessages.size(); ++i) messages.push_back(defeatMessages[i]);
        return messages;
    }

    //starts a new turn for thr given player
    void beginTurn(Player& player){
        const Localization& loc = Localization::get();
        std::vector<Message> messages = startTurn(player);
        std::cout << "\n" << loc.tr("state.turn_banner", {player.name}) << "\n";
        for (size_t i = 0; i < messages.size(); ++i) std::cout << loc.render(messages[i]) << "\n";
    }

    //main game loop
    void run(){
        const Localization& loc = Localization::get();
        std::cout << loc.tr("game.terrain_this_match", {loc.tr("terrain." + terrain.getName())}) << "\n\n";

        while (!gameOver){
            //player 1 turn
            if (consumeSkipTurn(player1)) {
                std::cout << loc.tr("msg.turn_skipped", {player1.name}) << "\n";
            } else {
                beginTurn(player1);
                printState();
                if (checkGameOver()) break;
                if (checkDraw()) break;
            }

            //player 2 turn
            if (consumeSkipTurn(player2)) {
                std::cout << loc.tr("msg.turn_skipped", {player2.name}) << "\n";
            } else {
                beginTurn(player2);
                printState();
                if(checkGameOver()) break;
                if (checkDraw()) break;
            }

            currentTurn++;
            if (checkDraw()) break;
        }
    }
};
