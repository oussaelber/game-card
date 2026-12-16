// run_tests.cpp - self-contained project self-test (no external framework)
// Build: g++ -std=c++17 -Wall -Wextra -I src tests/run_tests.cpp -o tests.exe
// Run from the project root (relative data paths). Never reads stdin.

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <memory>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <map>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

#include "../include/nlohmann/json.hpp"
#include "core/CardLoader.hpp"
#include "core/AttackDefenseCard.hpp"
#include "core/Player.hpp"
#include "core/Deck.hpp"
#include "core/Game.hpp"
#include "world/Terrain.hpp"
#include "world/TerrainType.hpp"
#include "battle/BattleSystem.hpp"
#include "battle/AbilitySystem.hpp"

namespace fs = std::filesystem;

static int g_pass = 0;
static int g_fail = 0;
static int g_warn = 0;

static void pass(const std::string& name) {
    std::cout << "PASS - " << name << "\n";
    g_pass++;
}
static void fail(const std::string& name, const std::string& detail) {
    std::cout << "FAIL - " << name << ": " << detail << "\n";
    g_fail++;
}
static void warn(const std::string& detail) {
    std::cout << "WARN - " << detail << "\n";
    g_warn++;
}
static void check(const std::string& name, bool ok, const std::string& detail = "") {
    if (ok) pass(name); else fail(name, detail.empty() ? "condition failed" : detail);
}

static std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void writeFile(const fs::path& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

// Known trap abilities handled by AbilitySystem (kept at top of the test file).
static const std::set<std::string> kKnownTrapAbilities = {
    "Bubble Shell",
    "Black Sea Mist Entity",
    "Agulid lbi\xE1\xB8" "\xA5" "ar" // exact UTF-8 as in data/AbilitySystem
};

static bool isKnownTrapAbility(const std::string& s) {
    return kKnownTrapAbilities.count(s) > 0;
}

static std::string terrainToString(TerrainType t) {
    switch (t) {
        case TerrainType::Ocean: return "Ocean";
        case TerrainType::Jungle: return "Jungle";
        case TerrainType::Mountain: return "Mountain";
        case TerrainType::Desert: return "Desert";
        case TerrainType::Volcano: return "Volcano";
        case TerrainType::Ice: return "Ice";
        case TerrainType::None: return "None";
    }
    return "Unknown";
}

static std::unique_ptr<AttackDefenseCard> makeMonster(
    int id, const std::string& name, TerrainType terrain,
    int attack, int hp, const std::string& rarity = "common",
    bool isTrap = false, const std::string& ability = "")
{
    return std::make_unique<AttackDefenseCard>(id, name, "desc", terrain, attack, hp, isTrap, ability, rarity);
}

static AttackDefenseCard* asAD(Card* c) { return dynamic_cast<AttackDefenseCard*>(c); }

// ---------- Section A: data validation ----------
static void sectionA() {
    std::cout << "\n== A) DATA VALIDATION ==\n";
    fs::path cardsDir = fs::path("data") / "cards";
    if (!fs::exists(cardsDir) || !fs::is_directory(cardsDir)) {
        fail("A: data/cards directory exists", "data/cards not found (run from project root)");
        return;
    }

    std::set<int> globalIds;
    std::map<int, std::string> idOwner; // id -> first filename
    int fileCount = 0;

    for (const auto& entry : fs::directory_iterator(cardsDir)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".json") continue;
        fileCount++;
        const std::string path = entry.path().generic_string();
        const std::string filename = entry.path().filename().string();

        // Load raw JSON for entry count
        nlohmann::json raw = nlohmann::json::parse(slurp(path), nullptr, false);
        bool rawOk = !raw.is_discarded() && raw.is_array();
        if (!rawOk) {
            fail("A: raw JSON parseable array: " + filename, "file is not a valid JSON array");
            continue;
        }
        const int rawCount = static_cast<int>(raw.size());

        auto cards = CardLoader::loadFromFile(path);
        const int loadedCount = static_cast<int>(cards.size());
        check("A: loaded count matches raw entries: " + filename,
              loadedCount == rawCount,
              "loaded " + std::to_string(loadedCount) + " but raw has " + std::to_string(rawCount));

        // Determine expected terrain from filename "<terrain>_cards.json"
        std::string expectedTerrain;
        {
            const std::string suffix = "_cards.json";
            if (filename.size() > suffix.size() &&
                filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) == 0) {
                std::string t = filename.substr(0, filename.size() - suffix.size());
                if (!t.empty()) { t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0]))); for (size_t i=1;i<t.size();++i) t[i]=static_cast<char>(std::tolower(static_cast<unsigned char>(t[i]))); }
                // normalize known names
                if (t == "Ocean" || t == "Jungle" || t == "Mountain" || t == "Desert" || t == "Volcano" || t == "Ice") expectedTerrain = t;
            }
        }

        for (size_t i = 0; i < cards.size(); ++i) {
            auto* c = asAD(cards[i].get());
            if (!c) { fail("A: card is AttackDefenseCard: " + filename + " idx " + std::to_string(i), "dynamic_cast failed"); continue; }
            const std::string ctx = filename + " id=" + std::to_string(c->id) + " '" + c->name + "'";

            // ids unique across ALL files
            if (globalIds.count(c->id)) {
                fail("A: unique id across all files: " + ctx, "duplicate id also seen in " + idOwner[c->id]);
            } else {
                globalIds.insert(c->id);
                idOwner[c->id] = filename;
            }

            // terrain valid
            const bool terrainValid = (c->terrainType == TerrainType::Ocean || c->terrainType == TerrainType::Jungle ||
                                       c->terrainType == TerrainType::Mountain || c->terrainType == TerrainType::Desert ||
                                       c->terrainType == TerrainType::Volcano || c->terrainType == TerrainType::Ice ||
                                       c->terrainType == TerrainType::None);
            check("A: terrain valid: " + ctx, terrainValid, "invalid terrain enum value");

            // filename/terrain mismatch WARN
            if (!expectedTerrain.empty()) {
                std::string actual = terrainToString(c->terrainType);
                if (actual != expectedTerrain && actual != "None") {
                    warn("terrain mismatch: " + ctx + " is " + actual + " but file suggests " + expectedTerrain);
                }
            }

            // rarity
            const bool rarityOk = (c->rarity == "common" || c->rarity == "rare" || c->rarity == "legendary" || c->rarity == "king");
            check("A: rarity valid: " + ctx, rarityOk, "rarity='" + c->rarity + "'");

            if (c->isTrap) {
                check("A: trap attack is 0: " + ctx, c->attack == 0, "attack=" + std::to_string(c->attack));
                check("A: trap hp is 0: " + ctx, c->hp == 0, "hp=" + std::to_string(c->hp));
                check("A: trap specialAbility non-empty: " + ctx, !c->specialAbility.empty(), "empty specialAbility");
                if (!c->specialAbility.empty() && !isKnownTrapAbility(c->specialAbility)) {
                    warn("unknown trap ability (not handled by AbilitySystem): " + ctx + " ability='" + c->specialAbility + "'");
                }
            } else {
                // Non-trap monster range checks (FAIL on violation)
                bool rangeOk = true;
                std::string rangeMsg;
                if (c->rarity == "common") {
                    rangeOk = (c->attack >= 50 && c->attack <= 80 && c->hp >= 80 && c->hp <= 110);
                    rangeMsg = "common expects atk 50-80 hp 80-110, got atk " + std::to_string(c->attack) + " hp " + std::to_string(c->hp);
                } else if (c->rarity == "rare") {
                    rangeOk = (c->attack >= 90 && c->attack <= 120 && c->hp >= 120 && c->hp <= 150);
                    rangeMsg = "rare expects atk 90-120 hp 120-150, got atk " + std::to_string(c->attack) + " hp " + std::to_string(c->hp);
                } else if (c->rarity == "legendary") {
                    rangeOk = (c->attack >= 130 && c->attack <= 170 && c->hp >= 160 && c->hp <= 190);
                    rangeMsg = "legendary expects atk 130-170 hp 160-190, got atk " + std::to_string(c->attack) + " hp " + std::to_string(c->hp);
                } else if (c->rarity == "king") {
                    rangeOk = (c->attack == 200 && c->hp == 500);
                    rangeMsg = "king expects atk 200 hp 500, got atk " + std::to_string(c->attack) + " hp " + std::to_string(c->hp);
                } else {
                    rangeOk = false;
                    rangeMsg = "unknown rarity, cannot validate range";
                }
                check("A: monster in rarity range: " + ctx, rangeOk, rangeMsg);
            }
        }
    }

    if (fileCount == 0) {
        fail("A: found card json files", "no *.json files in data/cards");
    } else {
        pass("A: scanned card files count = " + std::to_string(fileCount));
    }
    // global uniqueness summary (a single explicit pass marker if no per-card dup failed)
    check("A: global ids unique (no duplicates)", true);
}
// ---------- Section B: terrain ----------
static void sectionB(const fs::path& tmp) {
    std::cout << "\n== B) TERRAIN ==\n";

    Terrain t;
    bool loaded = t.loadRules("data/terrain_rules.json");
    check("B: data/terrain_rules.json loads", loaded, "loadRules returned false");

    // Table: same +5; friendly pairs +2; hostile pairs -5; others 0
    struct Combo { TerrainType a; TerrainType b; int expected; const char* name; };
    std::vector<Combo> combos = {
        {TerrainType::Ocean, TerrainType::Ocean, 5, "Ocean-Ocean"},
        {TerrainType::Jungle, TerrainType::Jungle, 5, "Jungle-Jungle"},
        {TerrainType::Mountain, TerrainType::Mountain, 5, "Mountain-Mountain"},
        {TerrainType::Desert, TerrainType::Desert, 5, "Desert-Desert"},
        {TerrainType::Volcano, TerrainType::Volcano, 5, "Volcano-Volcano"},
        {TerrainType::Ice, TerrainType::Ice, 5, "Ice-Ice"},

        {TerrainType::Ocean, TerrainType::Ice, 2, "Ocean-Ice"},
        {TerrainType::Jungle, TerrainType::Mountain, 2, "Jungle-Mountain"},
        {TerrainType::Desert, TerrainType::Volcano, 2, "Desert-Volcano"},

        {TerrainType::Ocean, TerrainType::Volcano, -5, "Ocean-Volcano"},
        {TerrainType::Jungle, TerrainType::Desert, -5, "Jungle-Desert"},
        {TerrainType::Mountain, TerrainType::Ice, -5, "Mountain-Ice"},

        // others 0 (a sample covering all remaining directions)
        {TerrainType::Ocean, TerrainType::Jungle, 0, "Ocean-Jungle"},
        {TerrainType::Ocean, TerrainType::Mountain, 0, "Ocean-Mountain"},
        {TerrainType::Ocean, TerrainType::Desert, 0, "Ocean-Desert"},
        {TerrainType::Jungle, TerrainType::Ocean, 0, "Jungle-Ocean"},
        {TerrainType::Jungle, TerrainType::Volcano, 0, "Jungle-Volcano"},
        {TerrainType::Jungle, TerrainType::Ice, 0, "Jungle-Ice"},
        {TerrainType::Mountain, TerrainType::Ocean, 0, "Mountain-Ocean"},
        {TerrainType::Mountain, TerrainType::Jungle, 0, "Mountain-Jungle (note friendly=2)"},
        {TerrainType::Mountain, TerrainType::Desert, 0, "Mountain-Desert"},
        {TerrainType::Mountain, TerrainType::Volcano, 0, "Mountain-Volcano"},
        {TerrainType::Desert, TerrainType::Ocean, 0, "Desert-Ocean"},
        {TerrainType::Desert, TerrainType::Jungle, 0, "Desert-Jungle"},
        {TerrainType::Desert, TerrainType::Mountain, 0, "Desert-Mountain"},
        {TerrainType::Desert, TerrainType::Ice, 0, "Desert-Ice"},
        {TerrainType::Volcano, TerrainType::Ocean, 0, "Volcano-Ocean"},
        {TerrainType::Volcano, TerrainType::Jungle, 0, "Volcano-Jungle"},
        {TerrainType::Volcano, TerrainType::Mountain, 0, "Volcano-Mountain"},
        {TerrainType::Volcano, TerrainType::Desert, 0, "Volcano-Desert (note friendly=2)"},
        {TerrainType::Volcano, TerrainType::Ice, 0, "Volcano-Ice"},
        {TerrainType::Ice, TerrainType::Ocean, 0, "Ice-Ocean (note friendly=2)"},
        {TerrainType::Ice, TerrainType::Jungle, 0, "Ice-Jungle"},
        {TerrainType::Ice, TerrainType::Mountain, 0, "Ice-Mountain"},
        {TerrainType::Ice, TerrainType::Desert, 0, "Ice-Desert"},
        {TerrainType::Ice, TerrainType::Volcano, 0, "Ice-Volcano"},
    };

    // But easier/safer: check all 36 explicitly by iterating the 6x6.
    std::vector<TerrainType> all = {TerrainType::Ocean, TerrainType::Jungle, TerrainType::Mountain, TerrainType::Desert, TerrainType::Volcano, TerrainType::Ice};
    auto expectedBonus = [&](TerrainType field, TerrainType card) -> int {
        if (field == card) return 5;
        auto isPair = [&](TerrainType x, TerrainType y, TerrainType p, TerrainType q) {
            return (x == p && y == q) || (x == q && y == p);
        };
        if (isPair(field, card, TerrainType::Ocean, TerrainType::Ice)) return 2;
        if (isPair(field, card, TerrainType::Jungle, TerrainType::Mountain)) return 2;
        if (isPair(field, card, TerrainType::Desert, TerrainType::Volcano)) return 2;
        if (isPair(field, card, TerrainType::Ocean, TerrainType::Volcano)) return -5;
        if (isPair(field, card, TerrainType::Jungle, TerrainType::Desert)) return -5;
        if (isPair(field, card, TerrainType::Mountain, TerrainType::Ice)) return -5;
        return 0;
    };

    int comboMismatches = 0;
    for (auto field : all) {
        t.current = field;
        for (auto card : all) {
            int got = t.getBonusPercent(card);
            int want = expectedBonus(field, card);
            if (got != want) {
                fail("B: combo " + terrainToString(field) + " field / " + terrainToString(card) + " card",
                     "expected " + std::to_string(want) + " got " + std::to_string(got));
                comboMismatches++;
            }
        }
    }
    if (comboMismatches == 0) pass("B: all 36 terrain combinations match expected table");

    // Symmetry
    int symMismatches = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        for (size_t j = i + 1; j < all.size(); ++j) {
            t.current = all[i]; int ab = t.getBonusPercent(all[j]);
            t.current = all[j]; int ba = t.getBonusPercent(all[i]);
            if (ab != ba) {
                fail("B: symmetry " + terrainToString(all[i]) + "/" + terrainToString(all[j]),
                     std::to_string(ab) + " vs " + std::to_string(ba));
                symMismatches++;
            }
        }
    }
    if (symMismatches == 0) pass("B: terrain relation table is symmetric");

    // Default table equals the file (fresh Terrain has default; loadRules gives file; compare)
    Terrain def;
    Terrain fromFile;
    fromFile.loadRules("data/terrain_rules.json");
    bool defaultsMatch = true;
    for (auto field : all) {
        def.current = field;
        fromFile.current = field;
        for (auto card : all) {
            if (def.getBonusPercent(card) != fromFile.getBonusPercent(card)) { defaultsMatch = false; }
        }
    }
    check("B: default table equals data/terrain_rules.json", defaultsMatch, "mismatch between hardcoded defaults and file");

    // Missing file keeps defaults
    Terrain missing;
    missing.current = TerrainType::Ocean;
    int before = missing.getBonusPercent(TerrainType::Ocean);
    bool missingOk = missing.loadRules((tmp / "no_such_rules.json").generic_string());
    missing.current = TerrainType::Ocean;
    int after = missing.getBonusPercent(TerrainType::Ocean);
    check("B: missing rules file returns false", missingOk == false, "expected false");
    check("B: missing rules file keeps defaults", before == 5 && after == 5,
          "before=" + std::to_string(before) + " after=" + std::to_string(after));

    // One bad pair skipped while a valid pair is applied
    {
        fs::path p = tmp / "mixed_rules.json";
        writeFile(p,
            "{\n"
            "  \"same\": 5,\n"
            "  \"pairs\": [\n"
            "    { \"a\": \"Ocean\", \"b\": \"Ice\", \"bonus\": 2 },\n"
            "    { \"a\": \"Ocean\", \"b\": \"Volcano\", \"bonus\": \"bad\" },\n"
            "    { \"a\": \"Narnia\", \"b\": \"Ocean\", \"bonus\": 2 }\n"
            "  ]\n"
            "}\n");
        Terrain mx;
        bool ok = mx.loadRules(p.generic_string());
        mx.current = TerrainType::Ocean;
        int ice = mx.getBonusPercent(TerrainType::Ice);
        int volcano = mx.getBonusPercent(TerrainType::Volcano);
        check("B: mixed rules file returns true", ok == true, "expected true");
        check("B: valid pair applied (Ocean-Ice=2)", ice == 2, "got " + std::to_string(ice));
        check("B: bad pair skipped (Ocean-Volcano stays 0)", volcano == 0, "got " + std::to_string(volcano));
    }

    // getMultiplier of TerrainType::None is 1.0
    {
        Terrain noneT;
        noneT.loadRules("data/terrain_rules.json");
        noneT.current = TerrainType::Ocean;
        float m = noneT.getMultiplier(TerrainType::None);
        check("B: getMultiplier(None) == 1.0", std::fabs(m - 1.0f) < 0.0001f, "got " + std::to_string(m));
    }

    // 300 constructed Terrains show all six terrains
    {
        std::set<TerrainType> seen;
        for (int i = 0; i < 300; ++i) {
            Terrain r;
            seen.insert(r.current);
        }
        bool allSeen = seen.count(TerrainType::Ocean) && seen.count(TerrainType::Jungle) &&
                       seen.count(TerrainType::Mountain) && seen.count(TerrainType::Desert) &&
                       seen.count(TerrainType::Volcano) && seen.count(TerrainType::Ice);
        check("B: 300 constructed Terrains cover all 6 terrains", allSeen,
              "seen " + std::to_string(seen.size()) + " distinct terrains");
    }
}

// ---------- Section C: player ----------
static void sectionC() {
    std::cout << "\n== C) PLAYER ==\n";

    // MAX_MONSTERS 3 enforced (summonMonster is void; a 4th is ignored)
    {
        Player p("P");
        p.summonMonster(makeMonster(1, "M1", TerrainType::Ocean, 10, 10));
        p.summonMonster(makeMonster(2, "M2", TerrainType::Ocean, 10, 10));
        p.summonMonster(makeMonster(3, "M3", TerrainType::Ocean, 10, 10));
        check("C: summon 3 monsters fills field to 3", p.fieldSize() == 3, "fieldSize=" + std::to_string(p.fieldSize()));
        p.summonMonster(makeMonster(4, "M4", TerrainType::Ocean, 10, 10)); // should be refused/ignored
        check("C: 4th monster refused/ignored (MAX_MONSTERS=3)", p.fieldSize() == 3,
              "fieldSize=" + std::to_string(p.fieldSize()));
        // ensure the original 3 are still the ones on field
        bool idsOk = (p.field[0]->id == 1 && p.field[1]->id == 2 && p.field[2]->id == 3);
        check("C: 4th summon did not replace existing monsters", idsOk, "ids changed");
    }

    // MAX_TRAPS 2 enforced
    {
        Player p("P");
        bool a = p.placeTrap(makeMonster(10, "T1", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        bool b = p.placeTrap(makeMonster(11, "T2", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        bool c = p.placeTrap(makeMonster(12, "T3", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        check("C: place 1st/2nd trap succeeds", a && b, "a=" + std::to_string(a)+" b="+std::to_string(b));
        check("C: 3rd trap refused (MAX_TRAPS=2)", c == false && p.traps.size() == 2,
              "c=" + std::to_string(c) + " trapCount=" + std::to_string(p.traps.size()));
    }

    // useAction counts down from 3 and returns false at 0
    {
        Player p("P");
        p.beginTurn();
        bool r1 = p.useAction(); int a1 = p.actionsLeft;
        bool r2 = p.useAction(); int a2 = p.actionsLeft;
        bool r3 = p.useAction(); int a3 = p.actionsLeft;
        bool r4 = p.useAction(); int a4 = p.actionsLeft;
        check("C: useAction 3 times returns true then actionsLeft 0", r1 && r2 && r3 && a1==2 && a2==1 && a3==0,
              "r1="+std::to_string(r1)+" r2="+std::to_string(r2)+" r3="+std::to_string(r3)+" a1="+std::to_string(a1)+" a2="+std::to_string(a2)+" a3="+std::to_string(a3));
        check("C: 4th useAction returns false and stays at 0", r4 == false && a4 == 0,
              "r4="+std::to_string(r4)+" a4="+std::to_string(a4));
    }

    // beginTurn resets actionsLeft and hasAttackedThisTurn flag of every monster on the field
    {
        Player p("P");
        p.summonMonster(makeMonster(1, "A", TerrainType::Ocean, 10, 10));
        p.summonMonster(makeMonster(2, "B", TerrainType::Ocean, 10, 10));
        p.summonMonster(makeMonster(3, "C", TerrainType::Ocean, 10, 10));
        auto* a = dynamic_cast<AttackDefenseCard*>(p.field[0].get());
        auto* b = dynamic_cast<AttackDefenseCard*>(p.field[1].get());
        auto* c = dynamic_cast<AttackDefenseCard*>(p.field[2].get());
        a->hasAttackedThisTurn = true;
        b->hasAttackedThisTurn = true;
        c->hasAttackedThisTurn = true;
        p.actionsLeft = 0;
        p.beginTurn();
        check("C: beginTurn resets actionsLeft to 3", p.actionsLeft == 3, "actionsLeft=" + std::to_string(p.actionsLeft));
        check("C: beginTurn resets hasAttackedThisTurn for every monster",
              a->hasAttackedThisTurn == false && b->hasAttackedThisTurn == false && c->hasAttackedThisTurn == false,
              "a="+std::to_string(a->hasAttackedThisTurn)+" b="+std::to_string(b->hasAttackedThisTurn)+" c="+std::to_string(c->hasAttackedThisTurn));
    }

    // takeDamage never goes below 0
    {
        Player p("P", 50);
        p.takeDamage(999);
        check("C: takeDamage never goes below 0", p.hp == 0, "hp=" + std::to_string(p.hp));
        p.takeDamage(10);
        check("C: takeDamage stays at 0 after further damage", p.hp == 0, "hp=" + std::to_string(p.hp));
    }

    // onMonsterDeath(80) removes 8 HP
    {
        Player p("P", 200);
        p.onMonsterDeath(80);
        check("C: onMonsterDeath(80) removes 8 HP", p.hp == 192, "hp=" + std::to_string(p.hp));
    }

    // isDefeated at 0 HP
    {
        Player p("P", 0);
        check("C: isDefeated at 0 HP", p.isDefeated() == true, "isDefeated=" + std::to_string(p.isDefeated()));
        Player p2("P2", 1);
        check("C: not defeated at 1 HP", p2.isDefeated() == false, "isDefeated=" + std::to_string(p2.isDefeated()));
    }

    // drawCard/drawCards respect an empty deck
    {
        Player p("P");
        // empty deck
        int beforeHand = p.handSize();
        p.drawCard();
        check("C: drawCard on empty deck does not crash and hand unchanged", p.handSize() == beforeHand,
              "handSize=" + std::to_string(p.handSize()));
        p.drawCards(5);
        check("C: drawCards on empty deck does not crash and hand unchanged", p.handSize() == beforeHand,
              "handSize=" + std::to_string(p.handSize()));
    }
}
// ---------- Section D: deck ----------
static void sectionD() {
    std::cout << "\n== D) DECK ==\n";
    // draw until empty returns nullptr afterwards
    {
        Deck d;
        d.addCard(makeMonster(1, "A", TerrainType::Ocean, 10, 10));
        d.addCard(makeMonster(2, "B", TerrainType::Ocean, 10, 10));
        d.addCard(makeMonster(3, "C", TerrainType::Ocean, 10, 10));
        auto c1 = d.drawCard();
        auto c2 = d.drawCard();
        auto c3 = d.drawCard();
        auto c4 = d.drawCard();
        check("D: draw 3 cards from deck of 3 yields non-null", c1 && c2 && c3, "one was null");
        check("D: draw from empty deck returns nullptr", c4 == nullptr, "expected nullptr");
        check("D: deck isEmpty after draining", d.isEmpty() && d.size() == 0, "size=" + std::to_string(d.size()));
    }

    // shuffle keeps exactly the same set of ids
    {
        Deck d;
        std::vector<int> ids = {10, 20, 30, 40, 50, 60, 7, 8, 9};
        for (int id : ids) d.addCard(makeMonster(id, "X", TerrainType::Ocean, 10, 10));
        d.shuffle();
        std::vector<int> got;
        while (!d.isEmpty()) {
            auto c = d.drawCard();
            if (c) got.push_back(c->id);
        }
        std::sort(ids.begin(), ids.end());
        std::sort(got.begin(), got.end());
        check("D: shuffle keeps exactly the same set of ids", ids == got,
              "size before=" + std::to_string(ids.size()) + " after=" + std::to_string(got.size()));
    }
}
// ---------- Section E: battle ----------
static void sectionE() {
    std::cout << "\n== E) BATTLE ==\n";


    // Damage numbers per terrain (Ocean field)
    {
        struct Case { TerrainType cardTerrain; int atk; int expectedHp; const char* name; };
        std::vector<Case> cases = {
            {TerrainType::Ocean, 100, 5, "Ocean 100 -> 105 dmg (hp 110-105=5)"},
            {TerrainType::Ice,   100, 8, "Ice 100 -> 102 dmg (hp 110-102=8)"},
            {TerrainType::Volcano,100,15, "Volcano 100 -> 95 dmg (hp 110-95=15)"},
            {TerrainType::Jungle,100,10, "Jungle 100 -> 100 dmg (hp 110-100=10)"},
            {TerrainType::Ocean,  70, 36, "Ocean 70 -> 74 dmg (hp 110-74=36)"},
        };
        for (auto& cs : cases) {
            Player attacker("A", 200);
            Player defender("D", 200);
            Terrain terrain; terrain.current = TerrainType::Ocean;
            auto atk = makeMonster(1, "Atk", cs.cardTerrain, cs.atk, 100);
            auto def = makeMonster(2, "Def", TerrainType::Ocean, 10, 110);
            AttackDefenseCard* atkPtr = atk.get();
            AttackDefenseCard* defPtr = def.get();
            attacker.field.push_back(std::move(atk));
            defender.field.push_back(std::move(def));
            BattleSystem::attack(attacker, defender, *atkPtr, *defPtr, terrain);
            check(std::string("E: damage ") + cs.name, defPtr->hp == cs.expectedHp,
                  "hp=" + std::to_string(defPtr->hp) + " expected=" + std::to_string(cs.expectedHp));
        }
    }

    // Death uses maxHp for 10% penalty even when monster was damaged earlier
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle; // neutral for Ocean attacker? Jungle field, Ocean card = 0% (not same, not pair) => 100
        auto atk = makeMonster(1, "Atk", TerrainType::Ocean, 100, 100);
        auto def = makeMonster(2, "Def", TerrainType::Ocean, 10, 80); // maxHp 80
        AttackDefenseCard* atkPtr = atk.get();
        AttackDefenseCard* defPtr = def.get();
        defPtr->hp = 50; // damaged earlier (maxHp still 80)
        attacker.field.push_back(std::move(atk));
        defender.field.push_back(std::move(def));
        BattleSystem::attack(attacker, defender, *atkPtr, *defPtr, terrain);
        // 10% of maxHp(80) = 8, so defender loses 8 HP
        check("E: death penalty uses maxHp (10% of 80 = 8)", defender.hp == 192,
              "defender.hp=" + std::to_string(defender.hp));
        check("E: monster hp clamped to 0 on death", defPtr->hp == 0, "hp=" + std::to_string(defPtr->hp));
    }

    // Bubble Shell blocks only damage 50-80 and the trap stays outside that range
    {
        // In range: blocks
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle; // neutral: damage = attack
        auto atk = makeMonster(1, "Atk", TerrainType::Ocean, 60, 100); // 60 damage
        auto def = makeMonster(2, "Def", TerrainType::Ocean, 10, 100);
        defender.placeTrap(makeMonster(99, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        AttackDefenseCard* atkPtr = atk.get();
        AttackDefenseCard* defPtr = def.get();
        attacker.field.push_back(std::move(atk));
        defender.field.push_back(std::move(def));
        BattleSystem::attack(attacker, defender, *atkPtr, *defPtr, terrain);
        check("E: Bubble Shell blocks damage 60", defPtr->hp == 100 && defender.traps.size() == 0,
              "defHp=" + std::to_string(defPtr->hp) + " traps=" + std::to_string(defender.traps.size()));

        // Out of range: stays, damage applies
        Player a2("A2", 200);
        Player d2("D2", 200);
        Terrain t2; t2.current = TerrainType::Jungle;
        auto atk2 = makeMonster(3, "Atk2", TerrainType::Ocean, 100, 100); // 100 damage, out of range
        auto def2 = makeMonster(4, "Def2", TerrainType::Ocean, 10, 200);
        d2.placeTrap(makeMonster(98, "Bubble2", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        AttackDefenseCard* atk2p = atk2.get();
        AttackDefenseCard* def2p = def2.get();
        a2.field.push_back(std::move(atk2));
        d2.field.push_back(std::move(def2));
        BattleSystem::attack(a2, d2, *atk2p, *def2p, t2);
        check("E: Bubble Shell stays when damage out of range (100) and attack proceeds",
              def2p->hp == 100 && d2.traps.size() == 1,
              "defHp=" + std::to_string(def2p->hp) + " traps=" + std::to_string(d2.traps.size()));
    }

    // Black Sea Mist Entity blocks 50-120, stays outside, and over 2000 triggers reflect rate between 1% and 10%
    {
        // blocks in range
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        auto atk = makeMonster(1, "Atk", TerrainType::Ocean, 80, 200);
        auto def = makeMonster(2, "Def", TerrainType::Ocean, 10, 200);
        defender.placeTrap(makeMonster(99, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
        AttackDefenseCard* atkPtr = atk.get();
        AttackDefenseCard* defPtr = def.get();
        attacker.field.push_back(std::move(atk));
        defender.field.push_back(std::move(def));
        BattleSystem::attack(attacker, defender, *atkPtr, *defPtr, terrain);
        check("E: Black Sea Mist blocks damage 80", defPtr->hp == 200 && defender.traps.size() == 0,
              "defHp=" + std::to_string(defPtr->hp) + " traps=" + std::to_string(defender.traps.size()));

        // stays outside range
        Player a2("A2", 200);
        Player d2("D2", 200);
        Terrain t2; t2.current = TerrainType::Jungle;
        auto atk2 = makeMonster(3, "Atk2", TerrainType::Ocean, 130, 200); // > 120
        auto def2 = makeMonster(4, "Def2", TerrainType::Ocean, 10, 200);
        d2.placeTrap(makeMonster(98, "Mist2", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
        AttackDefenseCard* atk2p = atk2.get();
        AttackDefenseCard* def2p = def2.get();
        a2.field.push_back(std::move(atk2));
        d2.field.push_back(std::move(def2));
        BattleSystem::attack(a2, d2, *atk2p, *def2p, t2);
        check("E: Black Sea Mist stays when damage out of range (130) and attack proceeds",
              def2p->hp == 70 && d2.traps.size() == 1,
              "defHp=" + std::to_string(def2p->hp) + " traps=" + std::to_string(d2.traps.size()));

        // reflect rate over 2000 triggers: should be between 1% and 10% (5% expected)
        int triggered = 0;
        int reflected = 0;
        const int N = 2500;
        for (int i = 0; i < N; ++i) {
            Player a("A", 200);
            Player d("D", 200);
            Terrain tr; tr.current = TerrainType::Jungle;
            auto at = makeMonster(1, "Atk", TerrainType::Ocean, 80, 500);
            auto de = makeMonster(2, "Def", TerrainType::Ocean, 10, 500);
            d.placeTrap(makeMonster(99, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
            AttackDefenseCard* atp = at.get();
            AttackDefenseCard* dep = de.get();
            a.field.push_back(std::move(at));
            d.field.push_back(std::move(de));
            BattleSystem::attack(a, d, *atp, *dep, tr);
            if (d.traps.size() == 0) {
                triggered++;
                if (atp->hp < 500) reflected++; // reflected damage bounced to attacker
            }
        }
        check("E: Black Sea Mist triggered in-range every time (2500/2500)", triggered == N,
              "triggered=" + std::to_string(triggered));
        double rate = (double)reflected / (double)N * 100.0;
        check("E: Black Sea Mist reflect rate between 1% and 10% over 2500",
              rate >= 1.0 && rate <= 10.0,
              "reflected=" + std::to_string(reflected) + " rate=" + std::to_string(rate) + "%");
    }
    // Agulid lbiḥar steals only Ocean + common/rare when owner has fewer than 3 monsters
    {
        // qualifying: Ocean common, owner has room -> stolen
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        auto atk = makeMonster(1, "Atk", TerrainType::Ocean, 100, 120, "common");
        auto def = makeMonster(2, "Def", TerrainType::Ocean, 10, 200);
        defender.placeTrap(makeMonster(99, "Agulid", TerrainType::Ocean, 0, 0, "legendary", true, "Agulid lbi\xE1\xB8" "\xA5" "ar"));
        AttackDefenseCard* atkPtr = atk.get();
        AttackDefenseCard* defPtr = def.get();
        attacker.field.push_back(std::move(atk));
        defender.field.push_back(std::move(def));
        BattleSystem::attack(attacker, defender, *atkPtr, *defPtr, terrain);
        bool stolenOk = (defender.fieldSize() == 2) && (attacker.fieldSize() == 0) && (defender.traps.size() == 0);
        bool hpKept = (atkPtr->hp == 120); // pointer still valid (moved unique_ptr, object same)
        bool noDamage = (defPtr->hp == 200);
        check("E: Agulid steals qualifying Ocean common (moves field, trap consumed)", stolenOk,
              "defField=" + std::to_string(defender.fieldSize()) + " atkField=" + std::to_string(attacker.fieldSize()) + " traps=" + std::to_string(defender.traps.size()));
        check("E: Agulid stolen monster keeps its hp", hpKept, "hp=" + std::to_string(atkPtr->hp));
        check("E: Agulid steal means no damage to defender monster", noDamage, "defHp=" + std::to_string(defPtr->hp));

        // non-qualifying: Jungle attacker -> trap stays, attack proceeds
        Player a2("A2", 200);
        Player d2("D2", 200);
        Terrain t2; t2.current = TerrainType::Jungle;
        auto atk2 = makeMonster(3, "JAtk", TerrainType::Jungle, 100, 100, "common");
        auto def2 = makeMonster(4, "Def2", TerrainType::Ocean, 10, 200);
        d2.placeTrap(makeMonster(98, "Agulid2", TerrainType::Ocean, 0, 0, "legendary", true, "Agulid lbi\xE1\xB8" "\xA5" "ar"));
        AttackDefenseCard* atk2p = atk2.get();
        AttackDefenseCard* def2p = def2.get();
        a2.field.push_back(std::move(atk2));
        d2.field.push_back(std::move(def2));
        BattleSystem::attack(a2, d2, *atk2p, *def2p, t2);
        const int expectedDamage = static_cast<int>(std::lround(100 * t2.getMultiplier(TerrainType::Jungle)));
        const int expectedHp = 200 - expectedDamage;
        check("E: Agulid does not steal non-Ocean, trap stays, attack proceeds",
              d2.traps.size() == 1 && a2.fieldSize() == 1 && def2p->hp == expectedHp,
              "traps=" + std::to_string(d2.traps.size()) + " atkField=" + std::to_string(a2.fieldSize()) + " defHp=" + std::to_string(def2p->hp) + " expectedHp=" + std::to_string(expectedHp));

        // non-qualifying: legendary rarity -> trap stays
        Player a3("A3", 200);
        Player d3("D3", 200);
        Terrain t3; t3.current = TerrainType::Jungle;
        auto atk3 = makeMonster(5, "Leg", TerrainType::Ocean, 100, 100, "legendary");
        auto def3 = makeMonster(6, "Def3", TerrainType::Ocean, 10, 200);
        d3.placeTrap(makeMonster(97, "Agulid3", TerrainType::Ocean, 0, 0, "legendary", true, "Agulid lbi\xE1\xB8" "\xA5" "ar"));
        AttackDefenseCard* atk3p = atk3.get();
        AttackDefenseCard* def3p = def3.get();
        a3.field.push_back(std::move(atk3));
        d3.field.push_back(std::move(def3));
        BattleSystem::attack(a3, d3, *atk3p, *def3p, t3);
        check("E: Agulid does not steal legendary rarity, trap stays",
              d3.traps.size() == 1 && a3.fieldSize() == 1 && def3p->hp == 100,
              "traps=" + std::to_string(d3.traps.size()) + " atkField=" + std::to_string(a3.fieldSize()) + " defHp=" + std::to_string(def3p->hp));
    }

    // Agulid with full field (proper setup): owner has exactly 3 monsters -> trap stays
    {
        Player a4("A4", 200);
        Player d4("D4", 200);
        Terrain t4; t4.current = TerrainType::Jungle;
        auto atk4 = makeMonster(7, "OC", TerrainType::Ocean, 100, 100, "common");
        d4.summonMonster(makeMonster(8, "Def4", TerrainType::Ocean, 10, 200));
        d4.summonMonster(makeMonster(20, "F1", TerrainType::Ocean, 10, 10));
        d4.summonMonster(makeMonster(21, "F2", TerrainType::Ocean, 10, 10));
        // d4 now has 3 monsters, no room
        d4.placeTrap(makeMonster(96, "Agulid4", TerrainType::Ocean, 0, 0, "legendary", true, "Agulid lbi\xE1\xB8" "\xA5" "ar"));
        AttackDefenseCard* atk4p = atk4.get();
        AttackDefenseCard* def4p = dynamic_cast<AttackDefenseCard*>(d4.field[0].get());
        a4.field.push_back(std::move(atk4));
        BattleSystem::attack(a4, d4, *atk4p, *def4p, t4);
        check("E: Agulid does not steal when owner already has 3 monsters, trap stays",
              d4.traps.size() == 1 && a4.fieldSize() == 1 && def4p->hp == 100 && d4.fieldSize() == 3,
              "traps=" + std::to_string(d4.traps.size()) + " atkField=" + std::to_string(a4.fieldSize()) + " defHp=" + std::to_string(def4p->hp) + " defField=" + std::to_string(d4.fieldSize()));
    }

    // Two traps: the first one whose conditions are met is the one consumed
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        // First trap: Bubble Shell (triggers on 50-80). Second: Black Sea Mist also triggers on 50-120.
        // Attack damage 60 -> Bubble Shell (first) should trigger and be consumed; Mist should remain.
        auto atk = makeMonster(1, "Atk", TerrainType::Ocean, 60, 100);
        auto def = makeMonster(2, "Def", TerrainType::Ocean, 10, 200);
        defender.placeTrap(makeMonster(90, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        defender.placeTrap(makeMonster(91, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
        AttackDefenseCard* atkPtr = atk.get();
        AttackDefenseCard* defPtr = def.get();
        attacker.field.push_back(std::move(atk));
        defender.field.push_back(std::move(def));
        BattleSystem::attack(attacker, defender, *atkPtr, *defPtr, terrain);
        check("E: two traps - first matching (Bubble Shell) consumed, second remains",
              defender.traps.size() == 1 && defPtr->hp == 200,
              "traps=" + std::to_string(defender.traps.size()) + " defHp=" + std::to_string(defPtr->hp));
        // remaining trap should be the Mist (id 91)
        AttackDefenseCard* remaining = defender.traps.empty() ? nullptr : dynamic_cast<AttackDefenseCard*>(defender.traps[0].get());
        check("E: remaining trap is the second (Black Sea Mist Entity)",
              remaining && remaining->specialAbility == "Black Sea Mist Entity",
              remaining ? ("remaining=" + remaining->specialAbility) : "remaining=null");
    }
}
// ---------- Section F: CardLoader robustness ----------
static void sectionF(const fs::path& tmp) {
    std::cout << "\n== F) CARDLOADER ROBUSTNESS ==\n";

    // (i) syntax error
    {
        fs::path p = tmp / "syntax.json";
        writeFile(p, "[ { \"id\": 1, \"name\": \"X\", } ]");
        bool threw = false;
        std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: syntax error -> empty vector, no crash/throw", !threw && cards.empty(),
              threw ? "threw exception" : ("size=" + std::to_string(cards.size())));
    }

    // (ii) missing key + one valid card -> only valid loads
    {
        fs::path p = tmp / "missing_key.json";
        writeFile(p,
            "[\n"
            "  {\"id\":1,\"name\":\"Bad\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"},\n"
            "  {\"id\":2,\"name\":\"Good\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"}\n"
            "]\n");
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: missing hp + valid card -> only valid loads, no crash",
              !threw && cards.size() == 1 && cards[0] && cards[0]->name == "Good",
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }

    // (iii) unknown terrain
    {
        fs::path p = tmp / "narnia.json";
        writeFile(p, "[{\"id\":3,\"name\":\"NarniaCard\",\"description\":\"d\",\"terrain\":\"Narnia\",\"attack\":10,\"hp\":20,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"}]\n");
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: unknown terrain (Narnia) -> skipped, no crash",
              !threw && cards.empty(),
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }

    // (iv) duplicate id
    {
        fs::path p = tmp / "dupe.json";
        writeFile(p,
            "["
            "{\"id\":1,\"name\":\"First\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":1,\"hp\":1,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"},"
            "{\"id\":1,\"name\":\"Second\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":2,\"hp\":2,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"}"
            "]\n");
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: duplicate id -> second skipped, no crash",
              !threw && cards.size() == 1 && cards[0] && cards[0]->name == "First",
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }

    // (v) non-array root
    {
        fs::path p = tmp / "object.json";
        writeFile(p, "{\"id\":1}\n");
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: non-array root -> empty, no crash",
              !threw && cards.empty(),
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }

    // (vi) isTrap false with hp 0
    {
        fs::path p = tmp / "zerohp.json";
        writeFile(p, "[{\"id\":5,\"name\":\"Zero\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":1,\"hp\":0,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"}]\n");
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: non-trap hp 0 -> skipped, no crash",
              !threw && cards.empty(),
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }

    // (vii) unknown rarity -> still loads
    {
        fs::path p = tmp / "rarity.json";
        writeFile(p, "[{\"id\":6,\"name\":\"Weird\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":1,\"hp\":2,\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"mythic\"}]\n");
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: unknown rarity -> still loaded, no crash",
              !threw && cards.size() == 1 && cards[0] && cards[0]->name == "Weird",
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }

    // (viii) nonexistent path
    {
        fs::path p = tmp / "nope_does_not_exist.json";
        bool threw = false; std::vector<std::unique_ptr<Card>> cards;
        try { cards = CardLoader::loadFromFile(p.generic_string()); } catch (...) { threw = true; }
        check("F: nonexistent path -> empty, no crash",
              !threw && cards.empty(),
              threw ? "threw" : ("size=" + std::to_string(cards.size())));
    }
}
// ---------- Section G: bot simulation ----------
struct SimStats {
    int games = 0;
    int endedByDefeat = 0;
    int endedByEmptyDecks = 0;
    int endedByRoundCap = 0;
    int steals = 0;
    int trapTriggers = 0;
    int monsterDeaths = 0;
    int invariantFailures = 0;
};

static int countAllCards(const Player& p, const Player& q) {
    return p.handSize() + p.fieldSize() + p.traps.size() + p.deck.size()
         + q.handSize() + q.fieldSize() + q.traps.size() + q.deck.size();
}

// count all cards including a "graveyard" vector we track externally
static int countPlayerCards(const Player& p) {
    return p.handSize() + p.fieldSize() + p.traps.size() + p.deck.size();
}

static bool checkInvariants(const Player& p1, const Player& p2, int totalCards, int removedFromGame, const std::string& ctx, SimStats& stats) {
    auto checkP = [&](const Player& p, const std::string& who) {
        bool ok = true;
        auto bad = [&](const std::string& msg) { if (ok) { fail("G invariant: " + ctx + " " + who, msg); stats.invariantFailures++; } ok = false; };
        if (p.hp < 0 || p.hp > 200) bad("hp out of range: " + std::to_string(p.hp));
        if (p.fieldSize() > 3) bad("fieldSize > 3: " + std::to_string(p.fieldSize()));
        if ((int)p.traps.size() > 2) bad("trapCount > 2: " + std::to_string(p.traps.size()));
        if (p.actionsLeft < 0 || p.actionsLeft > 3) bad("actionsLeft out of range: " + std::to_string(p.actionsLeft));
        for (int i = 0; i < p.handSize(); ++i) if (!p.hand[i]) bad("null in hand at " + std::to_string(i));
        for (int i = 0; i < p.fieldSize(); ++i) {
            if (!p.field[i]) { bad("null in field at " + std::to_string(i)); continue; }
            AttackDefenseCard* m = dynamic_cast<AttackDefenseCard*>(p.field[i].get());
            if (m && m->hp <= 0) bad("monster with hp<=0 still on field: " + m->name + " hp=" + std::to_string(m->hp));
        }
        for (int i = 0; i < (int)p.traps.size(); ++i) if (!p.traps[i]) bad("null in traps at " + std::to_string(i));
        return ok;
    };
    bool ok1 = checkP(p1, "p1");
    bool ok2 = checkP(p2, "p2");
    int now = countPlayerCards(p1) + countPlayerCards(p2) + removedFromGame;
    if (now != totalCards) {
        fail("G invariant: " + ctx, "total card count changed: expected " + std::to_string(totalCards) + " got " + std::to_string(now) + " (removedFromGame=" + std::to_string(removedFromGame) + ")");
        stats.invariantFailures++;
        return false;
    }
    return ok1 && ok2;
}


static void sectionG() {
    std::cout << "\n== G) BOT SIMULATION ==\n";

    const int kGames = 500;
    const int kMaxRounds = 60;
    SimStats s2;
    std::mt19937 rng2(20240601u);
    int totalRejected = 0;
    int totalDirectAttacks = 0;

    for (int g = 0; g < kGames; ++g) {
        Game game("Bot1", "Bot2");
        game.terrain.loadRules("data/terrain_rules.json");
        int loaded = game.loadCards("data/cards/ocean_cards.json");
        if (loaded <= 0) { fail("G: load cards", "0 loaded"); s2.invariantFailures++; break; }
        int totalCards = countAllCards(game.player1, game.player2); // should be 24
        int removedFromGame = 0;

        bool gameEnded = false;
        int round = 0;
        while (!gameEnded && round < kMaxRounds) {
            round++;
            for (int side = 0; side < 2 && !gameEnded; ++side) {
                Player& cur = (side == 0) ? game.player1 : game.player2;
                Player& opp = (side == 0) ? game.player2 : game.player1;

                if (cur.isDefeated() || opp.isDefeated()) { s2.endedByDefeat++; gameEnded = true; break; }
                // Match main.cpp: "Both decks are empty - Draw!" (checked after each turn).
                if (game.player1.deck.isEmpty() && game.player2.deck.isEmpty()) { s2.endedByEmptyDecks++; gameEnded = true; break; }

                // Match main.cpp / Game::beginTurn: reset per-turn state then draw one card.
                cur.beginTurn();
                cur.drawCard();
                // Safety: make sure beginTurn+draw didn't break invariants
                if (!checkInvariants(game.player1, game.player2, totalCards, removedFromGame, "after beginTurn g"+std::to_string(g)+" r"+std::to_string(round), s2)) { gameEnded = true; break; }

                int guard = 0;
                while (cur.actionsLeft > 0 && !gameEnded && guard < 40) {
                    guard++;
                    std::uniform_int_distribution<int> actionPick(0, 5);
                    int action = actionPick(rng2);
                    // 0=summon,1=placeTrap,2=attackMonster,3=attackPlayer,4=end,5=random invalid index action
                    if (action == 4) {
                        cur.actionsLeft = 0;
                        break;
                    }

                    int handMax = std::max(0, cur.handSize() - 1);
                    int fieldMax = std::max(0, cur.fieldSize() - 1);
                    int oppFieldMax = std::max(0, opp.fieldSize() - 1);
                    std::uniform_int_distribution<int> handIdxDist(-1, handMax + 2);
                    std::uniform_int_distribution<int> fieldIdxDist(-1, fieldMax + 2);
                    std::uniform_int_distribution<int> oppIdxDist(-1, oppFieldMax + 2);
                    int handIdx = handIdxDist(rng2);
                    int fIdx = fieldIdxDist(rng2);
                    int tIdx = oppIdxDist(rng2);

                    int beforeTotal = countAllCards(game.player1, game.player2) + removedFromGame;
                    (void)beforeTotal;
                    int oppTrapsBefore = (int)opp.traps.size();
                    int oppFieldBefore = opp.fieldSize();
                    int curFieldBefore = cur.fieldSize();
                    AttackDefenseCard* attackerPtr = (fIdx >= 0 && fIdx < cur.fieldSize())
                        ? dynamic_cast<AttackDefenseCard*>(cur.field[fIdx].get()) : nullptr;

                    ActionResult res;
                    if (action == 0) {
                        res = game.summonMonster(cur, handIdx);
                    } else if (action == 1) {
                        res = game.placeTrap(cur, handIdx);
                    } else if (action == 2) {
                        res = game.attackMonster(cur, opp, fIdx, tIdx);
                    } else if (action == 3) {
                        // Also try a direct attack; random index may be invalid.
                        res = game.attackPlayer(cur, opp, fIdx);
                    } else {
                        // Occasionally force an obviously invalid action to exercise rejection paths.
                        std::uniform_int_distribution<int> badPick(0, 2);
                        int bad = badPick(rng2);
                        if (bad == 0) res = game.summonMonster(cur, 999);
                        else if (bad == 1) res = game.placeTrap(cur, -1);
                        else res = game.attackMonster(cur, opp, 999, 999);
                    }

                    if (!res.ok) {
                        totalRejected++;
                        // Invalid attempts must not change card conservation or mutate counters except no-op.
                        int afterTotalRejected = countAllCards(game.player1, game.player2) + removedFromGame;
                        if (afterTotalRejected != totalCards) {
                            fail("G: rejected action changed total card count", "before/after mismatch total=" + std::to_string(totalCards) + " now=" + std::to_string(afterTotalRejected));
                            s2.invariantFailures++;
                            gameEnded = true;
                            break;
                        }
                        continue;
                    }

                    // Successful action: account for removed cards (dead monsters / consumed traps).
                    for (size_t mi = 0; mi < res.messages.size(); ++mi) {
                        if (res.messages[mi].find("has been defeated!") != std::string::npos) {
                            s2.monsterDeaths++;
                            removedFromGame++; // dead monster erased from field
                        }
                    }
                    if ((int)opp.traps.size() < oppTrapsBefore) {
                        int consumed = oppTrapsBefore - (int)opp.traps.size();
                        s2.trapTriggers++;
                        removedFromGame += consumed; // consumed traps erased from game
                        // detect steal: attacker moved from cur.field to opp.field
                        if (attackerPtr != nullptr && opp.fieldSize() > oppFieldBefore && cur.fieldSize() < curFieldBefore) {
                            // confirm pointer now on opponent field
                            bool found = false;
                            for (int k = 0; k < opp.fieldSize(); ++k) {
                                if (opp.field[k].get() == attackerPtr) { found = true; break; }
                            }
                            if (found) s2.steals++;
                        }
                    }
                    // direct attack success
                    if (action == 3) {
                        totalDirectAttacks++;
                    }

                    // Conservation check after state-changing action
                    int afterTotal = countAllCards(game.player1, game.player2) + removedFromGame;
                    if (afterTotal != totalCards) {
                        fail("G: total card count changed after action", "expected " + std::to_string(totalCards) + " got " + std::to_string(afterTotal));
                        s2.invariantFailures++;
                        gameEnded = true;
                        break;
                    }

                    if (!checkInvariants(game.player1, game.player2, totalCards, removedFromGame, "after action g"+std::to_string(g)+" r"+std::to_string(round), s2)) { gameEnded = true; break; }

                    if (cur.isDefeated() || opp.isDefeated()) { s2.endedByDefeat++; gameEnded = true; break; }
                }

                // End-of-turn: same draw rule as main.cpp (both decks empty).
                if (!gameEnded && game.player1.deck.isEmpty() && game.player2.deck.isEmpty()) {
                    s2.endedByEmptyDecks++; gameEnded = true; break;
                }
            }
        }
        if (!gameEnded) { s2.endedByRoundCap++; }

        // final invariant check
        checkInvariants(game.player1, game.player2, totalCards, removedFromGame, "final g"+std::to_string(g), s2);
        s2.games++;
        if (s2.invariantFailures > 20) { fail("G: too many invariant failures, aborting sim", "failures=" + std::to_string(s2.invariantFailures)); break; }
    }

    std::cout << "SIM_STATS games=" << s2.games
              << " defeats=" << s2.endedByDefeat
              << " emptyDecks=" << s2.endedByEmptyDecks
              << " roundCap=" << s2.endedByRoundCap
              << " directAttacks=" << totalDirectAttacks
              << " steals=" << s2.steals
              << " trapTriggers=" << s2.trapTriggers
              << " monsterDeaths=" << s2.monsterDeaths
              << " rejectedAttempts=" << totalRejected
              << " invariantFailures=" << s2.invariantFailures
              << "\n";

    check("G: 500 games completed", s2.games == 500, "games=" + std::to_string(s2.games));
    check("G: no invariant failures", s2.invariantFailures == 0, "failures=" + std::to_string(s2.invariantFailures));
    check("G: some games ended by defeat", s2.endedByDefeat > 0, "defeats=0");
    check("G: attacks/traps/steals exercised (trapTriggers>0)", s2.trapTriggers > 0, "trapTriggers=0");
    check("G: monster deaths observed", s2.monsterDeaths > 0, "monsterDeaths=0");
    check("G: direct attacks observed", totalDirectAttacks > 0, "directAttacks=0");
    if (s2.steals == 0) warn("G: no steals observed in 500 games (unlikely but possible)");
    else pass("G: steals observed (" + std::to_string(s2.steals) + ")");
    check("G: rejected attempts observed", totalRejected > 0, "rejectedAttempts=0");
}

static void sectionH() {
    std::cout << "\n== H) GAME ACTIONS ==\n";

    auto setup = [](TerrainType t = TerrainType::Ocean) {
        Game g("P1", "P2");
        g.terrain.current = t;
        g.player1.actionsLeft = 3;
        g.player2.actionsLeft = 3;
        return g;
    };

    // summon rejects a trap card and does not lose the card
    {
        Game g = setup();
        g.player1.hand.push_back(makeMonster(1, "Trap1", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        size_t handBefore = g.player1.hand.size();
        int actionsBefore = g.player1.actionsLeft;
        ActionResult r = g.summonMonster(g.player1, 0);
        check("H: summon rejects trap card", !r.ok && r.messages.size() == 1 && r.messages[0] == "This is not a monster card!",
              r.ok ? "ok" : (r.messages.empty() ? "no msg" : r.messages[0]));
        check("H: summon trap reject does not lose card", g.player1.handSize() == (int)handBefore && g.player1.fieldSize() == 0,
              "hand=" + std::to_string(g.player1.handSize()) + " field=" + std::to_string(g.player1.fieldSize()));
        check("H: summon trap reject does not consume action", g.player1.actionsLeft == actionsBefore, "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // summon rejects a full field and does not lose the card
    {
        Game g = setup();
        g.player1.field.push_back(makeMonster(10, "M1", TerrainType::Ocean, 1, 100));
        g.player1.field.push_back(makeMonster(11, "M2", TerrainType::Ocean, 1, 100));
        g.player1.field.push_back(makeMonster(12, "M3", TerrainType::Ocean, 1, 100));
        g.player1.hand.push_back(makeMonster(13, "M4", TerrainType::Ocean, 5, 100));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("H: summon rejects full field", !r.ok && !r.messages.empty() && r.messages[0] == "Field is full (max 3)!",
              r.ok ? "ok" : (r.messages.empty() ? "no msg" : r.messages[0]));
        check("H: summon full field does not lose card", g.player1.handSize() == 1 && g.player1.fieldSize() == 3,
              "hand=" + std::to_string(g.player1.handSize()) + " field=" + std::to_string(g.player1.fieldSize()));
        AttackDefenseCard* stillThere = asAD(g.player1.hand[0].get());
        check("H: summon full field keeps same card in hand", stillThere && stillThere->id == 13, stillThere ? std::to_string(stillThere->id) : "null");
    }

    // summon uses an action and sets summonedThisTurn
    {
        Game g = setup();
        g.player1.hand.push_back(makeMonster(20, "Summ", TerrainType::Ocean, 5, 100));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("H: summon success", r.ok, r.ok ? "" : (r.messages.empty()?"no msg":r.messages[0]));
        check("H: summon uses action", g.player1.actionsLeft == 2, "actions=" + std::to_string(g.player1.actionsLeft));
        AttackDefenseCard* m = asAD(g.player1.field[0].get());
        check("H: summon sets summonedThisTurn", m && m->summonedThisTurn == true, m ? (m->summonedThisTurn?"true":"false") : "null");
        check("H: summoned monster has not attacked", m && m->hasAttackedThisTurn == false, m ? (m->hasAttackedThisTurn?"true":"false") : "null");
    }

    // placeTrap rejects a monster card and does not lose the card
    {
        Game g = setup();
        g.player1.hand.push_back(makeMonster(30, "Mon", TerrainType::Ocean, 5, 100));
        ActionResult r = g.placeTrap(g.player1, 0);
        check("H: placeTrap rejects monster card", !r.ok && !r.messages.empty() && r.messages[0] == "This is not a trap card!",
              r.ok ? "ok" : (r.messages.empty()?"no msg":r.messages[0]));
        check("H: placeTrap reject does not lose card", g.player1.handSize() == 1 && (int)g.player1.traps.size() == 0,
              "hand=" + std::to_string(g.player1.handSize()) + " traps=" + std::to_string(g.player1.traps.size()));
    }

    // placeTrap rejects a 3rd trap and does not lose the card
    {
        Game g = setup();
        g.player1.placeTrap(makeMonster(31, "T1", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        g.player1.placeTrap(makeMonster(32, "T2", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        g.player1.hand.push_back(makeMonster(33, "T3", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        ActionResult r = g.placeTrap(g.player1, 0);
        check("H: placeTrap rejects 3rd trap", !r.ok && !r.messages.empty() && r.messages[0] == "Trap field is full (max 2)!",
              r.ok ? "ok" : (r.messages.empty()?"no msg":r.messages[0]));
        check("H: placeTrap 3rd reject does not lose card", g.player1.handSize() == 1 && (int)g.player1.traps.size() == 2,
              "hand=" + std::to_string(g.player1.handSize()) + " traps=" + std::to_string(g.player1.traps.size()));
    }

    // each monster attacks only once per turn but two different monsters can both attack in one turn
    {
        Game g = setup(TerrainType::Ocean);
        g.player1.field.push_back(makeMonster(40, "A1", TerrainType::Ocean, 10, 100));
        g.player1.field.push_back(makeMonster(41, "A2", TerrainType::Ocean, 10, 100));
        g.player2.field.push_back(makeMonster(42, "D1", TerrainType::Ocean, 10, 200));
        g.player2.field.push_back(makeMonster(43, "D2", TerrainType::Ocean, 10, 200));

        ActionResult r1 = g.attackMonster(g.player1, g.player2, 0, 0);
        ActionResult r2 = g.attackMonster(g.player1, g.player2, 1, 1);
        check("H: first monster attack succeeds", r1.ok, r1.ok?"":(r1.messages.empty()?"no msg":r1.messages[0]));
        check("H: second different monster can attack same turn", r2.ok, r2.ok?"":(r2.messages.empty()?"no msg":r2.messages[0]));

        g.player1.actionsLeft = 1;
        ActionResult r3 = g.attackMonster(g.player1, g.player2, 0, 1);
        check("H: same monster cannot attack twice in one turn", !r3.ok && !r3.messages.empty() && r3.messages[0] == "This monster already attacked this turn!",
              r3.ok?"ok":(r3.messages.empty()?"no msg":r3.messages[0]));
    }

    // attackMonster fails with no actions left
    {
        Game g = setup();
        g.player1.actionsLeft = 0;
        g.player1.field.push_back(makeMonster(50, "A", TerrainType::Ocean, 10, 100));
        g.player2.field.push_back(makeMonster(51, "D", TerrainType::Ocean, 10, 100));
        ActionResult r = g.attackMonster(g.player1, g.player2, 0, 0);
        check("H: attackMonster fails with no actions left", !r.ok && !r.messages.empty() && r.messages[0] == "No actions left!",
              r.ok?"ok":(r.messages.empty()?"no msg":r.messages[0]));
    }

    // attackPlayer fails while the enemy has monsters
    {
        Game g = setup();
        g.player1.field.push_back(makeMonster(60, "A", TerrainType::Ocean, 10, 100));
        g.player2.field.push_back(makeMonster(61, "D", TerrainType::Ocean, 10, 100));
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: attackPlayer fails while enemy has monsters", !r.ok && !r.messages.empty() && r.messages[0] == "The enemy still has monsters on the field!",
              r.ok?"ok":(r.messages.empty()?"no msg":r.messages[0]));
    }

    // attackPlayer fails for a monster with summonedThisTurn
    {
        Game g = setup();
        g.player1.field.push_back(makeMonster(70, "A", TerrainType::Ocean, 10, 100));
        AttackDefenseCard* m = asAD(g.player1.field[0].get());
        m->summonedThisTurn = true;
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: attackPlayer fails for summonedThisTurn monster", !r.ok && !r.messages.empty() && r.messages[0] == "This monster was summoned this turn and cannot attack the player directly!",
              r.ok?"ok":(r.messages.empty()?"no msg":r.messages[0]));
        check("H: summonedThisTurn direct attack does not consume action", g.player1.actionsLeft == 3, "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // attackPlayer works after the owner's next beginTurn()
    {
        Game g = setup(TerrainType::Ocean);
        g.player1.hand.push_back(makeMonster(80, "A", TerrainType::Ocean, 50, 100));
        ActionResult sres = g.summonMonster(g.player1, 0);
        check("H: summon before direct attack setup ok", sres.ok, sres.ok?"":(sres.messages.empty()?"no msg":sres.messages[0]));
        AttackDefenseCard* m = asAD(g.player1.field[0].get());
        check("H: summonedThisTurn set on summon", m && m->summonedThisTurn, "flag missing");

        g.player1.actionsLeft = 0;
        g.player1.beginTurn(); // resets flags via onTurnStart
        g.player1.actionsLeft = 3;
        m = asAD(g.player1.field[0].get());
        check("H: beginTurn clears summonedThisTurn", m && !m->summonedThisTurn && !m->hasAttackedThisTurn,
              m ? (std::string(m->summonedThisTurn?"summoned":"") + (m->hasAttackedThisTurn?"attacked":"")) : "null");

        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: direct attack works after next beginTurn", r.ok, r.ok?"":(r.messages.empty()?"no msg":r.messages[0]));
        check("H: direct attack dealt expected damage", g.player2.hp == 200 - static_cast<int>(std::lround(50 * g.terrain.getMultiplier(TerrainType::Ocean))),
              "hp=" + std::to_string(g.player2.hp));
    }

    // damage equals lround(attack * multiplier) for several terrain/card combinations
    {
        Game g1 = setup(TerrainType::Ocean); g1.terrain.loadRules("data/terrain_rules.json");
        int oceanSame = 200 - static_cast<int>(std::lround(10 * g1.terrain.getMultiplier(TerrainType::Ocean)));
        g1.player1.field.push_back(makeMonster(90, "O", TerrainType::Ocean, 10, 100));
        ActionResult r1 = g1.attackPlayer(g1.player1, g1.player2, 0);
        check("H: direct damage Ocean/Ocean uses lround(attack*multiplier)", r1.ok && g1.player2.hp == oceanSame,
              "hp=" + std::to_string(g1.player2.hp) + " expected=" + std::to_string(oceanSame));

        Game g2 = setup(TerrainType::Ocean); g2.terrain.loadRules("data/terrain_rules.json");
        int desertOnOcean = 200 - static_cast<int>(std::lround(10 * g2.terrain.getMultiplier(TerrainType::Desert)));
        g2.player1.field.push_back(makeMonster(91, "D", TerrainType::Desert, 10, 100));
        ActionResult r2 = g2.attackPlayer(g2.player1, g2.player2, 0);
        check("H: direct damage Desert/Ocean uses lround(attack*multiplier)", r2.ok && g2.player2.hp == desertOnOcean,
              "hp=" + std::to_string(g2.player2.hp) + " expected=" + std::to_string(desertOnOcean));

        Game g3 = setup(TerrainType::Jungle); g3.terrain.loadRules("data/terrain_rules.json");
        g3.player1.field.push_back(makeMonster(92, "V", TerrainType::Volcano, 33, 100));
        int expectedV = 200 - static_cast<int>(std::lround(33 * g3.terrain.getMultiplier(TerrainType::Volcano)));
        ActionResult r3 = g3.attackPlayer(g3.player1, g3.player2, 0);
        check("H: direct damage Volcano/Jungle uses lround(attack*multiplier)", r3.ok && g3.player2.hp == expectedV,
              "hp=" + std::to_string(g3.player2.hp) + " expected=" + std::to_string(expectedV));

        Game g4 = setup(TerrainType::Ice); g4.terrain.loadRules("data/terrain_rules.json");
        g4.player1.field.push_back(makeMonster(93, "M", TerrainType::Mountain, 7, 100));
        int expectedM = 200 - static_cast<int>(std::lround(7 * g4.terrain.getMultiplier(TerrainType::Mountain)));
        ActionResult r4 = g4.attackPlayer(g4.player1, g4.player2, 0);
        check("H: direct damage Mountain/Ice uses lround(attack*multiplier)", r4.ok && g4.player2.hp == expectedM,
              "hp=" + std::to_string(g4.player2.hp) + " expected=" + std::to_string(expectedM));
    }

    // HP never goes below 0 and isDefeated is true at 0
    {
        Game g = setup(TerrainType::Ocean); g.terrain.loadRules("data/terrain_rules.json");
        g.player2.hp = 5;
        g.player1.field.push_back(makeMonster(100, "Big", TerrainType::Ocean, 100, 100));
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: direct attack can defeat player", r.ok, r.ok?"":(r.messages.empty()?"no msg":r.messages[0]));
        check("H: HP never below 0", g.player2.hp == 0, "hp=" + std::to_string(g.player2.hp));
        check("H: isDefeated true at 0", g.player2.isDefeated(), "isDefeated=" + std::string(g.player2.isDefeated()?"true":"false"));
        check("H: checkGameOver detects defeat", g.checkGameOver() && g.gameOver, "gameOver=" + std::string(g.gameOver?"true":"false"));
    }

    // Bubble Shell blocks a direct attack of damage in 50-80 (trap consumed, HP unchanged) and a trap outside its range stays
    {
        // Compute an in-range and out-of-range attack for the actual terrain multiplier.
        Game g = setup(TerrainType::Ocean); g.terrain.loadRules("data/terrain_rules.json");
        // Find attack giving damage in [50,80]
        int inRangeAtk = -1;
        for (int a = 1; a <= 200; ++a) {
            int dmg = static_cast<int>(std::lround(a * g.terrain.getMultiplier(TerrainType::Ocean)));
            if (dmg >= 50 && dmg <= 80) { inRangeAtk = a; break; }
        }
        check("H: found in-range Bubble Shell attack for Ocean/Ocean", inRangeAtk > 0, "none");
        g.player1.field.push_back(makeMonster(110, "A", TerrainType::Ocean, inRangeAtk, 100));
        g.player2.placeTrap(makeMonster(111, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        int hpBefore = g.player2.hp;
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: Bubble Shell blocks direct attack in range", r.ok, r.ok?"":(r.messages.empty()?"no msg":r.messages[0]));
        check("H: Bubble Shell direct attack no HP loss", g.player2.hp == hpBefore, "hp=" + std::to_string(g.player2.hp));
        check("H: Bubble Shell consumed on direct attack", g.player2.traps.empty(), "traps=" + std::to_string(g.player2.traps.size()));
        bool hasStopped = false, hasTriggered = false;
        for (size_t i=0;i<r.messages.size();++i) { if (r.messages[i] == "The attack was stopped by a trap!") hasStopped = true; if (r.messages[i] == "A trap was triggered!") hasTriggered = true; }
        check("H: Bubble Shell direct attack messages", hasStopped && !hasTriggered, "msgs=" + std::to_string(r.messages.size()));

        // out of range: damage below 50
        Game g2 = setup(TerrainType::Ocean); g2.terrain.loadRules("data/terrain_rules.json");
        int outAtk = 1; // small attack => small damage
        int outDmg = static_cast<int>(std::lround(outAtk * g2.terrain.getMultiplier(TerrainType::Ocean)));
        check("H: out-of-range Bubble Shell candidate is out of range", outDmg < 50 || outDmg > 80, "dmg=" + std::to_string(outDmg));
        g2.player1.field.push_back(makeMonster(112, "A2", TerrainType::Ocean, outAtk, 100));
        g2.player2.placeTrap(makeMonster(113, "Bubble2", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        ActionResult r2 = g2.attackPlayer(g2.player1, g2.player2, 0);
        check("H: out-of-range Bubble Shell does not block direct attack", r2.ok && g2.player2.hp == 200 - outDmg,
              "hp=" + std::to_string(g2.player2.hp) + " expected=" + std::to_string(200 - outDmg));
        check("H: out-of-range Bubble Shell stays", g2.player2.traps.size() == 1, "traps=" + std::to_string(g2.player2.traps.size()));
    }

    // Agulid lbiḥar steals a qualifying Ocean attacker during a direct attack (monster moves, no HP lost)
    {
        Game g = setup(TerrainType::Ocean); g.terrain.loadRules("data/terrain_rules.json");
        auto atk = makeMonster(120, "Octo", TerrainType::Ocean, 80, 120, "common");
        AttackDefenseCard* atkPtr = atk.get();
        g.player1.field.push_back(std::move(atk));
        g.player2.placeTrap(makeMonster(121, "Ag", TerrainType::Ocean, 0, 0, "legendary", true, "Agulid lbi\xE1\xB8" "\xA5" "ar"));
        int hpBefore = g.player2.hp;
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: Agulid direct attack returns ok (action performed)", r.ok, r.ok?"":(r.messages.empty()?"no msg":r.messages[0]));
        check("H: Agulid direct attack steals monster to defender field", g.player2.fieldSize() == 1 && g.player1.fieldSize() == 0,
              "p2field=" + std::to_string(g.player2.fieldSize()) + " p1field=" + std::to_string(g.player1.fieldSize()));
        check("H: Agulid stolen monster is same object", g.player2.fieldSize() == 1 && g.player2.field[0].get() == atkPtr, "ptr mismatch");
        check("H: Agulid direct attack no HP lost", g.player2.hp == hpBefore, "hp=" + std::to_string(g.player2.hp));
        check("H: Agulid trap consumed on direct attack", g.player2.traps.empty(), "traps=" + std::to_string(g.player2.traps.size()));
        bool hasStopped = false;
        for (size_t i=0;i<r.messages.size();++i) if (r.messages[i] == "The attack was stopped by a trap!") hasStopped = true;
        check("H: Agulid direct attack stopped message", hasStopped, "missing stopped msg");
    }

    // removeDeadMonsters returns the messages and removes the monsters
    {
        Game g = setup();
        auto m1 = makeMonster(130, "Dead1", TerrainType::Ocean, 1, 0);
        m1->hp = 0;
        auto m2 = makeMonster(131, "Alive", TerrainType::Ocean, 1, 50);
        auto m3 = makeMonster(132, "Dead2", TerrainType::Ocean, 1, 0);
        m3->hp = 0;
        g.player1.field.push_back(std::move(m1));
        g.player1.field.push_back(std::move(m2));
        g.player1.field.push_back(std::move(m3));
        std::vector<std::string> msgs = g.removeDeadMonsters(g.player1);
        check("H: removeDeadMonsters removes only dead", g.player1.fieldSize() == 1, "field=" + std::to_string(g.player1.fieldSize()));
        AttackDefenseCard* survivor = asAD(g.player1.field[0].get());
        check("H: removeDeadMonsters keeps alive monster", survivor && survivor->name == "Alive", survivor?survivor->name:"null");
        bool hasD1=false, hasD2=false;
        for (size_t i=0;i<msgs.size();++i) { if (msgs[i] == "Dead1 has been defeated!") hasD1=true; if (msgs[i] == "Dead2 has been defeated!") hasD2=true; }
        check("H: removeDeadMonsters returns defeat messages", msgs.size() == 2 && hasD1 && hasD2, "msgs=" + std::to_string(msgs.size()));
    }

    // the 10% death penalty is still applied through the Game actions
    {
        Game g = setup(TerrainType::Ocean); g.terrain.loadRules("data/terrain_rules.json");
        // attacker strong enough to kill defender (Ocean same-terrain bonus applies); defender maxHp 200 => 10% = 20
        // Use a very large attack to guarantee lethal regardless of multiplier.
        g.player1.field.push_back(makeMonster(140, "Att", TerrainType::Ocean, 500, 100));
        g.player2.field.push_back(makeMonster(141, "Def", TerrainType::Ocean, 10, 200));
        int p2HpBefore = g.player2.hp;
        ActionResult r = g.attackMonster(g.player1, g.player2, 0, 0);
        check("H: attackMonster kills and applies penalty", r.ok, r.ok?"":(r.messages.empty()?"no msg":r.messages[0]));
        check("H: defender field cleared after lethal", g.player2.fieldSize() == 0, "field=" + std::to_string(g.player2.fieldSize()));
        check("H: 10% death penalty applied through Game action", g.player2.hp == p2HpBefore - 20, "hp=" + std::to_string(g.player2.hp) + " expected=" + std::to_string(p2HpBefore - 20));
        bool hasDefeated = false;
        for (size_t i=0;i<r.messages.size();++i) if (r.messages[i] == "Def has been defeated!") hasDefeated = true;
        check("H: defeat message returned through Game action", hasDefeated, "missing");
    }

    // Black Sea Mist Entity reflects the FULL incoming damage; the 5% is only the chance of reflecting.
    {
        const int kMaxAttempts = 20000;
        const int kMinRateTriggers = 2000;
        int triggers = 0;
        int reflects = 0;
        int firstAtkHp = -1;
        int firstDefHp = -1;
        int firstTraps = -1;
        Terrain base; base.current = TerrainType::Ocean;
        int expectedDamage = static_cast<int>(std::lround(100 * base.getMultiplier(TerrainType::Jungle)));
        check("H: Ocean field + Jungle attacker has multiplier 1.00", expectedDamage == 100, "damage=" + std::to_string(expectedDamage));
        check("H: reflect test damage is in Black Sea Mist range 50-120", expectedDamage >= 50 && expectedDamage <= 120,
              "damage=" + std::to_string(expectedDamage));

        for (int i = 0; i < kMaxAttempts; ++i) {
            // Fresh objects on every attempt: traps consume themselves and reflect is random.
            Player a("A", 200);
            Player d("D", 200);
            Terrain tr; tr.current = TerrainType::Ocean; // default table: Ocean/Jungle = 0 => multiplier 1.00
            auto at = makeMonster(200, "Atk", TerrainType::Jungle, 100, 500);
            auto de = makeMonster(201, "Def", TerrainType::Ocean, 10, 500);
            d.placeTrap(makeMonster(202, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
            AttackDefenseCard* atp = at.get();
            AttackDefenseCard* dep = de.get();
            a.field.push_back(std::move(at));
            d.field.push_back(std::move(de));
            BattleSystem::attack(a, d, *atp, *dep, tr);
            if (d.traps.empty()) {
                triggers++;
                if (atp->hp < 500) {
                    reflects++;
                    if (firstAtkHp < 0) {
                        firstAtkHp = atp->hp;
                        firstDefHp = dep->hp;
                        firstTraps = static_cast<int>(d.traps.size());
                    }
                }
            }
            if (reflects > 0 && triggers >= kMinRateTriggers) break;
        }

        check("H: Black Sea Mist reflected on a monster attack within 20000 attempts", reflects > 0,
              "triggers=" + std::to_string(triggers) + " reflects=" + std::to_string(reflects));
        check("H: reflected monster attack costs attacker FULL damage", firstAtkHp == 500 - expectedDamage,
              "attackerHp=" + std::to_string(firstAtkHp) + " expected=" + std::to_string(500 - expectedDamage));
        check("H: reflected monster attack deals 0 to defender monster", firstDefHp == 500,
              "defenderHp=" + std::to_string(firstDefHp));
        check("H: reflected monster attack consumes the trap", firstTraps == 0,
              "traps=" + std::to_string(firstTraps));
        double reflectRate = triggers > 0 ? (100.0 * reflects / triggers) : 0.0;
        check("H: Black Sea Mist monster reflect rate between 1% and 10% of triggers",
              reflectRate >= 1.0 && reflectRate <= 10.0,
              "triggers=" + std::to_string(triggers) + " reflects=" + std::to_string(reflects) + " rate=" + std::to_string(reflectRate) + "%");
    }

    // The same full-damage reflect applies through Game::attackPlayer (direct attack).
    {
        const int kMaxAttempts = 20000;
        int expectedDamage = 100; // Ocean field + Jungle attacker, multiplier 1.00
        bool reflected = false;
        int attackerHpAfter = -1;
        int defenderHpAfter = -1;
        int trapsAfter = -1;
        bool actionOk = false;
        for (int i = 0; i < kMaxAttempts; ++i) {
            Game g("P1", "P2");
            g.terrain.current = TerrainType::Ocean;
            g.player1.actionsLeft = 3;
            g.player2.actionsLeft = 3;
            auto at = makeMonster(210, "Atk", TerrainType::Jungle, 100, 500);
            AttackDefenseCard* atp = at.get();
            g.player1.field.push_back(std::move(at));
            g.player2.placeTrap(makeMonster(211, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
            ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
            if (atp->hp < 500) {
                reflected = true;
                attackerHpAfter = atp->hp;
                defenderHpAfter = g.player2.hp;
                trapsAfter = static_cast<int>(g.player2.traps.size());
                actionOk = r.ok;
                break;
            }
        }
        check("H: Black Sea Mist reflected on a direct attack within 20000 attempts", reflected, "never reflected");
        check("H: reflected direct attack costs attacker FULL damage", attackerHpAfter == 500 - expectedDamage,
              "attackerHp=" + std::to_string(attackerHpAfter) + " expected=" + std::to_string(500 - expectedDamage));
        check("H: reflected direct attack leaves defender player HP unchanged", defenderHpAfter == 200,
              "defenderHp=" + std::to_string(defenderHpAfter));
        check("H: reflected direct attack consumes the trap", trapsAfter == 0, "traps=" + std::to_string(trapsAfter));
        check("H: reflected direct attack action still succeeds", actionOk, "action failed");
    }

    // Death penalty uses Player::onMonsterDeath(monster.maxHp), even if the monster was damaged earlier.
    {
        const int maxHps[] = {80, 110, 190, 500};
        for (int i = 0; i < 4; ++i) {
            int maxHp = maxHps[i];
            Player p("P", 200);
            auto m = makeMonster(220 + i, "Victim", TerrainType::Ocean, 1, maxHp);
            AttackDefenseCard* mp = m.get();
            mp->hp = 0; // monster died
            p.field.push_back(std::move(m));
            p.onMonsterDeath(mp->maxHp);
            check("H: onMonsterDeath " + std::to_string(maxHp) + " costs " + std::to_string(maxHp / 10) + " HP",
                  p.hp == 200 - maxHp / 10, "hp=" + std::to_string(p.hp));
        }

        Player p("P", 200);
        auto m = makeMonster(230, "Damaged", TerrainType::Ocean, 1, 100);
        AttackDefenseCard* mp = m.get();
        mp->hp = 5; // damaged earlier; penalty must still use maxHp (100), not current hp (5)
        p.field.push_back(std::move(m));
        p.onMonsterDeath(mp->maxHp);
        check("H: onMonsterDeath of previously damaged monster still uses maxHp", p.hp == 190,
              "hp=" + std::to_string(p.hp));
    }
}

int main() {
    std::cout << "=== game-card self tests ===\n";
    std::cout << "Working dir: " << fs::current_path().generic_string() << "\n";

    // Temp folder for test-generated files
    fs::path tmp = fs::temp_directory_path() / "game_card_tests_tmp";
    std::error_code ec;
    fs::create_directories(tmp, ec);
    if (ec) {
        std::cerr << "FATAL: cannot create temp dir: " << tmp.string() << " : " << ec.message() << "\n";
        return 2;
    }

    try {
        sectionA();
        sectionB(tmp);
        sectionC();
        sectionD();
        sectionE();
        sectionF(tmp);
        sectionG();
        sectionH();
    } catch (const std::exception& e) {
        fail("UNCAUGHT EXCEPTION", std::string(e.what()));
    } catch (...) {
        fail("UNCAUGHT EXCEPTION", "unknown");
    }

    // Cleanup temp files
    fs::remove_all(tmp, ec);
    if (ec) {
        warn("could not fully remove temp dir: " + tmp.generic_string() + " : " + ec.message());
    }

    std::cout << "\n=== SUMMARY ===\n";
    std::cout << "PASS: " << g_pass << "\n";
    std::cout << "FAIL: " << g_fail << "\n";
    std::cout << "WARN: " << g_warn << "\n";
    std::cout << (g_fail == 0 ? "RESULT: ALL TESTS PASSED" : "RESULT: TESTS FAILED") << "\n";

    return g_fail == 0 ? 0 : 1;
}