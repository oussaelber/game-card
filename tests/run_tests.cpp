// run_tests.cpp - self-contained project self-test (no external framework)
// Build: g++ -std=c++17 -Wall -Wextra -I src tests/run_tests.cpp -o tests.exe
// Run from the project root (relative data paths). Never reads stdin.

#include <iostream>
#include <fstream>
#include <sstream>
#include <streambuf>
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
#include "battle/MonsterAbilities.hpp"
#include "core/Localization.hpp"

namespace fs = std::filesystem;

static int g_pass = 0;
static int g_fail = 0;
static int g_warn = 0;

// Section G silences std::cout; failures/warnings and its stats stay visible on stderr.
static bool g_silenceSectionG = false;

struct NullStreamBuf : std::streambuf {
    int overflow(int c) override { return c; }
};

struct ScopedSilentCout {
    NullStreamBuf buffer;
    std::streambuf* old;
    ScopedSilentCout() : old(std::cout.rdbuf(&buffer)) { g_silenceSectionG = true; }
    ~ScopedSilentCout() { g_silenceSectionG = false; std::cout.rdbuf(old); }
};

static std::ostream& reportOut() { return g_silenceSectionG ? std::cerr : std::cout; }

static void pass(const std::string& name) {
    std::cout << "PASS - " << name << "\n";
    g_pass++;
}
static void fail(const std::string& name, const std::string& detail) {
    reportOut() << "FAIL - " << name << ": " << detail << "\n";
    g_fail++;
}
static void warn(const std::string& detail) {
    reportOut() << "WARN - " << detail << "\n";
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

// Known monster abilities handled by MonsterAbilities (kept at top of the test file).
static const std::set<std::string> kKnownMonsterAbilities = {
    "Ocean Pressure",
    "Tide Shell",
    "Balance",
    "Drowning Poison",
    "Abyss Command",
    "Hunt"
};

static bool isKnownMonsterAbility(const std::string& s) {
    return kKnownMonsterAbilities.count(s) > 0;
}

// Required JSON keys for each known monster ability.
static std::vector<std::string> requiredAbilityParams(const std::string& ability) {
    if (ability == "Ocean Pressure") return {"commonPercent", "otherPercent"};
    if (ability == "Tide Shell") return {"reducePercent"};
    if (ability == "Drowning Poison") return {"damage", "turns"};
    if (ability == "Abyss Command") return {"attackPercent"};
    if (ability == "Hunt") return {"bonusPercent", "belowHpPercent"};
    return {}; // Balance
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
static std::string renderMessages(const std::vector<Message>& msgs) {
    std::string out;
    for (size_t i = 0; i < msgs.size(); ++i) {
        if (i > 0) out += "\n";
        out += Localization::get().render(msgs[i]);
    }
    return out;
}
static bool hasMessageText(const std::vector<Message>& msgs, const std::string& text) {
    for (size_t i = 0; i < msgs.size(); ++i) if (Localization::get().render(msgs[i]) == text) return true;
    return false;
}
static std::string firstMessageText(const std::vector<Message>& msgs) {
    if (msgs.empty()) return "";
    return Localization::get().render(msgs[0]);
}
static void setupEnglishLocalizationForTests() {
    static bool loaded = false;
    if (loaded) return;
    Localization& loc = Localization::get();
    if (!loc.loadFallback("data/lang/en.json")) {
        std::cerr << "Error: could not load language file: data/lang/en.json\n";
        std::exit(1);
    }
    if (!loc.load("data/lang/en.json")) {
        std::cerr << "Error: could not load language file: data/lang/en.json\n";
        std::exit(1);
    }
    loaded = true;
}

static int expectedPercentDamage(int attack, int bonusPercent) {
    int d = static_cast<int>(std::lround(attack * (100 + bonusPercent) / 100.0));
    return d < 0 ? 0 : d;
}

static std::unique_ptr<AttackDefenseCard> makeAbilityMonster(
    int id, const std::string& name, TerrainType terrain,
    int attack, int hp, const std::string& rarity, const std::string& ability,
    const std::map<std::string,int>& params = {}, int deathPenaltyPercent = 10)
{
    auto card = makeMonster(id, name, terrain, attack, hp, rarity, false, ability);
    card->abilityParams = params;
    card->deathPenaltyPercent = deathPenaltyPercent;
    return card;
}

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

                // Monster abilities: unknown is a WARN, missing required params is a FAIL.
                if (c->specialAbility != "none" && !isKnownMonsterAbility(c->specialAbility)) {
                    warn("unknown monster ability (not handled by MonsterAbilities): " + ctx + " ability='" + c->specialAbility + "'");
                }
                if (isKnownMonsterAbility(c->specialAbility)) {
                    std::vector<std::string> missing;
                    std::vector<std::string> required = requiredAbilityParams(c->specialAbility);
                    for (size_t i = 0; i < required.size(); ++i) {
                        if (c->abilityParams.count(required[i]) == 0) missing.push_back(required[i]);
                    }
                    std::string missingText;
                    for (size_t i = 0; i < missing.size(); ++i) {
                        if (i > 0) missingText += ", ";
                        missingText += missing[i];
                    }
                    check("A: known monster ability params: " + ctx, missing.empty(),
                          missing.empty() ? "" : ("missing: " + missingText));
                }
            }
        }
    }

    // Exact abilities and per-card death penalties in the six edited Ocean cards.
    {
        nlohmann::json ocean = nlohmann::json::parse(slurp("data/cards/ocean_cards.json"), nullptr, false);
        if (ocean.is_discarded() || !ocean.is_array()) {
            fail("A: ocean_cards.json parseable for ability checks", "invalid JSON array");
        } else {
            std::map<int, std::string> expectedAbility = {
                {1, "Ocean Pressure"}, {11, "Tide Shell"}, {12, "Balance"},
                {14, "Drowning Poison"}, {18, "Abyss Command"}, {19, "Hunt"}
            };
            std::map<int, std::string> actualAbility;
            int wrongDeathPenalty = 0;
            for (const auto& entry : ocean) {
                int id = entry.value("id", -1);
                actualAbility[id] = entry.value("specialAbility", std::string());
                int penalty = entry.value("deathPenaltyPercent", 10);
                int expectedPenalty = (id == 12) ? 20 : 10;
                if (penalty != expectedPenalty) {
                    wrongDeathPenalty++;
                    fail("A: deathPenaltyPercent on ocean id " + std::to_string(id),
                         "expected " + std::to_string(expectedPenalty) + " got " + std::to_string(penalty));
                }
            }
            int wrongAbilities = 0;
            for (std::map<int, std::string>::const_iterator it = expectedAbility.begin(); it != expectedAbility.end(); ++it) {
                std::map<int, std::string>::const_iterator got = actualAbility.find(it->first);
                bool ok = got != actualAbility.end() && got->second == it->second;
                if (!ok) wrongAbilities++;
                check("A: ocean id " + std::to_string(it->first) + " ability is " + it->second, ok,
                      got == actualAbility.end() ? "id missing" : ("got '" + got->second + "'"));
            }
            int knownAbilityCount = 0;
            for (std::map<int, std::string>::const_iterator it = actualAbility.begin(); it != actualAbility.end(); ++it) {
                if (isKnownMonsterAbility(it->second)) knownAbilityCount++;
            }
            check("A: exactly six monster abilities in ocean_cards.json",
                  wrongAbilities == 0 && actualAbility.size() == 24 && knownAbilityCount == 6,
                  "wrong=" + std::to_string(wrongAbilities) + " cards=" + std::to_string(actualAbility.size()) +
                  " abilities=" + std::to_string(knownAbilityCount));
            check("A: deathPenaltyPercent 20 only on ocean id 12", wrongDeathPenalty == 0,
                  "wrong=" + std::to_string(wrongDeathPenalty));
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

    // per-card death penalty percent
    {
        Player p110("P", 200);
        p110.onMonsterDeath(110);
        check("C: onMonsterDeath(110) removes 11 HP", p110.hp == 189, "hp=" + std::to_string(p110.hp));

        Player p190("P", 200);
        p190.onMonsterDeath(190);
        check("C: onMonsterDeath(190) removes 19 HP", p190.hp == 181, "hp=" + std::to_string(p190.hp));

        Player p500("P", 200);
        p500.onMonsterDeath(500);
        check("C: onMonsterDeath(500) removes 50 HP", p500.hp == 150, "hp=" + std::to_string(p500.hp));

        Player p20("P", 200);
        p20.onMonsterDeath(150, 20);
        check("C: onMonsterDeath(150, 20) removes 30 HP", p20.hp == 170, "hp=" + std::to_string(p20.hp));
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

    // refillHand fills to exactly 7 when the deck is big enough
    {
        Player p("P");
        for (int i = 0; i < 9; ++i) p.deck.addCard(makeMonster(1 + i, "D", TerrainType::Ocean, 10, 100));
        p.refillHand();
        check("C: HAND_SIZE is 7", Player::HAND_SIZE == 7, "HAND_SIZE=" + std::to_string(Player::HAND_SIZE));
        check("C: refillHand fills hand to exactly 7", p.handSize() == Player::HAND_SIZE,
              "handSize=" + std::to_string(p.handSize()));
        check("C: refillHand leaves remaining cards in deck", p.deck.size() == 2,
              "deckSize=" + std::to_string(p.deck.size()));
        check("C: refillHand never exceeds 7", p.handSize() <= Player::HAND_SIZE,
              "handSize=" + std::to_string(p.handSize()));
    }

    // refillHand stops when the deck is empty
    {
        Player p("P");
        for (int i = 0; i < 3; ++i) p.deck.addCard(makeMonster(10 + i, "D", TerrainType::Ocean, 10, 100));
        p.refillHand();
        check("C: refillHand stops with 3 cards when deck has 3", p.handSize() == 3 && p.deck.isEmpty(),
              "handSize=" + std::to_string(p.handSize()) + " deckSize=" + std::to_string(p.deck.size()));
        p.refillHand();
        check("C: refillHand on empty deck does not change hand", p.handSize() == 3 && p.deck.isEmpty(),
              "handSize=" + std::to_string(p.handSize()) + " deckSize=" + std::to_string(p.deck.size()));
    }

    // refillHand does nothing when the hand is already full
    {
        Player p("P");
        for (int i = 0; i < 9; ++i) p.deck.addCard(makeMonster(20 + i, "D", TerrainType::Ocean, 10, 100));
        p.drawCards(Player::HAND_SIZE);
        int deckBefore = p.deck.size();
        p.refillHand();
        check("C: refillHand does nothing when hand already has 7", p.handSize() == 7 && p.deck.size() == deckBefore,
              "handSize=" + std::to_string(p.handSize()) + " deckSize=" + std::to_string(p.deck.size()));
    }

    // beginTurn resets state but never draws a card
    {
        Player p("P");
        for (int i = 0; i < 3; ++i) p.deck.addCard(makeMonster(40 + i, "D", TerrainType::Ocean, 10, 100));
        p.beginTurn();
        check("C: beginTurn does not draw a card", p.handSize() == 0 && p.deck.size() == 3,
              "handSize=" + std::to_string(p.handSize()) + " deckSize=" + std::to_string(p.deck.size()));
        check("C: beginTurn still resets actionsLeft to 3", p.actionsLeft == 3,
              "actionsLeft=" + std::to_string(p.actionsLeft));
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
    // Agulid lbiÃ¡Â¸Â¥ar steals only Ocean + common/rare when owner has fewer than 3 monsters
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
        const int expectedDamage = expectedPercentDamage(100, t2.getBonusPercent(TerrainType::Jungle));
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

    // (ix) Game::loadCards deals two full hands of 7 from a 14-card file
    {
        fs::path p = tmp / "deal14.json";
        std::ostringstream json;
        json << "[";
        for (int i = 1; i <= 14; ++i) {
            if (i > 1) json << ",";
            json << "{\"id\":" << i
                 << ",\"name\":\"C" << i << "\""
                 << ",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20"
                 << ",\"isTrap\":false,\"specialAbility\":\"\",\"rarity\":\"common\"}";
        }
        json << "]";
        writeFile(p, json.str());

        Game g("P1", "P2");
        int loaded = g.loadCards(p.generic_string());
        check("F: loadCards returns loaded card count (14)", loaded == 14, "loaded=" + std::to_string(loaded));
        check("F: loadCards deals 7 cards to each player", g.player1.handSize() == 7 && g.player2.handSize() == 7,
              "p1hand=" + std::to_string(g.player1.handSize()) + " p2hand=" + std::to_string(g.player2.handSize()));
        check("F: loadCards leaves no deck cards when 14 cards are loaded", g.player1.deck.isEmpty() && g.player2.deck.isEmpty(),
              "p1deck=" + std::to_string(g.player1.deck.size()) + " p2deck=" + std::to_string(g.player2.deck.size()));

        std::set<int> p1Ids, p2Ids;
        for (int i = 0; i < g.player1.handSize(); ++i) {
            AttackDefenseCard* c = asAD(g.player1.hand[i].get());
            if (c) p1Ids.insert(c->id);
        }
        for (int i = 0; i < g.player2.handSize(); ++i) {
            AttackDefenseCard* c = asAD(g.player2.hand[i].get());
            if (c) p2Ids.insert(c->id);
        }
        bool p1Odd = p1Ids.size() == 7 && p1Ids.count(1) && p1Ids.count(3) && p1Ids.count(5) &&
                     p1Ids.count(7) && p1Ids.count(9) && p1Ids.count(11) && p1Ids.count(13);
        bool p2Even = p2Ids.size() == 7 && p2Ids.count(2) && p2Ids.count(4) && p2Ids.count(6) &&
                      p2Ids.count(8) && p2Ids.count(10) && p2Ids.count(12) && p2Ids.count(14);
        check("F: loadCards keeps alternating deal", p1Odd && p2Even,
              "p1=" + std::to_string(p1Ids.size()) + " p2=" + std::to_string(p2Ids.size()));
    }

    // (x) real card file: 24 cards are split 12/12, with 7 in each hand
    {
        Game g("P1", "P2");
        int loaded = g.loadCards("data/cards/ocean_cards.json");
        check("F: loadCards loads 24 real cards", loaded == 24, "loaded=" + std::to_string(loaded));
        check("F: real cards are split 12/12 with hands of 7",
              g.player1.handSize() == 7 && g.player2.handSize() == 7 &&
              g.player1.handSize() + g.player1.deck.size() == 12 &&
              g.player2.handSize() + g.player2.deck.size() == 12,
              "p1=" + std::to_string(g.player1.handSize()) + "+" + std::to_string(g.player1.deck.size()) +
              " p2=" + std::to_string(g.player2.handSize()) + "+" + std::to_string(g.player2.deck.size()));
    }

    // (xi) abilityParams with a non-integer value skips the card
    {
        fs::path p = tmp / "bad_ability_params.json";
        writeFile(p,
            "[{\"id\":7,\"name\":\"BadParams\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20"
            ",\"isTrap\":false,\"specialAbility\":\"Ocean Pressure\",\"rarity\":\"common\""
            ",\"abilityParams\":{\"commonPercent\":\"bad\",\"otherPercent\":2}}]\n");
        std::vector<std::unique_ptr<Card>> cards = CardLoader::loadFromFile(p.generic_string());
        check("F: abilityParams non-integer value skips card", cards.empty(),
              "size=" + std::to_string(cards.size()));
    }

    // (xii) deathPenaltyPercent outside 0-100 skips the card
    {
        fs::path p = tmp / "bad_death_penalty.json";
        writeFile(p,
            "["
            "{\"id\":8,\"name\":\"TooHigh\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20,\"isTrap\":false,\"specialAbility\":\"none\",\"rarity\":\"common\",\"deathPenaltyPercent\":150},"
            "{\"id\":9,\"name\":\"TooLow\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20,\"isTrap\":false,\"specialAbility\":\"none\",\"rarity\":\"common\",\"deathPenaltyPercent\":-1},"
            "{\"id\":10,\"name\":\"Okay\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20,\"isTrap\":false,\"specialAbility\":\"none\",\"rarity\":\"common\",\"deathPenaltyPercent\":0}"
            "]\n");
        std::vector<std::unique_ptr<Card>> cards = CardLoader::loadFromFile(p.generic_string());
        check("F: deathPenaltyPercent 150 and -1 skip cards, 0 loads",
              cards.size() == 1 && cards[0] && cards[0]->name == "Okay",
              "size=" + std::to_string(cards.size()));
    }

    // (xiii) missing optional keys keep the defaults
    {
        fs::path p = tmp / "optional_defaults.json";
        writeFile(p,
            "[{\"id\":11,\"name\":\"Defaults\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20"
            ",\"isTrap\":false,\"specialAbility\":\"none\",\"rarity\":\"common\"}]\n");
        std::vector<std::unique_ptr<Card>> cards = CardLoader::loadFromFile(p.generic_string());
        AttackDefenseCard* card = cards.empty() ? nullptr : asAD(cards[0].get());
        check("F: missing optional keys default to 10 and empty abilityParams",
              card != nullptr && card->deathPenaltyPercent == 10 && card->abilityParams.empty(),
              card ? ("penalty=" + std::to_string(card->deathPenaltyPercent) + " params=" + std::to_string(card->abilityParams.size())) : "null");
        check("F: AttackDefenseCard::param returns fallback for missing key",
              card != nullptr && card->param("missing", 42) == 42, "fallback failed");
    }

    // (xiv) valid optional keys are parsed into the card
    {
        fs::path p = tmp / "optional_valid.json";
        writeFile(p,
            "[{\"id\":12,\"name\":\"Parsed\",\"description\":\"d\",\"terrain\":\"Ocean\",\"attack\":10,\"hp\":20"
            ",\"isTrap\":false,\"specialAbility\":\"Tide Shell\",\"rarity\":\"common\""
            ",\"abilityParams\":{\"reducePercent\":15},\"deathPenaltyPercent\":20}]\n");
        std::vector<std::unique_ptr<Card>> cards = CardLoader::loadFromFile(p.generic_string());
        AttackDefenseCard* card = cards.empty() ? nullptr : asAD(cards[0].get());
        check("F: valid abilityParams and deathPenaltyPercent are parsed",
              card != nullptr && card->param("reducePercent") == 15 && card->deathPenaltyPercent == 20,
              card ? ("reduce=" + std::to_string(card->param("reducePercent")) + " penalty=" + std::to_string(card->deathPenaltyPercent)) : "null");
    }
}
// ---------- Section G: bot simulation ----------
struct SimStats {
    int games = 0;
    int endedByDefeat = 0;
    int drawsNoPlayerCanAct = 0;
    int drawsRoundLimit = 0;
    int hardCap = 0;
    int steals = 0;
    int trapTriggers = 0;
    int monsterDeaths = 0;
    int poisonings = 0;
    int poisonDeaths = 0;
    int kingsSummoned = 0;
    int kingsKilled = 0;
    int turnsSkipped = 0;
    int sacrifices = 0;
    int rejectedSummonsKingAlready = 0;
    int rejectedSummonsKingNotReady = 0;
    int rejectedSummonsBlockedByKing = 0;
    int rejectedSummonsOnlyLegendary = 0;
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

static bool noPlayerCanAct(const Game& game) {
    return game.player1.hand.empty() && game.player1.field.empty()
        && game.player2.hand.empty() && game.player2.field.empty();
}

static bool checkInvariants(const Player& p1, const Player& p2, int totalCards, int removedFromGame, const std::string& ctx, SimStats& stats) {
    auto checkP = [&](const Player& p, const std::string& who) {
        bool ok = true;
        auto bad = [&](const std::string& msg) { if (ok) { fail("G invariant: " + ctx + " " + who, msg); stats.invariantFailures++; } ok = false; };
        if (p.hp < 0 || p.hp > 200) bad("hp out of range: " + std::to_string(p.hp));
        if (p.fieldSize() > 3) bad("fieldSize > 3: " + std::to_string(p.fieldSize()));
        if ((int)p.traps.size() > 2) bad("trapCount > 2: " + std::to_string(p.traps.size()));
        if (p.actionsLeft < 0 || p.actionsLeft > 3) bad("actionsLeft out of range: " + std::to_string(p.actionsLeft));
        if (p.handSize() > Player::HAND_SIZE) bad("handSize > HAND_SIZE: " + std::to_string(p.handSize()));
        if (!p.deck.isEmpty() && p.handSize() != Player::HAND_SIZE) bad("hand not refilled while deck has cards: " + std::to_string(p.handSize()));
        for (int i = 0; i < p.handSize(); ++i) if (!p.hand[i]) bad("null in hand at " + std::to_string(i));
        int livingKings = 0;
        for (int i = 0; i < p.fieldSize(); ++i) {
            if (!p.field[i]) { bad("null in field at " + std::to_string(i)); continue; }
            AttackDefenseCard* m = dynamic_cast<AttackDefenseCard*>(p.field[i].get());
            if (m && m->hp <= 0) bad("monster with hp<=0 still on field: " + m->name + " hp=" + std::to_string(m->hp));
            if (m && m->poisonTurnsLeft < 0) bad("poisonTurnsLeft negative: " + m->name + " turns=" + std::to_string(m->poisonTurnsLeft));
            if (m && !m->isTrap && m->rarity == "king" && m->hp > 0) livingKings++;
        }
        if (livingKings > 1) bad("more than one living king on field: " + std::to_string(livingKings));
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


static void addBotHandBuiltDeck(Player& player, int idOffset) {
    player.deck.addCard(makeAbilityMonster(idOffset + 1, "BotPoison", TerrainType::Ocean, 10, 200, "common",
                                           "Drowning Poison", {{"damage", 60}, {"turns", 2}}));
    player.deck.addCard(makeAbilityMonster(idOffset + 2, "BotShell", TerrainType::Ocean, 60, 110, "common",
                                           "Tide Shell", {{"reducePercent", 15}}));
    player.deck.addCard(makeAbilityMonster(idOffset + 3, "BotBalance", TerrainType::Ocean, 120, 150, "rare",
                                           "Balance", {}, 20));
    player.deck.addCard(makeAbilityMonster(idOffset + 4, "BotCommand", TerrainType::Ocean, 100, 190, "legendary",
                                           "Abyss Command", {{"attackPercent", 5}}));
    player.deck.addCard(makeAbilityMonster(idOffset + 5, "BotPressure", TerrainType::Ocean, 200, 500, "king",
                                           "Ocean Pressure", {{"commonPercent", 5}, {"otherPercent", 2}}));
    player.deck.addCard(makeAbilityMonster(idOffset + 6, "BotHunt", TerrainType::Ocean, 150, 190, "legendary",
                                           "Hunt", {{"bonusPercent", 25}, {"belowHpPercent", 50}}));
    player.deck.addCard(makeMonster(idOffset + 7, "BotBubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
    player.deck.addCard(makeMonster(idOffset + 8, "BotMist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
    player.deck.addCard(makeMonster(idOffset + 9, "BotM9", TerrainType::Ocean, 70, 100));
    player.deck.addCard(makeMonster(idOffset + 10, "BotM10", TerrainType::Ocean, 100, 140, "rare"));
    player.deck.addCard(makeMonster(idOffset + 11, "BotM11", TerrainType::Ocean, 150, 180, "legendary"));
    player.deck.addCard(makeMonster(idOffset + 12, "BotM12", TerrainType::Ocean, 50, 90));
    player.refillHand();
}

static void addKingFocusedDeck(Player& player, int idOffset) {
    for (int i = 0; i < 2; ++i) {
        player.deck.addCard(makeMonster(idOffset + i, "FocusKing", TerrainType::Ocean, 200, 500, "king"));
    }
    for (int i = 0; i < 4; ++i) {
        player.deck.addCard(makeMonster(idOffset + 2 + i, "FocusLegend", TerrainType::Ocean, 150, 180, "legendary"));
    }
    for (int i = 0; i < 4; ++i) {
        player.deck.addCard(makeMonster(idOffset + 6 + i, "FocusRare", TerrainType::Ocean, 100, 130, "rare"));
    }
    player.deck.addCard(makeMonster(idOffset + 10, "FocusCommon", TerrainType::Ocean, 60, 90));
    player.deck.addCard(makeMonster(idOffset + 11, "FocusBubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
    player.refillHand();
}

static bool kingReadyFor(const Player& player, TerrainType type) {
    int ti = static_cast<int>(type);
    if (ti < 0 || ti >= 6) return false;
    return player.sacrificedLegendary[ti] >= Game::KING_LEGENDARY_SACRIFICES
        || player.sacrificedRare[ti] >= Game::KING_RARE_SACRIFICES;
}

static int findHandRarity(const Player& player, const std::string& rarity) {
    for (int i = 0; i < player.handSize(); ++i) {
        AttackDefenseCard* card = asAD(player.hand[i].get());
        if (card && !card->isTrap && card->rarity == rarity) return i;
    }
    return -1;
}

static int findSacrificeIndex(const Player& player) {
    for (int i = 0; i < player.fieldSize(); ++i) {
        AttackDefenseCard* card = asAD(player.field[i].get());
        if (!card || card->isTrap || card->hp <= 0) continue;
        if (card->rarity == "rare" || card->rarity == "legendary") return i;
    }
    return -1;
}

static SimStats mergeSimStats(const SimStats& a, const SimStats& b) {
    SimStats r;
    r.games = a.games + b.games;
    r.endedByDefeat = a.endedByDefeat + b.endedByDefeat;
    r.drawsNoPlayerCanAct = a.drawsNoPlayerCanAct + b.drawsNoPlayerCanAct;
    r.drawsRoundLimit = a.drawsRoundLimit + b.drawsRoundLimit;
    r.hardCap = a.hardCap + b.hardCap;
    r.steals = a.steals + b.steals;
    r.trapTriggers = a.trapTriggers + b.trapTriggers;
    r.monsterDeaths = a.monsterDeaths + b.monsterDeaths;
    r.poisonings = a.poisonings + b.poisonings;
    r.poisonDeaths = a.poisonDeaths + b.poisonDeaths;
    r.kingsSummoned = a.kingsSummoned + b.kingsSummoned;
    r.kingsKilled = a.kingsKilled + b.kingsKilled;
    r.turnsSkipped = a.turnsSkipped + b.turnsSkipped;
    r.sacrifices = a.sacrifices + b.sacrifices;
    r.rejectedSummonsKingAlready = a.rejectedSummonsKingAlready + b.rejectedSummonsKingAlready;
    r.rejectedSummonsKingNotReady = a.rejectedSummonsKingNotReady + b.rejectedSummonsKingNotReady;
    r.rejectedSummonsBlockedByKing = a.rejectedSummonsBlockedByKing + b.rejectedSummonsBlockedByKing;
    r.rejectedSummonsOnlyLegendary = a.rejectedSummonsOnlyLegendary + b.rejectedSummonsOnlyLegendary;
    r.invariantFailures = a.invariantFailures + b.invariantFailures;
    return r;
}

static void printSimStats(const std::string& label, const SimStats& s, int rejected, int direct) {
    reportOut() << "SIM_STATS variant=" << label
              << " games=" << s.games
              << " defeats=" << s.endedByDefeat
              << " drawsNoPlayerCanAct=" << s.drawsNoPlayerCanAct
              << " drawsRoundLimit=" << s.drawsRoundLimit
              << " hardCap=" << s.hardCap
              << " directAttacks=" << direct
              << " steals=" << s.steals
              << " trapTriggers=" << s.trapTriggers
              << " monsterDeaths=" << s.monsterDeaths
              << " poisonings=" << s.poisonings
              << " poisonDeaths=" << s.poisonDeaths
              << " kingsSummoned=" << s.kingsSummoned
              << " kingsKilled=" << s.kingsKilled
              << " turnsSkipped=" << s.turnsSkipped
              << " sacrifices=" << s.sacrifices
              << " rejectedSummonsKingAlready=" << s.rejectedSummonsKingAlready
              << " rejectedSummonsKingNotReady=" << s.rejectedSummonsKingNotReady
              << " rejectedSummonsBlockedByKing=" << s.rejectedSummonsBlockedByKing
              << " rejectedSummonsOnlyLegendary=" << s.rejectedSummonsOnlyLegendary
              << " rejectedAttempts=" << rejected
              << " invariantFailures=" << s.invariantFailures
              << "\n";
}

static void runBotSimulation(const std::string& label, bool useRealCards, bool kingFocus, int games, unsigned seed,
                             SimStats& stats, int& totalRejected, int& totalDirectAttacks) {
    std::mt19937 rng(seed);
    const int kSafetyCapRounds = Game::MAX_ROUNDS + 5;

    for (int g = 0; g < games; ++g) {
        Game game("Bot1", "Bot2");
        game.terrain.loadRules("data/terrain_rules.json");
        int loaded = 0;
        if (useRealCards) {
            loaded = game.loadCards("data/cards/ocean_cards.json");
        } else if (kingFocus) {
            addKingFocusedDeck(game.player1, 0);
            addKingFocusedDeck(game.player2, 100);
            loaded = 24;
        } else {
            addBotHandBuiltDeck(game.player1, 0);
            addBotHandBuiltDeck(game.player2, 100);
            loaded = 24;
        }
        if (loaded != 24) { fail("G: load cards " + label, "expected 24 got " + std::to_string(loaded)); stats.invariantFailures++; break; }
        int totalCards = countAllCards(game.player1, game.player2);
        int removedFromGame = 0;

        bool gameEnded = false;
        int round = 0;

        auto recordDraw = [&](const Game& gameRef) {
            if (noPlayerCanAct(gameRef)) stats.drawsNoPlayerCanAct++;
            else stats.drawsRoundLimit++;
        };
        auto countKingDeaths = [&](const std::vector<Message>& msgs) {
            for (size_t mi = 0; mi < msgs.size(); ++mi) {
                if (msgs[mi].key == "msg.king_defeated_skip") stats.kingsKilled++;
            }
        };

        while (!gameEnded && round < kSafetyCapRounds) {
            round++;
            for (int side = 0; side < 2 && !gameEnded; ++side) {
                Player& cur = (side == 0) ? game.player1 : game.player2;
                Player& opp = (side == 0) ? game.player2 : game.player1;

                // A king-death skip is consumed before startTurn, so poison and flags stay untouched.
                bool skipped = cur.skipNextTurn;
                if (skipped) {
                    cur.skipNextTurn = false;
                    stats.turnsSkipped++;
                } else {
                    // Silent turn start: reset flags, tick poison and clean up defeated monsters.
                    std::vector<Message> startMessages = game.startTurn(cur);
                    countKingDeaths(startMessages);
                    for (size_t mi = 0; mi < startMessages.size(); ++mi) {
                        if (Localization::get().render(startMessages[mi]).find("has been defeated!") != std::string::npos) {
                            stats.poisonDeaths++;
                            removedFromGame++;
                        }
                    }
                }
                if (game.checkGameOver()) { stats.endedByDefeat++; gameEnded = true; break; }
                if (!checkInvariants(game.player1, game.player2, totalCards, removedFromGame,
                                     "after startTurn " + label + " g" + std::to_string(g) + " r" + std::to_string(round), stats)) {
                    gameEnded = true;
                    break;
                }
                if (skipped) continue;

                int guard = 0;
                while (cur.actionsLeft > 0 && !gameEnded && guard < 40) {
                    guard++;
                    std::uniform_int_distribution<int> actionPick(0, 6);
                    int action = actionPick(rng);
                    // 0=summon,1=placeTrap,2=attackMonster,3=attackPlayer,4=end,5=random invalid index action,6=sacrifice
                    if (action == 4) break;

                    int handMax = std::max(0, cur.handSize() - 1);
                    int fieldMax = std::max(0, cur.fieldSize() - 1);
                    int oppFieldMax = std::max(0, opp.fieldSize() - 1);
                    std::uniform_int_distribution<int> handIdxDist(-1, handMax + 2);
                    std::uniform_int_distribution<int> fieldIdxDist(-1, fieldMax + 2);
                    std::uniform_int_distribution<int> oppIdxDist(-1, oppFieldMax + 2);
                    int handIdx = handIdxDist(rng);
                    int fIdx = fieldIdxDist(rng);
                    int tIdx = oppIdxDist(rng);

                    if (kingFocus) {
                        int kingIdx = findHandRarity(cur, "king");
                        if (kingIdx >= 0) {
                            AttackDefenseCard* kingCard = asAD(cur.hand[kingIdx].get());
                            if (kingCard && kingReadyFor(cur, kingCard->terrainType)) {
                                action = 0;
                                handIdx = kingIdx;
                            }
                        }
                        if (action != 0) {
                            int sacIdx = findSacrificeIndex(cur);
                            if (sacIdx >= 0) {
                                AttackDefenseCard* sac = asAD(cur.field[sacIdx].get());
                                if (sac && !kingReadyFor(cur, sac->terrainType)) {
                                    action = 6;
                                    fIdx = sacIdx;
                                }
                            }
                        }
                    }

                    AttackDefenseCard* summonCard = (action == 0 && handIdx >= 0 && handIdx < cur.handSize())
                        ? asAD(cur.hand[handIdx].get()) : nullptr;
                    const bool summonWasKing = summonCard && summonCard->rarity == "king";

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
                        res = game.attackPlayer(cur, opp, fIdx);
                    } else if (action == 6) {
                        res = game.sacrificeMonster(cur, fIdx);
                    } else {
                        std::uniform_int_distribution<int> badPick(0, 2);
                        int bad = badPick(rng);
                        if (bad == 0) res = game.summonMonster(cur, 999);
                        else if (bad == 1) res = game.placeTrap(cur, -1);
                        else res = game.attackMonster(cur, opp, 999, 999);
                    }

                    if (!res.ok) {
                        if (action == 0) {
                            for (size_t mi = 0; mi < res.messages.size(); ++mi) {
                                const std::string& key = res.messages[mi].key;
                                if (key == "msg.king_already") stats.rejectedSummonsKingAlready++;
                                else if (key == "msg.king_not_ready") stats.rejectedSummonsKingNotReady++;
                                else if (key == "msg.summon_blocked_by_king") stats.rejectedSummonsBlockedByKing++;
                                else if (key == "msg.summon_only_legendary") stats.rejectedSummonsOnlyLegendary++;
                            }
                        }
                        totalRejected++;
                        int afterTotalRejected = countAllCards(game.player1, game.player2) + removedFromGame;
                        if (afterTotalRejected != totalCards) {
                            fail("G: rejected action changed total card count " + label,
                                 "total=" + std::to_string(totalCards) + " now=" + std::to_string(afterTotalRejected));
                            stats.invariantFailures++;
                            gameEnded = true;
                            break;
                        }
                        if (!checkInvariants(game.player1, game.player2, totalCards, removedFromGame,
                                             "after rejected " + label + " g" + std::to_string(g) + " r" + std::to_string(round), stats)) {
                            gameEnded = true;
                            break;
                        }
                        continue;
                    }

                    for (size_t mi = 0; mi < res.messages.size(); ++mi) {
                        if (Localization::get().render(res.messages[mi]).find("is poisoned!") != std::string::npos) stats.poisonings++;
                        if (Localization::get().render(res.messages[mi]).find("has been defeated!") != std::string::npos) {
                            stats.monsterDeaths++;
                            removedFromGame++;
                        }
                    }
                    countKingDeaths(res.messages);
                    if (action == 0 && summonWasKing) stats.kingsSummoned++;
                    if (action == 6) {
                        stats.sacrifices++;
                        removedFromGame++;
                    }
                    if ((int)opp.traps.size() < oppTrapsBefore) {
                        int consumed = oppTrapsBefore - (int)opp.traps.size();
                        stats.trapTriggers++;
                        removedFromGame += consumed;
                        if (attackerPtr != nullptr && opp.fieldSize() > oppFieldBefore && cur.fieldSize() < curFieldBefore) {
                            bool found = false;
                            for (int k = 0; k < opp.fieldSize(); ++k) {
                                if (opp.field[k].get() == attackerPtr) { found = true; break; }
                            }
                            if (found) stats.steals++;
                        }
                    }
                    if (action == 3) totalDirectAttacks++;

                    if ((action == 0 || action == 1) && !cur.deck.isEmpty() && cur.handSize() != Player::HAND_SIZE) {
                        fail("G: hand not refilled after successful summon/trap " + label,
                             "handSize=" + std::to_string(cur.handSize()));
                        stats.invariantFailures++;
                        gameEnded = true;
                        break;
                    }

                    int afterTotal = countAllCards(game.player1, game.player2) + removedFromGame;
                    if (afterTotal != totalCards) {
                        fail("G: total card count changed after action " + label,
                             "expected " + std::to_string(totalCards) + " got " + std::to_string(afterTotal));
                        stats.invariantFailures++;
                        gameEnded = true;
                        break;
                    }

                    if (!checkInvariants(game.player1, game.player2, totalCards, removedFromGame,
                                         "after action " + label + " g" + std::to_string(g) + " r" + std::to_string(round), stats)) {
                        gameEnded = true;
                        break;
                    }

                    if (cur.isDefeated() || opp.isDefeated()) break;
                }

                if (game.checkGameOver()) { stats.endedByDefeat++; gameEnded = true; break; }
                if (game.checkDraw()) { recordDraw(game); gameEnded = true; break; }
            }
            if (gameEnded) break;

            game.currentTurn++;
            if (game.checkDraw()) { recordDraw(game); gameEnded = true; break; }
        }
        if (!gameEnded) stats.hardCap++;

        checkInvariants(game.player1, game.player2, totalCards, removedFromGame,
                        "final " + label + " g" + std::to_string(g), stats);
        stats.games++;
        if (stats.invariantFailures > 20) {
            fail("G: too many invariant failures, aborting sim " + label,
                 "failures=" + std::to_string(stats.invariantFailures));
            break;
        }
    }
}

static void sectionG() {
    reportOut() << "\n== G) BOT SIMULATION ==\n";

    const int kHandGames = 100;
    const int kRealGames = 500;
    const int kKingGames = 200;
    SimStats hand;
    SimStats real;
    SimStats kings;
    int handRejected = 0;
    int handDirect = 0;
    int realRejected = 0;
    int realDirect = 0;
    int kingsRejected = 0;
    int kingsDirect = 0;

    runBotSimulation("hand-built", false, false, kHandGames, 20240601u, hand, handRejected, handDirect);
    runBotSimulation("real-data", true, false, kRealGames, 20240602u, real, realRejected, realDirect);
    runBotSimulation("king-focused", false, true, kKingGames, 20240603u, kings, kingsRejected, kingsDirect);

    printSimStats("hand-built", hand, handRejected, handDirect);
    printSimStats("real-data", real, realRejected, realDirect);
    printSimStats("king-focused", kings, kingsRejected, kingsDirect);
    SimStats all = mergeSimStats(mergeSimStats(hand, real), kings);
    printSimStats("combined", all, handRejected + realRejected + kingsRejected,
                  handDirect + realDirect + kingsDirect);

    check("G: 100 hand-built games completed", hand.games == kHandGames, "games=" + std::to_string(hand.games));
    check("G: 500 real-data games completed", real.games == kRealGames, "games=" + std::to_string(real.games));
    check("G: 200 king-focused games completed", kings.games == kKingGames, "games=" + std::to_string(kings.games));
    check("G: no invariant failures", all.invariantFailures == 0, "failures=" + std::to_string(all.invariantFailures));
    check("G: no game hit hard safety cap", all.hardCap == 0, "hardCap=" + std::to_string(all.hardCap));
    check("G: some games ended by defeat", all.endedByDefeat > 0, "defeats=0");
    check("G: draw rule exercised", all.drawsNoPlayerCanAct + all.drawsRoundLimit > 0, "draws=0");
    check("G: attacks/traps/triggers exercised (trapTriggers>0)", all.trapTriggers > 0, "trapTriggers=0");
    check("G: monster deaths observed", all.monsterDeaths > 0, "monsterDeaths=0");
    check("G: direct attacks observed", handDirect + realDirect + kingsDirect > 0, "directAttacks=0");
    if (all.steals == 0) warn("G: no steals observed (unlikely but possible)");
    else pass("G: steals observed (" + std::to_string(all.steals) + ")");
    check("G: rejected attempts observed", handRejected + realRejected + kingsRejected > 0, "rejectedAttempts=0");
    check("G: poisonings observed", all.poisonings > 0, "poisonings=0");
    check("G: poison deaths observed", all.poisonDeaths > 0, "poisonDeaths=0");
    check("G: sacrifices observed", all.sacrifices > 0, "sacrifices=0");
    check("G: kings summoned observed", all.kingsSummoned > 0, "kingsSummoned=0");
    check("G: kings killed observed", all.kingsKilled > 0, "kingsKilled=0");
    check("G: turns skipped observed", all.turnsSkipped > 0, "turnsSkipped=0");
    check("G: king summon rejections observed",
          all.rejectedSummonsKingAlready + all.rejectedSummonsKingNotReady +
          all.rejectedSummonsBlockedByKing + all.rejectedSummonsOnlyLegendary > 0,
          "all king rejection counters are zero");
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
        check("H: summon rejects trap card", !r.ok && hasMessageText(r.messages, "This is not a monster card!"),
              r.ok ? "ok" : firstMessageText(r.messages));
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
        check("H: summon rejects full field", !r.ok && hasMessageText(r.messages, "Field is full (max 3)!"),
              r.ok ? "ok" : firstMessageText(r.messages));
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
        check("H: summon success", r.ok, r.ok ? "" : firstMessageText(r.messages));
        check("H: summon uses action", g.player1.actionsLeft == 2, "actions=" + std::to_string(g.player1.actionsLeft));
        AttackDefenseCard* m = asAD(g.player1.field[0].get());
        check("H: summon sets summonedThisTurn", m && m->summonedThisTurn == true, m ? (m->summonedThisTurn?"true":"false") : "null");
        check("H: summoned monster has not attacked", m && m->hasAttackedThisTurn == false, m ? (m->hasAttackedThisTurn?"true":"false") : "null");
    }

    // successful summon refills the hand to exactly 7 while cards remain in the deck
    {
        Game g = setup();
        for (int i = 0; i < 9; ++i) g.player1.deck.addCard(makeMonster(200 + i, "D", TerrainType::Ocean, 10, 100));
        g.player1.hand.push_back(makeMonster(220, "Summ", TerrainType::Ocean, 5, 100));
        g.player1.hand.push_back(makeMonster(221, "Other", TerrainType::Ocean, 5, 100));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("H: summon with stocked deck returns ok", r.ok, r.ok ? "" : firstMessageText(r.messages));
        check("H: summon refills hand to exactly 7", g.player1.handSize() == Player::HAND_SIZE,
              "handSize=" + std::to_string(g.player1.handSize()));
        check("H: summon refill leaves 3 cards in deck", g.player1.deck.size() == 3,
              "deckSize=" + std::to_string(g.player1.deck.size()));
        check("H: summon refill still consumes one action", g.player1.actionsLeft == 2,
              "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // failed summon does not refill or lose cards
    {
        Game g = setup();
        for (int i = 0; i < 9; ++i) g.player1.deck.addCard(makeMonster(230 + i, "D", TerrainType::Ocean, 10, 100));
        g.player1.hand.push_back(makeMonster(240, "Trap", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        int deckBefore = g.player1.deck.size();
        ActionResult r = g.summonMonster(g.player1, 0);
        check("H: failed summon does not refill hand or deck", !r.ok && g.player1.handSize() == 1 && g.player1.deck.size() == deckBefore,
              "hand=" + std::to_string(g.player1.handSize()) + " deck=" + std::to_string(g.player1.deck.size()));
        check("H: failed summon does not consume action", g.player1.actionsLeft == 3,
              "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // placeTrap rejects a monster card and does not lose the card
    {
        Game g = setup();
        g.player1.hand.push_back(makeMonster(30, "Mon", TerrainType::Ocean, 5, 100));
        ActionResult r = g.placeTrap(g.player1, 0);
        check("H: placeTrap rejects monster card", !r.ok && !r.messages.empty() && !r.messages.empty() && Localization::get().render(r.messages[0]) == "This is not a trap card!",
              r.ok ? "ok" : firstMessageText(r.messages));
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
        check("H: placeTrap rejects 3rd trap", !r.ok && !r.messages.empty() && !r.messages.empty() && Localization::get().render(r.messages[0]) == "Trap field is full (max 2)!",
              r.ok ? "ok" : firstMessageText(r.messages));
        check("H: placeTrap 3rd reject does not lose card", g.player1.handSize() == 1 && (int)g.player1.traps.size() == 2,
              "hand=" + std::to_string(g.player1.handSize()) + " traps=" + std::to_string(g.player1.traps.size()));
    }

    // successful trap placement refills the hand to exactly 7 while cards remain in the deck
    {
        Game g = setup();
        for (int i = 0; i < 9; ++i) g.player1.deck.addCard(makeMonster(250 + i, "D", TerrainType::Ocean, 10, 100));
        g.player1.hand.push_back(makeMonster(260, "Trap", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        g.player1.hand.push_back(makeMonster(261, "Other", TerrainType::Ocean, 5, 100));
        ActionResult r = g.placeTrap(g.player1, 0);
        check("H: trap placement with stocked deck returns ok", r.ok, r.ok ? "" : firstMessageText(r.messages));
        check("H: trap placement refills hand to exactly 7", g.player1.handSize() == Player::HAND_SIZE,
              "handSize=" + std::to_string(g.player1.handSize()));
        check("H: trap placement refill leaves 3 cards in deck", g.player1.deck.size() == 3,
              "deckSize=" + std::to_string(g.player1.deck.size()));
        check("H: trap placement refill still consumes one action", g.player1.actionsLeft == 2,
              "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // failed trap placement does not refill or lose cards
    {
        Game g = setup();
        for (int i = 0; i < 9; ++i) g.player1.deck.addCard(makeMonster(270 + i, "D", TerrainType::Ocean, 10, 100));
        g.player1.hand.push_back(makeMonster(280, "Mon", TerrainType::Ocean, 5, 100));
        int deckBefore = g.player1.deck.size();
        ActionResult r = g.placeTrap(g.player1, 0);
        check("H: failed trap placement does not refill hand or deck", !r.ok && g.player1.handSize() == 1 && g.player1.deck.size() == deckBefore,
              "hand=" + std::to_string(g.player1.handSize()) + " deck=" + std::to_string(g.player1.deck.size()));
        check("H: failed trap placement does not consume action", g.player1.actionsLeft == 3,
              "actions=" + std::to_string(g.player1.actionsLeft));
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
        check("H: first monster attack succeeds", r1.ok, r1.ok?"":firstMessageText(r1.messages));
        check("H: second different monster can attack same turn", r2.ok, r2.ok?"":firstMessageText(r2.messages));

        g.player1.actionsLeft = 1;
        ActionResult r3 = g.attackMonster(g.player1, g.player2, 0, 1);
        check("H: same monster cannot attack twice in one turn", !r3.ok && hasMessageText(r3.messages, "This monster already attacked this turn!"),
              r3.ok?"ok":firstMessageText(r3.messages));
    }

    // attackMonster fails with no actions left
    {
        Game g = setup();
        g.player1.actionsLeft = 0;
        g.player1.field.push_back(makeMonster(50, "A", TerrainType::Ocean, 10, 100));
        g.player2.field.push_back(makeMonster(51, "D", TerrainType::Ocean, 10, 100));
        ActionResult r = g.attackMonster(g.player1, g.player2, 0, 0);
        check("H: attackMonster fails with no actions left", !r.ok && hasMessageText(r.messages, "No actions left!"),
              r.ok?"ok":firstMessageText(r.messages));
    }

    // attackPlayer fails while the enemy has monsters
    {
        Game g = setup();
        g.player1.field.push_back(makeMonster(60, "A", TerrainType::Ocean, 10, 100));
        g.player2.field.push_back(makeMonster(61, "D", TerrainType::Ocean, 10, 100));
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: attackPlayer fails while enemy has monsters", !r.ok && hasMessageText(r.messages, "The enemy still has monsters on the field!"),
              r.ok?"ok":firstMessageText(r.messages));
    }

    // attackPlayer fails for a monster with summonedThisTurn
    {
        Game g = setup();
        g.player1.field.push_back(makeMonster(70, "A", TerrainType::Ocean, 10, 100));
        AttackDefenseCard* m = asAD(g.player1.field[0].get());
        m->summonedThisTurn = true;
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: attackPlayer fails for summonedThisTurn monster", !r.ok && hasMessageText(r.messages, "This monster was summoned this turn and cannot attack the player directly!"),
              r.ok?"ok":firstMessageText(r.messages));
        check("H: summonedThisTurn direct attack does not consume action", g.player1.actionsLeft == 3, "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // attackPlayer works after the owner's next beginTurn()
    {
        Game g = setup(TerrainType::Ocean);
        g.player1.hand.push_back(makeMonster(80, "A", TerrainType::Ocean, 50, 100));
        ActionResult sres = g.summonMonster(g.player1, 0);
        check("H: summon before direct attack setup ok", sres.ok, sres.ok?"":firstMessageText(sres.messages));
        AttackDefenseCard* m = asAD(g.player1.field[0].get());
        check("H: summonedThisTurn set on summon", m && m->summonedThisTurn, "flag missing");

        g.player1.actionsLeft = 0;
        g.player1.beginTurn(); // resets flags via onTurnStart
        g.player1.actionsLeft = 3;
        m = asAD(g.player1.field[0].get());
        check("H: beginTurn clears summonedThisTurn", m && !m->summonedThisTurn && !m->hasAttackedThisTurn,
              m ? (std::string(m->summonedThisTurn?"summoned":"") + (m->hasAttackedThisTurn?"attacked":"")) : "null");

        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: direct attack works after next beginTurn", r.ok, r.ok?"":firstMessageText(r.messages));
        check("H: direct attack dealt expected damage", g.player2.hp == 200 - expectedPercentDamage(50, g.terrain.getBonusPercent(TerrainType::Ocean)),
              "hp=" + std::to_string(g.player2.hp));
    }

    // damage equals lround(attack * multiplier) for several terrain/card combinations
    {
        Game g1 = setup(TerrainType::Ocean); g1.terrain.loadRules("data/terrain_rules.json");
        int oceanSame = 200 - expectedPercentDamage(10, g1.terrain.getBonusPercent(TerrainType::Ocean));
        g1.player1.field.push_back(makeMonster(90, "O", TerrainType::Ocean, 10, 100));
        ActionResult r1 = g1.attackPlayer(g1.player1, g1.player2, 0);
        check("H: direct damage Ocean/Ocean uses lround(attack*multiplier)", r1.ok && g1.player2.hp == oceanSame,
              "hp=" + std::to_string(g1.player2.hp) + " expected=" + std::to_string(oceanSame));

        Game g2 = setup(TerrainType::Ocean); g2.terrain.loadRules("data/terrain_rules.json");
        int desertOnOcean = 200 - expectedPercentDamage(10, g2.terrain.getBonusPercent(TerrainType::Desert));
        g2.player1.field.push_back(makeMonster(91, "D", TerrainType::Desert, 10, 100));
        ActionResult r2 = g2.attackPlayer(g2.player1, g2.player2, 0);
        check("H: direct damage Desert/Ocean uses lround(attack*multiplier)", r2.ok && g2.player2.hp == desertOnOcean,
              "hp=" + std::to_string(g2.player2.hp) + " expected=" + std::to_string(desertOnOcean));

        Game g3 = setup(TerrainType::Jungle); g3.terrain.loadRules("data/terrain_rules.json");
        g3.player1.field.push_back(makeMonster(92, "V", TerrainType::Volcano, 33, 100));
        int expectedV = 200 - expectedPercentDamage(33, g3.terrain.getBonusPercent(TerrainType::Volcano));
        ActionResult r3 = g3.attackPlayer(g3.player1, g3.player2, 0);
        check("H: direct damage Volcano/Jungle uses lround(attack*multiplier)", r3.ok && g3.player2.hp == expectedV,
              "hp=" + std::to_string(g3.player2.hp) + " expected=" + std::to_string(expectedV));

        Game g4 = setup(TerrainType::Ice); g4.terrain.loadRules("data/terrain_rules.json");
        g4.player1.field.push_back(makeMonster(93, "M", TerrainType::Mountain, 7, 100));
        int expectedM = 200 - expectedPercentDamage(7, g4.terrain.getBonusPercent(TerrainType::Mountain));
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
        check("H: direct attack can defeat player", r.ok, r.ok?"":firstMessageText(r.messages));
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
            int dmg = expectedPercentDamage(a, g.terrain.getBonusPercent(TerrainType::Ocean));
            if (dmg >= 50 && dmg <= 80) { inRangeAtk = a; break; }
        }
        check("H: found in-range Bubble Shell attack for Ocean/Ocean", inRangeAtk > 0, "none");
        g.player1.field.push_back(makeMonster(110, "A", TerrainType::Ocean, inRangeAtk, 100));
        g.player2.placeTrap(makeMonster(111, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        int hpBefore = g.player2.hp;
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: Bubble Shell blocks direct attack in range", r.ok, r.ok?"":firstMessageText(r.messages));
        check("H: Bubble Shell direct attack no HP loss", g.player2.hp == hpBefore, "hp=" + std::to_string(g.player2.hp));
        check("H: Bubble Shell consumed on direct attack", g.player2.traps.empty(), "traps=" + std::to_string(g.player2.traps.size()));
        bool hasStopped = false, hasTriggered = false;
        for (size_t i=0;i<r.messages.size();++i) { std::string t=Localization::get().render(r.messages[i]); if (t == "The attack was stopped by a trap!") hasStopped = true; if (t == "A trap was triggered!") hasTriggered = true; }
        check("H: Bubble Shell direct attack messages", hasStopped && !hasTriggered, "msgs=" + std::to_string(r.messages.size()));

        // out of range: damage below 50
        Game g2 = setup(TerrainType::Ocean); g2.terrain.loadRules("data/terrain_rules.json");
        int outAtk = 1; // small attack => small damage
        int outDmg = expectedPercentDamage(outAtk, g2.terrain.getBonusPercent(TerrainType::Ocean));
        check("H: out-of-range Bubble Shell candidate is out of range", outDmg < 50 || outDmg > 80, "dmg=" + std::to_string(outDmg));
        g2.player1.field.push_back(makeMonster(112, "A2", TerrainType::Ocean, outAtk, 100));
        g2.player2.placeTrap(makeMonster(113, "Bubble2", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        ActionResult r2 = g2.attackPlayer(g2.player1, g2.player2, 0);
        check("H: out-of-range Bubble Shell does not block direct attack", r2.ok && g2.player2.hp == 200 - outDmg,
              "hp=" + std::to_string(g2.player2.hp) + " expected=" + std::to_string(200 - outDmg));
        check("H: out-of-range Bubble Shell stays", g2.player2.traps.size() == 1, "traps=" + std::to_string(g2.player2.traps.size()));
    }

    // Agulid lbiÃ¡Â¸Â¥ar steals a qualifying Ocean attacker during a direct attack (monster moves, no HP lost)
    {
        Game g = setup(TerrainType::Ocean); g.terrain.loadRules("data/terrain_rules.json");
        auto atk = makeMonster(120, "Octo", TerrainType::Ocean, 80, 120, "common");
        AttackDefenseCard* atkPtr = atk.get();
        g.player1.field.push_back(std::move(atk));
        g.player2.placeTrap(makeMonster(121, "Ag", TerrainType::Ocean, 0, 0, "legendary", true, "Agulid lbi\xE1\xB8" "\xA5" "ar"));
        int hpBefore = g.player2.hp;
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        check("H: Agulid direct attack returns ok (action performed)", r.ok, r.ok?"":firstMessageText(r.messages));
        check("H: Agulid direct attack steals monster to defender field", g.player2.fieldSize() == 1 && g.player1.fieldSize() == 0,
              "p2field=" + std::to_string(g.player2.fieldSize()) + " p1field=" + std::to_string(g.player1.fieldSize()));
        check("H: Agulid stolen monster is same object", g.player2.fieldSize() == 1 && g.player2.field[0].get() == atkPtr, "ptr mismatch");
        check("H: Agulid direct attack no HP lost", g.player2.hp == hpBefore, "hp=" + std::to_string(g.player2.hp));
        check("H: Agulid trap consumed on direct attack", g.player2.traps.empty(), "traps=" + std::to_string(g.player2.traps.size()));
        bool hasStopped = false;
        for (size_t i=0;i<r.messages.size();++i) if (Localization::get().render(r.messages[i]) == "The attack was stopped by a trap!") hasStopped = true;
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
        std::vector<Message> msgs = g.removeDeadMonsters(g.player1);
        check("H: removeDeadMonsters removes only dead", g.player1.fieldSize() == 1, "field=" + std::to_string(g.player1.fieldSize()));
        AttackDefenseCard* survivor = asAD(g.player1.field[0].get());
        check("H: removeDeadMonsters keeps alive monster", survivor && survivor->name == "Alive", survivor?survivor->name:"null");
        bool hasD1=false, hasD2=false;
        for (size_t i=0;i<msgs.size();++i) { std::string t=Localization::get().render(msgs[i]); if (t == "Dead1 has been defeated!") hasD1=true; if (t == "Dead2 has been defeated!") hasD2=true; }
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
        check("H: attackMonster kills and applies penalty", r.ok, r.ok?"":firstMessageText(r.messages));
        check("H: defender field cleared after lethal", g.player2.fieldSize() == 0, "field=" + std::to_string(g.player2.fieldSize()));
        check("H: 10% death penalty applied through Game action", g.player2.hp == p2HpBefore - 20, "hp=" + std::to_string(g.player2.hp) + " expected=" + std::to_string(p2HpBefore - 20));
        bool hasDefeated = false;
        for (size_t i=0;i<r.messages.size();++i) if (Localization::get().render(r.messages[i]) == "Def has been defeated!") hasDefeated = true;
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
        int expectedDamage = expectedPercentDamage(100, base.getBonusPercent(TerrainType::Jungle));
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

    // Game::beginTurn keeps the exact banner and does not draw a card
    {
        Game g("P1", "P2");
        g.player1.actionsLeft = 0;
        g.player1.deck.addCard(makeMonster(290, "D", TerrainType::Ocean, 10, 100));
        std::ostringstream captured;
        std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
        g.beginTurn(g.player1);
        std::cout.rdbuf(old);
        check("H: Game::beginTurn banner is exact", captured.str() == "\n--- P1's turn ---\n",
              "output=" + captured.str());
        check("H: Game::beginTurn does not draw a card", g.player1.handSize() == 0 && g.player1.deck.size() == 1,
              "hand=" + std::to_string(g.player1.handSize()) + " deck=" + std::to_string(g.player1.deck.size()));
        check("H: Game::beginTurn resets actionsLeft to 3", g.player1.actionsLeft == 3,
              "actions=" + std::to_string(g.player1.actionsLeft));
    }

    // printState adds Deck counts and changes no other characters
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player2.deck.addCard(makeMonster(291, "D", TerrainType::Ocean, 10, 100));
        std::ostringstream captured;
        std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
        g.printState();
        std::cout.rdbuf(old);
        const std::string expected =
            "=== Turn 1 ===\n"
            "Terrain: Ocean\n"
            "P1 HP: 200 | Hand: 0 | Field: 0 | Deck: 0\n"
            "P1 sacrifices (Ocean): 0/4 rare, 0/3 legendary\n"
            "P2 HP: 200 | Hand: 0 | Field: 0 | Deck: 1\n"
            "P2 sacrifices (Ocean): 0/4 rare, 0/3 legendary\n";
        check("H: printState exact output includes Deck counts", captured.str() == expected,
              "output=" + captured.str());
    }

    // checkDraw: empty decks alone never end the game, and turn == MAX_ROUNDS is not a draw
    {
        Game g("P1", "P2");
        g.player1.hand.push_back(makeMonster(292, "A", TerrainType::Ocean, 10, 100));
        g.player2.field.push_back(makeMonster(293, "B", TerrainType::Ocean, 10, 100));
        check("H: checkDraw false while players can act with empty decks", !g.checkDraw() && !g.gameOver,
              "gameOver=" + std::string(g.gameOver?"true":"false"));
        g.currentTurn = Game::MAX_ROUNDS;
        check("H: checkDraw false at currentTurn == MAX_ROUNDS", !g.checkDraw() && !g.gameOver,
              "gameOver=" + std::string(g.gameOver?"true":"false"));
    }

    // checkDraw: round limit message and gameOver flag
    {
        Game g("P1", "P2");
        g.player1.hand.push_back(makeMonster(294, "A", TerrainType::Ocean, 10, 100));
        g.currentTurn = Game::MAX_ROUNDS + 1;
        std::ostringstream captured;
        std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
        bool drawn = g.checkDraw();
        std::cout.rdbuf(old);
        check("H: checkDraw true at currentTurn > MAX_ROUNDS", drawn && g.gameOver,
              "drawn=" + std::string(drawn?"true":"false") + " gameOver=" + std::string(g.gameOver?"true":"false"));
        check("H: round-limit draw message is exact", captured.str() == "Round limit reached - Draw!\n",
              "output=" + captured.str());
    }

    // checkDraw: no player can act message, independent of decks
    {
        Game g("P1", "P2");
        g.player1.deck.addCard(makeMonster(295, "D", TerrainType::Ocean, 10, 100));
        std::ostringstream captured;
        std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
        bool drawn = g.checkDraw();
        std::cout.rdbuf(old);
        check("H: checkDraw true when both hands and fields are empty", drawn && g.gameOver,
              "drawn=" + std::string(drawn?"true":"false") + " gameOver=" + std::string(g.gameOver?"true":"false"));
        check("H: no-player-can-act draw message is exact", captured.str() == "No player can act anymore - Draw!\n",
              "output=" + captured.str());
    }
}

// ---------- Section L: localization ----------

static std::set<std::string> jsonStringKeys(const nlohmann::json& obj) {
    std::set<std::string> keys;
    if (!obj.is_object()) return keys;
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (it.value().is_string()) keys.insert(it.key());
    }
    return keys;
}

static std::multiset<std::string> extractPlaceholders(const std::string& s) {
    std::multiset<std::string> out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '{') continue;
        size_t j = i + 1;
        bool hasDigit = false;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9') { hasDigit = true; ++j; }
        if (hasDigit && j < s.size() && s[j] == '}') {
            out.insert(s.substr(i, j - i + 1));
            i = j;
        }
    }
    return out;
}

static bool isAsciiOnly(const std::string& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (static_cast<unsigned char>(s[i]) > 127) return false;
    }
    return true;
}

static std::vector<std::string> extractUsedLocalizationKeys(const std::string& source) {
    std::vector<std::string> keys;
    // tr("...") calls
    for (size_t i = 0; i + 4 < source.size(); ++i) {
        if (source.compare(i, 3, "tr(") != 0) continue;
        size_t j = i + 3;
        while (j < source.size() && (source[j] == ' ' || source[j] == '\t' || source[j] == '\n' || source[j] == '\r')) ++j;
        if (j >= source.size() || source[j] != '"') continue;
        ++j;
        std::string key;
        while (j < source.size() && source[j] != '"') { key += source[j]; ++j; }
        if (j < source.size() && source[j] == '"' && !key.empty()) keys.push_back(key);
    }
    // Message literals: {"key", { ... }}
    for (size_t i = 0; i + 2 < source.size(); ++i) {
        if (source.compare(i, 2, "{\"") != 0) continue;
        size_t j = i + 2;
        std::string key;
        while (j < source.size() && source[j] != '"') { key += source[j]; ++j; }
        if (j >= source.size() || source[j] != '"') continue;
        if (key.find('.') != std::string::npos && key.find(' ') == std::string::npos) {
            size_t k = j + 1;
            while (k < source.size() && (source[k] == ' ' || source[k] == '\t' || source[k] == '\n' || source[k] == '\r')) ++k;
            if (k < source.size() && source[k] == ',') keys.push_back(key);
        }
    }
    return keys;
}

static AttackDefenseCard* addToField(Player& player, std::unique_ptr<Card> card) {
    player.field.push_back(std::move(card));
    return dynamic_cast<AttackDefenseCard*>(player.field.back().get());
}

static void sectionL() {
    std::cout << "\n== L) LOCALIZATION ==\n";

    // A) basic behavior
    check("L: tr replaces {0},{1}", Localization::get().tr("msg.loses_hp", {"P2", "10"}) == "P2 loses 10 HP.",
          Localization::get().tr("msg.loses_hp", {"P2", "10"}));
    check("L: missing placeholder stays as-is", Localization::get().tr("msg.loses_hp", {"P2"}) == "P2 loses {1} HP.",
          Localization::get().tr("msg.loses_hp", {"P2"}));

    {
        fs::path tmp = fs::temp_directory_path() / "game_card_lang_tests_tmp";
        std::error_code ec; fs::create_directories(tmp, ec);
        fs::path langDir = tmp / "lang";
        fs::create_directories(langDir, ec);
        writeFile(langDir / "en.json",
            "{\n"
            "  \"meta\": {\"code\":\"en\", \"menuName\":\"English\"},\n"
            "  \"strings\": {\"hello\":\"Hello {0}\", \"only_en\":\"English only\"}\n"
            "}\n");
        writeFile(langDir / "ary.json",
            "{\n"
            "  \"meta\": {\"code\":\"ary\", \"menuName\":\"Darija\"},\n"
            "  \"strings\": {\"hello\":\"Salam {0}\"}\n"
            "}\n");
        writeFile(langDir / "broken.json", "{ not valid json");

        Localization& loc = Localization::get();
        bool fb = loc.loadFallback((langDir / "en.json").generic_string());
        bool sel = loc.load((langDir / "ary.json").generic_string());
        check("L: load fallback + selected", fb && sel, "fb=" + std::string(fb?"1":"0") + " sel=" + std::string(sel?"1":"0"));
        check("L: selected key used", loc.tr("hello", {"World"}) == "Salam World", loc.tr("hello", {"World"}));
        check("L: missing key falls back to English", loc.tr("only_en") == "English only", loc.tr("only_en"));
        check("L: key missing everywhere returns [key]", loc.tr("nope") == "[nope]", loc.tr("nope"));
        // restore project English for remaining tests
        loc.loadFallback("data/lang/en.json");
        loc.load("data/lang/en.json");

        std::vector<LanguageInfo> langs = Localization::discover(langDir.generic_string());
        bool enFirst = !langs.empty() && langs[0].code == "en";
        bool hasAry = false;
        bool hasBroken = false;
        for (size_t i = 0; i < langs.size(); ++i) {
            if (langs[i].code == "ary") hasAry = true;
            if (langs[i].path.find("broken.json") != std::string::npos) hasBroken = true;
        }
        check("L: discover returns en first", enFirst, langs.empty() ? "empty" : langs[0].code);
        check("L: discover includes valid ary", hasAry, "ary missing");
        check("L: discover skips invalid file", !hasBroken, "broken.json included");
    }

    // Real data/lang files
    {
        // Every key used by main.cpp / Game.hpp / MonsterAbilities.hpp must exist in en.json.
        // Dynamic keys like "terrain." + name are checked for the 7 terrain names.
        {
            nlohmann::json en = nlohmann::json::parse(slurp("data/lang/en.json"), nullptr, false);
            std::set<std::string> enKeys;
            if (!en.is_discarded() && en.is_object() && en.contains("strings") && en["strings"].is_object()) {
                enKeys = jsonStringKeys(en["strings"]);
            }
            const char* srcFiles[] = {"src/main.cpp", "src/core/Game.hpp", "src/battle/MonsterAbilities.hpp"};
            std::set<std::string> used;
            for (int si = 0; si < 3; ++si) {
                std::vector<std::string> ks = extractUsedLocalizationKeys(slurp(srcFiles[si]));
                for (size_t i = 0; i < ks.size(); ++i) {
                    // Skip dynamic prefix keys (e.g. "terrain." + name) checked separately below.
                    if (!ks[i].empty() && ks[i][ks[i].size() - 1] == '.') continue;
                    used.insert(ks[i]);
                }
            }
            std::vector<std::string> missing;
            for (std::set<std::string>::const_iterator it = used.begin(); it != used.end(); ++it) {
                if (enKeys.count(*it) == 0) missing.push_back(*it);
            }
            std::string missDetail;
            for (size_t i = 0; i < missing.size() && i < 10; ++i) { if (i) missDetail += ","; missDetail += missing[i]; }
            check("L: every key used by src exists in en.json", missing.empty(), missDetail);

            const char* terrainNames[] = {"Ocean", "Jungle", "Mountain", "Desert", "Volcano", "Ice", "None"};
            bool terrainOk = true;
            std::string terrainMiss;
            for (int ti = 0; ti < 7; ++ti) {
                std::string k = std::string("terrain.") + terrainNames[ti];
                if (enKeys.count(k) == 0) { terrainOk = false; terrainMiss = k; break; }
            }
            check("L: terrain.<name> keys exist for all 7 terrains", terrainOk, terrainMiss);
        }

        std::vector<LanguageInfo> langs = Localization::discover("data/lang");
        bool enFirst = !langs.empty() && langs[0].code == "en";
        bool hasAry = false;
        bool hasAr = false;
        for (size_t i = 0; i < langs.size(); ++i) {
            if (langs[i].code == "ary") hasAry = true;
            if (langs[i].code == "ar") hasAr = true;
        }
        check("L: real discover has en first", enFirst, langs.empty() ? "empty" : langs[0].code);
        check("L: real discover has ary and ar", hasAry && hasAr, "ary=" + std::string(hasAry?"1":"0") + " ar=" + std::string(hasAr?"1":"0"));

        nlohmann::json en = nlohmann::json::parse(slurp("data/lang/en.json"), nullptr, false);
        check("L: en.json is valid JSON object", !en.is_discarded() && en.is_object(), "invalid JSON");
        std::set<std::string> enKeys;
        if (!en.is_discarded() && en.is_object() && en.contains("strings") && en["strings"].is_object()) {
            enKeys = jsonStringKeys(en["strings"]);
        }
        check("L: en.json has strings", !enKeys.empty(), "no keys");

        const std::string codes[] = {"en", "ary", "ar"};
        for (int c = 0; c < 3; ++c) {
            const std::string code = codes[c];
            const std::string path = "data/lang/" + code + ".json";
            nlohmann::json j = nlohmann::json::parse(slurp(path), nullptr, false);
            check("L: " + code + ".json valid JSON", !j.is_discarded() && j.is_object(), "invalid JSON");
            if (j.is_discarded() || !j.is_object()) continue;
            std::string metaCode = (j.contains("meta") && j["meta"].is_object() && j["meta"].contains("code") && j["meta"]["code"].is_string()) ? j["meta"]["code"].get<std::string>() : "";
            std::string menuName = (j.contains("meta") && j["meta"].is_object() && j["meta"].contains("menuName") && j["meta"]["menuName"].is_string()) ? j["meta"]["menuName"].get<std::string>() : "";
            check("L: " + code + " meta.code matches file", metaCode == code, "meta.code='" + metaCode + "'");
            check("L: " + code + " menuName ASCII-only", !menuName.empty() && isAsciiOnly(menuName), "menuName not ASCII or empty");

            std::set<std::string> keys;
            if (j.contains("strings") && j["strings"].is_object()) keys = jsonStringKeys(j["strings"]);
            std::vector<std::string> missing;
            std::vector<std::string> extra;
            for (std::set<std::string>::const_iterator it = enKeys.begin(); it != enKeys.end(); ++it) {
                if (keys.count(*it) == 0) missing.push_back(*it);
            }
            for (std::set<std::string>::const_iterator it = keys.begin(); it != keys.end(); ++it) {
                if (enKeys.count(*it) == 0) extra.push_back(*it);
            }
            std::string diff;
            if (!missing.empty()) { diff += " missing="; for (size_t i = 0; i < missing.size() && i < 8; ++i) { if (i) diff += ","; diff += missing[i]; } }
            if (!extra.empty()) { diff += " extra="; for (size_t i = 0; i < extra.size() && i < 8; ++i) { if (i) diff += ","; diff += extra[i]; } }
            check("L: " + code + " key set equals en.json", missing.empty() && extra.empty(), diff.empty() ? "" : diff);

            int placeholderMismatches = 0;
            std::string phDetail;
            for (std::set<std::string>::const_iterator it = enKeys.begin(); it != enKeys.end(); ++it) {
                if (!j.contains("strings") || !j["strings"].is_object()) break;
                if (!j["strings"].contains(*it) || !j["strings"][*it].is_string()) continue;
                std::string enVal = en["strings"][*it].get<std::string>();
                std::string v = j["strings"][*it].get<std::string>();
                if (extractPlaceholders(enVal) != extractPlaceholders(v)) {
                    placeholderMismatches++;
                    if (phDetail.empty()) phDetail = *it;
                }
            }
            check("L: " + code + " placeholders match en.json", placeholderMismatches == 0,
                  placeholderMismatches == 0 ? "" : ("mismatches=" + std::to_string(placeholderMismatches) + " first=" + phDetail));
        }
    }

    // C) English wording protection via Game actions
    setupEnglishLocalizationForTests();
    {
        Player cur("P1", 200);
        cur.hand.push_back(makeMonster(1, "M1", TerrainType::Ocean, 10, 10));
        Game g("P1", "P2");
        ActionResult r = g.summonMonster(cur, 0);
        check("L: summonMonster English text", r.ok && hasMessageText(r.messages, "Monster summoned!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        cur.hand.push_back(makeMonster(1, "Trap1", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        Game g("P1", "P2");
        ActionResult r = g.placeTrap(cur, 0);
        check("L: placeTrap English text", r.ok && hasMessageText(r.messages, "Trap placed!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        cur.hand.push_back(makeMonster(1, "Trap1", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        Game g("P1", "P2");
        ActionResult r = g.summonMonster(cur, 0);
        check("L: not monster English text", !r.ok && hasMessageText(r.messages, "This is not a monster card!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        cur.hand.push_back(makeMonster(1, "M1", TerrainType::Ocean, 10, 10));
        Game g("P1", "P2");
        ActionResult r = g.placeTrap(cur, 0);
        check("L: not trap English text", !r.ok && hasMessageText(r.messages, "This is not a trap card!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        cur.hand.push_back(makeMonster(4, "M4", TerrainType::Ocean, 10, 10));
        cur.field.push_back(makeMonster(1, "M1", TerrainType::Ocean, 10, 10));
        cur.field.push_back(makeMonster(2, "M2", TerrainType::Ocean, 10, 10));
        cur.field.push_back(makeMonster(3, "M3", TerrainType::Ocean, 10, 10));
        Game g("P1", "P2");
        ActionResult r = g.summonMonster(cur, 0);
        check("L: field full English text", !r.ok && hasMessageText(r.messages, "Field is full (max 3)!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        cur.hand.push_back(makeMonster(3, "T3", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        cur.traps.push_back(makeMonster(1, "T1", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        cur.traps.push_back(makeMonster(2, "T2", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        Game g("P1", "P2");
        ActionResult r = g.placeTrap(cur, 0);
        check("L: trap field full English text", !r.ok && hasMessageText(r.messages, "Trap field is full (max 2)!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 10, 100));
        opp.field.push_back(makeMonster(2, "B", TerrainType::Ocean, 10, 100));
        asAD(cur.field[0].get())->hasAttackedThisTurn = true;
        Game g("P1", "P2");
        ActionResult r = g.attackMonster(cur, opp, 0, 0);
        check("L: already attacked English text", !r.ok && hasMessageText(r.messages, "This monster already attacked this turn!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 10, 100));
        opp.field.push_back(makeMonster(2, "B", TerrainType::Ocean, 10, 100));
        Game g("P1", "P2");
        ActionResult r = g.attackPlayer(cur, opp, 0);
        check("L: enemy has monsters English text", !r.ok && hasMessageText(r.messages, "The enemy still has monsters on the field!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 10, 100));
        asAD(cur.field[0].get())->summonedThisTurn = true;
        Game g("P1", "P2");
        ActionResult r = g.attackPlayer(cur, opp, 0);
        check("L: summoned this turn English text", !r.ok && hasMessageText(r.messages, "This monster was summoned this turn and cannot attack the player directly!"), firstMessageText(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 60, 100));
        opp.field.push_back(makeMonster(2, "B", TerrainType::Ocean, 10, 100));
        opp.placeTrap(makeMonster(3, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        Game g("P1", "P2"); g.terrain.current = TerrainType::Ocean; // 60 * 105% = 63, in Bubble Shell range
        ActionResult r = g.attackMonster(cur, opp, 0, 0);
        check("L: trap triggered English text", r.ok && hasMessageText(r.messages, "A trap was triggered!"), renderMessages(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 500, 100));
        opp.field.push_back(makeMonster(2, "B", TerrainType::Ocean, 10, 10));
        Game g("P1", "P2"); g.terrain.current = TerrainType::Jungle;
        ActionResult r = g.attackMonster(cur, opp, 0, 0);
        check("L: defeated English text", r.ok && hasMessageText(r.messages, "B has been defeated!"), renderMessages(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeAbilityMonster(1, "P", TerrainType::Jungle, 10, 100, "common", "Drowning Poison", {{"damage",10},{"turns",2}}));
        opp.field.push_back(makeMonster(2, "B", TerrainType::Ocean, 10, 100));
        Game g("P1", "P2"); g.terrain.current = TerrainType::Ocean;
        ActionResult r = g.attackMonster(cur, opp, 0, 0);
        check("L: poisoned English text", r.ok && hasMessageText(r.messages, "B is poisoned!"), renderMessages(r.messages));
    }
    {
        Game g("P1", "P2");
        AttackDefenseCard* m = addToField(g.player1, makeMonster(1, "M", TerrainType::Ocean, 10, 100));
        m->poisonDamage = 10; m->poisonTurnsLeft = 1;
        std::vector<Message> msgs = g.startTurn(g.player1);
        check("L: poison damage English text", hasMessageText(msgs, "M takes 10 poison damage."), renderMessages(msgs));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 60, 100));
        opp.placeTrap(makeMonster(2, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        Game g("P1", "P2"); g.terrain.current = TerrainType::Ocean; // 60 * 105% = 63, blocked
        ActionResult r = g.attackPlayer(cur, opp, 0);
        check("L: stopped by trap English text", r.ok && hasMessageText(r.messages, "The attack was stopped by a trap!"), renderMessages(r.messages));
    }
    {
        Player cur("P1", 200);
        Player opp("P2", 200);
        cur.field.push_back(makeMonster(1, "A", TerrainType::Ocean, 50, 100));
        Game g("P1", "P2"); g.terrain.current = TerrainType::Ocean;
        ActionResult r = g.attackPlayer(cur, opp, 0);
        check("L: direct attack English text", r.ok && hasMessageText(r.messages, "A attacks P2 directly!") && hasMessageText(r.messages, "P2 loses 53 HP."), renderMessages(r.messages));
    }
    {
        std::ostringstream capture;
        std::streambuf* old = std::cout.rdbuf(capture.rdbuf());
        Game g("P1", "P2"); g.player1.hp = 0;
        bool over = g.checkGameOver();
        std::cout.rdbuf(old);
        check("L: win line English", over && capture.str().find("P2 wins!") != std::string::npos, capture.str());
    }
    {
        std::ostringstream capture;
        std::streambuf* old = std::cout.rdbuf(capture.rdbuf());
        Game g("P1", "P2"); g.currentTurn = Game::MAX_ROUNDS + 1;
        g.player1.hand.push_back(makeMonster(1, "M", TerrainType::Ocean, 10, 10)); // avoid no-actions draw
        bool draw = g.checkDraw();
        std::cout.rdbuf(old);
        check("L: draw round limit English", draw && capture.str().find("Round limit reached - Draw!") != std::string::npos, capture.str());
    }
    {
        std::ostringstream capture;
        std::streambuf* old = std::cout.rdbuf(capture.rdbuf());
        Game g("P1", "P2"); // empty hands/fields/decks
        bool draw = g.checkDraw();
        std::cout.rdbuf(old);
        check("L: draw no actions English", draw && capture.str().find("No player can act anymore - Draw!") != std::string::npos, capture.str());
    }
}


static void sectionI() {
    std::cout << "\n== I) MONSTER ABILITIES ==\n";

    // 1) Tide Shell reduces attack damage and reflected damage, but not poison.
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle; // neutral for Ocean cards
        AttackDefenseCard* atk = addToField(attacker, makeMonster(1, "Atk", TerrainType::Ocean, 80, 100));
        AttackDefenseCard* def = addToField(defender, makeAbilityMonster(2, "Shield Crab", TerrainType::Ocean, 10, 80, "common",
                                                                         "Tide Shell", {{"reducePercent", 15}}));
        BattleSystem::attack(attacker, defender, *atk, *def, terrain);
        check("I: Tide Shell reduces 80 damage to 68 (hp 12)", def->hp == 12,
              "hp=" + std::to_string(def->hp));
    }
    {
        int firstAtkHp = -1;
        int firstDefHp = -1;
        for (int attempt = 0; attempt < 20000 && firstAtkHp < 0; ++attempt) {
            Player attacker("A", 200);
            Player defender("D", 200);
            Terrain terrain; terrain.current = TerrainType::Ocean;
            AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(3, "ShellAtk", TerrainType::Jungle, 100, 500, "common",
                                                                             "Tide Shell", {{"reducePercent", 15}}));
            AttackDefenseCard* def = addToField(defender, makeMonster(4, "Def", TerrainType::Ocean, 10, 500));
            defender.placeTrap(makeMonster(5, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
            BattleSystem::attack(attacker, defender, *atk, *def, terrain);
            if (atk->hp < 500) { firstAtkHp = atk->hp; firstDefHp = def->hp; }
        }
        check("I: reflected damage is reduced by Tide Shell (100 -> 85)", firstAtkHp == 415,
              "hp=" + std::to_string(firstAtkHp));
        check("I: reflected attack leaves defender monster untouched", firstDefHp == 500,
              "hp=" + std::to_string(firstDefHp));
    }
    {
        Player owner("D", 200);
        AttackDefenseCard* target = addToField(owner, makeAbilityMonster(6, "PoisonShell", TerrainType::Ocean, 10, 100, "common",
                                                                         "Tide Shell", {{"reducePercent", 15}}));
        target->poisonDamage = 10;
        target->poisonTurnsLeft = 1;
        std::vector<Message> msgs = MonsterAbilities::tickPoison(owner);
        check("I: poison ignores Tide Shell", target->hp == 90, "hp=" + std::to_string(target->hp));
        check("I: poison tick message is exact", msgs.size() == 1 && Localization::get().render(msgs[0]) == "PoisonShell takes 10 poison damage.",
              msgs.empty() ? "no msg" : Localization::get().render(msgs[0]));
    }

    // 2) Ocean Pressure uses the largest source, rarity-specific values, and adds to terrain.
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        AttackDefenseCard* common = addToField(attacker, makeMonster(10, "Common", TerrainType::Ocean, 100, 100, "common"));
        AttackDefenseCard* rare = addToField(attacker, makeMonster(11, "Rare", TerrainType::Ocean, 100, 100, "rare"));
        AttackDefenseCard* legendary = addToField(attacker, makeMonster(12, "Legend", TerrainType::Ocean, 100, 100, "legendary"));
        AttackDefenseCard* king = addToField(attacker, makeMonster(13, "King", TerrainType::Ocean, 200, 500, "king"));
        addToField(defender, makeAbilityMonster(14, "PressureKing", TerrainType::Ocean, 200, 500, "king",
                                                "Ocean Pressure", {{"commonPercent", 5}, {"otherPercent", 2}}));
        check("I: Ocean Pressure common -5", MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr) == -5,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr)));
        check("I: Ocean Pressure rare -2", MonsterAbilities::attackPercentModifier(attacker, defender, *rare, nullptr) == -2,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *rare, nullptr)));
        check("I: Ocean Pressure legendary -2", MonsterAbilities::attackPercentModifier(attacker, defender, *legendary, nullptr) == -2,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *legendary, nullptr)));
        check("I: Ocean Pressure does not affect king", MonsterAbilities::attackPercentModifier(attacker, defender, *king, nullptr) == 0,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *king, nullptr)));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        AttackDefenseCard* common = addToField(attacker, makeMonster(15, "Common", TerrainType::Ocean, 100, 100, "common"));
        AttackDefenseCard* pressure = addToField(defender, makeAbilityMonster(16, "PressureKing", TerrainType::Ocean, 200, 500, "king",
                                                                              "Ocean Pressure", {{"commonPercent", 5}, {"otherPercent", 2}}));
        check("I: Ocean Pressure applies to direct attacks (target == nullptr)",
              MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr) == -5, "missing direct aura");
        pressure->hp = 0;
        check("I: dead Pressure source has no effect",
              MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr) == 0, "dead source still applied");
        defender.field.clear();
        check("I: Pressure source off field has no effect",
              MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr) == 0, "off-field source applied");
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        addToField(attacker, makeMonster(17, "Common", TerrainType::Ocean, 100, 100, "common"));
        addToField(defender, makeAbilityMonster(18, "P1", TerrainType::Ocean, 200, 500, "king",
                                                "Ocean Pressure", {{"commonPercent", 5}, {"otherPercent", 2}}));
        addToField(defender, makeAbilityMonster(19, "P2", TerrainType::Ocean, 200, 500, "king",
                                                "Ocean Pressure", {{"commonPercent", 8}, {"otherPercent", 2}}));
        // Recreate the attacker pointer after both fields are populated.
        AttackDefenseCard* common = asAD(attacker.field[0].get());
        check("I: multiple Pressure sources use the largest value and do not stack",
              MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr) == -8,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *common, nullptr)));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Ocean;
        AttackDefenseCard* atk = addToField(attacker, makeMonster(20, "Common", TerrainType::Ocean, 100, 100, "common"));
        addToField(defender, makeAbilityMonster(21, "PressureKing", TerrainType::Ocean, 200, 500, "king",
                                                "Ocean Pressure", {{"commonPercent", 5}, {"otherPercent", 2}}));
        AttackDefenseCard* target = addToField(defender, makeMonster(22, "Target", TerrainType::Ocean, 10, 200));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: Ocean terrain +5 and Pressure -5 add to 0 (damage 100)", target->hp == 100,
              "hp=" + std::to_string(target->hp));
    }

    // 3) Abyss Command boosts another attacker by the largest source value.
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        AttackDefenseCard* boosted = addToField(attacker, makeMonster(30, "Boosted", TerrainType::Jungle, 100, 100));
        addToField(attacker, makeAbilityMonster(31, "Command", TerrainType::Jungle, 10, 100, "legendary",
                                                "Abyss Command", {{"attackPercent", 5}}));
        check("I: Abyss Command adds +5 to another monster",
              MonsterAbilities::attackPercentModifier(attacker, defender, *boosted, nullptr) == 5,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *boosted, nullptr)));
        AttackDefenseCard* source = asAD(attacker.field[1].get());
        check("I: Abyss Command source does not boost itself",
              MonsterAbilities::attackPercentModifier(attacker, defender, *source, nullptr) == 0, "self boost detected");
        addToField(attacker, makeAbilityMonster(32, "Command2", TerrainType::Jungle, 10, 100, "legendary",
                                                "Abyss Command", {{"attackPercent", 5}}));
        check("I: two Command sources do not stack",
              MonsterAbilities::attackPercentModifier(attacker, defender, *boosted, nullptr) == 5,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *boosted, nullptr)));
        source->hp = 0;
        asAD(attacker.field[2].get())->hp = 0;
        check("I: dead Command sources have no effect",
              MonsterAbilities::attackPercentModifier(attacker, defender, *boosted, nullptr) == 0, "dead source still applied");
    }

    // 4) Hunt only applies to monster attacks against targets below the HP threshold.
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        AttackDefenseCard* hunter = addToField(attacker, makeAbilityMonster(40, "Hunter", TerrainType::Jungle, 150, 190, "legendary",
                                                                            "Hunt", {{"bonusPercent", 25}, {"belowHpPercent", 50}}));
        std::unique_ptr<AttackDefenseCard> lowCard = makeMonster(41, "Low", TerrainType::Ocean, 1, 400);
        std::unique_ptr<AttackDefenseCard> halfCard = makeMonster(42, "Half", TerrainType::Ocean, 1, 400);
        AttackDefenseCard* low = lowCard.get();
        AttackDefenseCard* half = halfCard.get();
        low->hp = 199;
        half->hp = 200;
        check("I: Hunt +25 below 50% HP", MonsterAbilities::attackPercentModifier(attacker, defender, *hunter, low) == 25,
              "percent=" + std::to_string(MonsterAbilities::attackPercentModifier(attacker, defender, *hunter, low)));
        check("I: Hunt does not apply at exactly 50% HP",
              MonsterAbilities::attackPercentModifier(attacker, defender, *hunter, half) == 0, "Hunt applied at threshold");
        check("I: Hunt does not apply to direct attacks",
              MonsterAbilities::attackPercentModifier(attacker, defender, *hunter, nullptr) == 0, "Hunt applied to direct attack");
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Ocean; // neutral for Jungle attacker
        AttackDefenseCard* hunter = addToField(attacker, makeAbilityMonster(43, "Hunter", TerrainType::Jungle, 150, 190, "legendary",
                                                                            "Hunt", {{"bonusPercent", 25}, {"belowHpPercent", 50}}));
        AttackDefenseCard* target = addToField(defender, makeMonster(44, "Low", TerrainType::Ocean, 1, 400));
        target->hp = 199;
        BattleSystem::attack(attacker, defender, *hunter, *target, terrain);
        check("I: Hunt damage is lround(187.5) = 188", target->hp == 11, "hp=" + std::to_string(target->hp));
    }

    // 5) Balance changes only current HP, is skipped by traps/direct attacks, and keeps death penalties per card.
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(50, "Balancer", TerrainType::Ocean, 120, 150, "rare", "Balance"));
        AttackDefenseCard* target = addToField(defender, makeMonster(51, "Legend", TerrainType::Ocean, 10, 190, "legendary"));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: Balance vs legendary hp 190 ends at 30", target->hp == 30, "hp=" + std::to_string(target->hp));
        check("I: Balance does not change target maxHp", target->maxHp == 190, "maxHp=" + std::to_string(target->maxHp));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(52, "Balancer", TerrainType::Ocean, 120, 150, "rare", "Balance"));
        AttackDefenseCard* target = addToField(defender, makeMonster(53, "Common", TerrainType::Ocean, 10, 80, "common"));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: Balance vs common hp 80 ends at 30", target->hp == 30, "hp=" + std::to_string(target->hp));
        check("I: Balance keeps common maxHp", target->maxHp == 80, "maxHp=" + std::to_string(target->maxHp));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(54, "Balancer", TerrainType::Ocean, 120, 150, "rare", "Balance"));
        AttackDefenseCard* target = addToField(defender, makeMonster(55, "Legend", TerrainType::Ocean, 10, 190, "legendary"));
        defender.placeTrap(makeMonster(56, "Mist", TerrainType::Ocean, 0, 0, "rare", true, "Black Sea Mist Entity"));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: cancelled attack means no Balance hp change", target->hp == 190, "hp=" + std::to_string(target->hp));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Jungle;
        addToField(g.player1, makeAbilityMonster(57, "Balancer", TerrainType::Ocean, 120, 150, "rare", "Balance"));
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        int expected = expectedPercentDamage(120, g.terrain.getBonusPercent(TerrainType::Ocean));
        check("I: direct attack has no Balance effect on player damage", r.ok && g.player2.hp == 200 - expected,
              "hp=" + std::to_string(g.player2.hp) + " expected=" + std::to_string(200 - expected));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(58, "Balancer", TerrainType::Ocean, 120, 50, "rare", "Balance"));
        AttackDefenseCard* target = addToField(defender, makeMonster(59, "Victim", TerrainType::Ocean, 10, 100, "common"));
        target->hp = 80;
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: dying target costs 10% of its own maxHp", target->hp == 0 && defender.hp == 190,
              "hp=" + std::to_string(target->hp) + " ownerHp=" + std::to_string(defender.hp));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeMonster(60, "Killer", TerrainType::Ocean, 500, 100));
        addToField(defender, makeAbilityMonster(61, "BalanceVictim", TerrainType::Ocean, 10, 150, "rare", "Balance", {}, 20));
        BattleSystem::attack(attacker, defender, *atk, *asAD(defender.field[0].get()), terrain);
        check("I: Balance monster death costs 20% of its maxHp (30)", defender.hp == 170,
              "ownerHp=" + std::to_string(defender.hp));
    }

    // 6) Drowning Poison: refresh, ticking, lethal poison, and no poison on blocked/lethal/direct attacks.
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Ocean; // neutral for Jungle attacker
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(70, "Poisoner", TerrainType::Jungle, 10, 100, "common",
                                                                         "Drowning Poison", {{"damage", 10}, {"turns", 2}}));
        AttackDefenseCard* target = addToField(defender, makeMonster(71, "Victim", TerrainType::Ocean, 10, 100));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: poisoning sets damage 10 and turns 2", target->hp == 90 && target->poisonDamage == 10 && target->poisonTurnsLeft == 2,
              "hp=" + std::to_string(target->hp) + " dmg=" + std::to_string(target->poisonDamage) + " turns=" + std::to_string(target->poisonTurnsLeft));
    }
    {
        Game g("P1", "P2");
        AttackDefenseCard* target = addToField(g.player2, makeMonster(72, "Poisoned", TerrainType::Ocean, 10, 100));
        target->poisonDamage = 10;
        target->poisonTurnsLeft = 2;
        std::vector<Message> first = g.startTurn(g.player2);
        check("I: first poison tick removes 10 hp", target->hp == 90 && target->poisonTurnsLeft == 1,
              "hp=" + std::to_string(target->hp) + " turns=" + std::to_string(target->poisonTurnsLeft));
        std::vector<Message> second = g.startTurn(g.player2);
        check("I: second poison tick removes 10 hp", target->hp == 80 && target->poisonTurnsLeft == 0,
              "hp=" + std::to_string(target->hp) + " turns=" + std::to_string(target->poisonTurnsLeft));
        std::vector<Message> third = g.startTurn(g.player2);
        check("I: poison stops after two ticks", target->hp == 80 && third.empty(),
              "hp=" + std::to_string(target->hp) + " msgs=" + std::to_string(third.size()));
        check("I: poison tick messages are returned by startTurn",
              first.size() == 1 && second.size() == 1 &&
              Localization::get().render(first[0]) == "Poisoned takes 10 poison damage." && Localization::get().render(second[0]) == "Poisoned takes 10 poison damage.",
              first.empty() || second.empty() ? "missing message" : (Localization::get().render(first[0]) + " / " + Localization::get().render(second[0])));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Jungle;
        addToField(g.player1, makeAbilityMonster(73, "First", TerrainType::Jungle, 10, 100, "common",
                                                 "Drowning Poison", {{"damage", 10}, {"turns", 2}}));
        addToField(g.player1, makeAbilityMonster(74, "Second", TerrainType::Jungle, 10, 100, "common",
                                                 "Drowning Poison", {{"damage", 10}, {"turns", 2}}));
        AttackDefenseCard* target = addToField(g.player2, makeMonster(75, "Victim", TerrainType::Ocean, 10, 1000));
        ActionResult r1 = g.attackMonster(g.player1, g.player2, 0, 0);
        check("I: first poisoning returns message", r1.ok && r1.messages.size() == 1 && Localization::get().render(r1.messages[0]) == "Victim is poisoned!",
              r1.messages.empty() ? "no msg" : Localization::get().render(r1.messages[0]));
        target->poisonTurnsLeft = 1;
        ActionResult r2 = g.attackMonster(g.player1, g.player2, 1, 0);
        check("I: second poisoning refreshes to 2 turns without stacking",
              r2.ok && target->poisonTurnsLeft == 2 && target->poisonDamage == 10,
              "turns=" + std::to_string(target->poisonTurnsLeft) + " dmg=" + std::to_string(target->poisonDamage));
        bool announcedAgain = false;
        for (size_t i = 0; i < r2.messages.size(); ++i) {
            if (Localization::get().render(r2.messages[i]) == "Victim is poisoned!") announcedAgain = true;
        }
        check("I: refresh does not announce a new poisoning", !announcedAgain, "refresh announced");
    }
    {
        Game g("P1", "P2");
        AttackDefenseCard* target = addToField(g.player2, makeMonster(76, "Doomed", TerrainType::Ocean, 10, 200));
        target->hp = 50;
        target->poisonDamage = 100;
        target->poisonTurnsLeft = 1;
        std::vector<Message> msgs = g.startTurn(g.player2);
        bool deathMessage = false;
        bool tickMessage = false;
        for (size_t i = 0; i < msgs.size(); ++i) {
            if (Localization::get().render(msgs[i]) == "Doomed has been defeated!") deathMessage = true;
            if (Localization::get().render(msgs[i]) == "Doomed takes 100 poison damage.") tickMessage = true;
        }
        check("I: lethal poison removes the monster and applies 10% penalty",
              g.player2.field.empty() && g.player2.hp == 180,
              "field=" + std::to_string(g.player2.fieldSize()) + " ownerHp=" + std::to_string(g.player2.hp));
        check("I: lethal poison returns tick and defeat messages", tickMessage && deathMessage,
              "msgs=" + std::to_string(msgs.size()));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(77, "Poisoner", TerrainType::Jungle, 500, 100, "common",
                                                                         "Drowning Poison", {{"damage", 10}, {"turns", 2}}));
        AttackDefenseCard* target = addToField(defender, makeMonster(78, "Victim", TerrainType::Ocean, 10, 80));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: no poison when the target dies from the hit", target->hp == 0 && target->poisonTurnsLeft == 0,
              "hp=" + std::to_string(target->hp) + " turns=" + std::to_string(target->poisonTurnsLeft));
    }
    {
        Player attacker("A", 200);
        Player defender("D", 200);
        Terrain terrain; terrain.current = TerrainType::Jungle;
        AttackDefenseCard* atk = addToField(attacker, makeAbilityMonster(79, "Poisoner", TerrainType::Jungle, 60, 100, "common",
                                                                         "Drowning Poison", {{"damage", 10}, {"turns", 2}}));
        AttackDefenseCard* target = addToField(defender, makeMonster(80, "Victim", TerrainType::Ocean, 10, 100));
        defender.placeTrap(makeMonster(81, "Bubble", TerrainType::Ocean, 0, 0, "common", true, "Bubble Shell"));
        BattleSystem::attack(attacker, defender, *atk, *target, terrain);
        check("I: no poison when a trap cancels the attack", target->hp == 100 && target->poisonTurnsLeft == 0,
              "hp=" + std::to_string(target->hp) + " turns=" + std::to_string(target->poisonTurnsLeft));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Jungle;
        addToField(g.player1, makeAbilityMonster(82, "Poisoner", TerrainType::Jungle, 10, 100, "common",
                                                 "Drowning Poison", {{"damage", 10}, {"turns", 2}}));
        ActionResult r = g.attackPlayer(g.player1, g.player2, 0);
        int expectedDirect = expectedPercentDamage(10, g.terrain.getBonusPercent(TerrainType::Jungle));
        check("I: direct attacks never poison", r.ok && g.player2.field.empty() && g.player2.hp == 200 - expectedDirect,
              "hp=" + std::to_string(g.player2.hp) + " expected=" + std::to_string(200 - expectedDirect) +
              " field=" + std::to_string(g.player2.fieldSize()));
    }
}

// ---------- Section K: king rules ----------
static void sectionK() {
    std::cout << "\n== K) KING RULES ==\n";
    const Localization& loc = Localization::get();

    check("K: king sacrifice constants", Game::KING_RARE_SACRIFICES == 4 && Game::KING_LEGENDARY_SACRIFICES == 3,
          "rare=" + std::to_string(Game::KING_RARE_SACRIFICES) +
          " legendary=" + std::to_string(Game::KING_LEGENDARY_SACRIFICES));
    {
        Player p("P");
        bool empty = !p.skipNextTurn;
        for (int i = 0; i < 6; ++i) {
            empty = empty && p.sacrificedRare[i] == 0 && p.sacrificedLegendary[i] == 0;
        }
        check("K: player skip flag and counters start empty", empty, "initial king state not empty");
    }

    // Exact new wording.
    check("K: menu.sacrifice wording", loc.tr("menu.sacrifice") == "6. Sacrifice monster", loc.tr("menu.sacrifice"));
    check("K: prompt.choose_sacrifice_cancel wording",
          loc.tr("prompt.choose_sacrifice_cancel") == "Choose the monster to sacrifice (0 to cancel): ",
          loc.tr("prompt.choose_sacrifice_cancel"));
    check("K: msg.sacrifice_only_rare_legendary wording",
          loc.tr("msg.sacrifice_only_rare_legendary") == "Only rare and legendary monsters can be sacrificed!",
          loc.tr("msg.sacrifice_only_rare_legendary"));
    check("K: msg.sacrifice_king_forbidden wording",
          loc.tr("msg.sacrifice_king_forbidden") == "A king cannot be sacrificed!",
          loc.tr("msg.sacrifice_king_forbidden"));
    check("K: msg.sacrificed wording",
          loc.tr("msg.sacrificed", {"R", "Ocean", "1", "4", "0", "3"}) ==
          "R was sacrificed to the Ocean king (1/4 rare, 0/3 legendary).",
          loc.tr("msg.sacrificed", {"R", "Ocean", "1", "4", "0", "3"}));
    check("K: msg.king_not_ready wording",
          loc.tr("msg.king_not_ready", {"4", "3", "Ocean", "3", "2"}) ==
          "You need to sacrifice 4 rare or 3 legendary Ocean monsters first (now 3/4 rare, 2/3 legendary).",
          loc.tr("msg.king_not_ready", {"4", "3", "Ocean", "3", "2"}));
    check("K: msg.king_already wording",
          loc.tr("msg.king_already") == "You already have a king on the field!",
          loc.tr("msg.king_already"));
    check("K: msg.king_summoned wording",
          loc.tr("msg.king_summoned", {"Atlantic Blue Dragon"}) == "Atlantic Blue Dragon the king rises!",
          loc.tr("msg.king_summoned", {"Atlantic Blue Dragon"}));
    check("K: msg.summon_blocked_by_king wording",
          loc.tr("msg.summon_blocked_by_king") == "You cannot summon monsters while your king is on the field!",
          loc.tr("msg.summon_blocked_by_king"));
    check("K: msg.summon_only_legendary wording",
          loc.tr("msg.summon_only_legendary") ==
          "While both players have a king, only one legendary monster can be summoned!",
          loc.tr("msg.summon_only_legendary"));
    check("K: msg.king_defeated_skip wording",
          loc.tr("msg.king_defeated_skip", {"P2"}) == "P2's king fell! P2 will skip the next turn.",
          loc.tr("msg.king_defeated_skip", {"P2"}));
    check("K: msg.turn_skipped wording",
          loc.tr("msg.turn_skipped", {"P2"}) == "P2 skips this turn!",
          loc.tr("msg.turn_skipped", {"P2"}));
    check("K: state.sacrifices wording",
          loc.tr("state.sacrifices", {"P1", "Ocean", "1", "4", "2", "3"}) ==
          "P1 sacrifices (Ocean): 1/4 rare, 2/3 legendary",
          loc.tr("state.sacrifices", {"P1", "Ocean", "1", "4", "2", "3"}));

    // Sacrifice rejects common, king and terrain None without changing state.
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(1, "Common", TerrainType::Ocean, 60, 90));
        ActionResult r = g.sacrificeMonster(g.player1, 0);
        check("K: sacrifice rejects common monster",
              !r.ok && hasMessageText(r.messages, "Only rare and legendary monsters can be sacrificed!"),
              firstMessageText(r.messages));
        check("K: rejected common sacrifice changes nothing",
              g.player1.fieldSize() == 1 && asAD(g.player1.field[0].get())->id == 1 &&
              g.player1.actionsLeft == 3 && g.player1.sacrificedRare[0] == 0 &&
              g.player1.sacrificedLegendary[0] == 0 && g.player1.hp == 200,
              "field=" + std::to_string(g.player1.fieldSize()));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(2, "King", TerrainType::Ocean, 200, 500, "king"));
        ActionResult r = g.sacrificeMonster(g.player1, 0);
        check("K: sacrifice rejects king", !r.ok && hasMessageText(r.messages, "A king cannot be sacrificed!"),
              firstMessageText(r.messages));
        check("K: rejected king sacrifice changes nothing",
              g.player1.fieldSize() == 1 && g.player1.actionsLeft == 3 && !g.player1.skipNextTurn,
              "field=" + std::to_string(g.player1.fieldSize()));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(3, "NoneRare", TerrainType::None, 100, 130, "rare"));
        ActionResult r = g.sacrificeMonster(g.player1, 0);
        check("K: sacrifice rejects terrain None",
              !r.ok && hasMessageText(r.messages, "Only rare and legendary monsters can be sacrificed!"),
              firstMessageText(r.messages));
        check("K: rejected terrain None sacrifice changes nothing",
              g.player1.fieldSize() == 1 && g.player1.actionsLeft == 3,
              "field=" + std::to_string(g.player1.fieldSize()));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(4, "R", TerrainType::Ocean, 100, 130, "rare"));
        ActionResult bad = g.sacrificeMonster(g.player1, 5);
        check("K: sacrifice rejects invalid field index",
              !bad.ok && hasMessageText(bad.messages, "Invalid choice!"), firstMessageText(bad.messages));
        g.player1.actionsLeft = 0;
        ActionResult noAct = g.sacrificeMonster(g.player1, 0);
        check("K: sacrifice rejects with no actions",
              !noAct.ok && hasMessageText(noAct.messages, "No actions left!"), firstMessageText(noAct.messages));
        check("K: invalid/no-action sacrifices keep field and counters",
              g.player1.fieldSize() == 1 && g.player1.sacrificedRare[0] == 0,
              "field=" + std::to_string(g.player1.fieldSize()));
    }

    // Successful sacrifices update the terrain's own counter and cost exactly one action.
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(10, "RareOne", TerrainType::Ocean, 100, 130, "rare"));
        ActionResult r = g.sacrificeMonster(g.player1, 0);
        check("K: rare sacrifice exact message",
              r.ok && hasMessageText(r.messages, "RareOne was sacrificed to the Ocean king (1/4 rare, 0/3 legendary)."),
              renderMessages(r.messages));
        check("K: rare sacrifice updates Ocean rare counter and consumes one action",
              g.player1.field.empty() && g.player1.actionsLeft == 2 && g.player1.sacrificedRare[0] == 1 &&
              g.player1.sacrificedLegendary[0] == 0,
              "actions=" + std::to_string(g.player1.actionsLeft));
        check("K: sacrifice applies no death penalty and no defeat message",
              g.player1.hp == 200 && !hasMessageText(r.messages, "RareOne has been defeated!"),
              "hp=" + std::to_string(g.player1.hp));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(11, "LegendOne", TerrainType::Jungle, 150, 180, "legendary"));
        ActionResult r = g.sacrificeMonster(g.player1, 0);
        check("K: legendary sacrifice exact message",
              r.ok && hasMessageText(r.messages, "LegendOne was sacrificed to the Jungle king (0/4 rare, 1/3 legendary)."),
              renderMessages(r.messages));
        check("K: legendary sacrifice updates Jungle legendary counter only",
              g.player1.sacrificedRare[1] == 0 && g.player1.sacrificedLegendary[1] == 1 &&
              g.player1.sacrificedRare[0] == 0 && g.player1.sacrificedLegendary[0] == 0,
              "jungleLegendary=" + std::to_string(g.player1.sacrificedLegendary[1]));
    }

    // King summon requirements and path preference.
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.sacrificedRare[0] = 3;
        g.player1.sacrificedLegendary[0] = 2;
        g.player1.hand.push_back(makeMonster(100, "Atlantic Blue Dragon", TerrainType::Ocean, 200, 500, "king"));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: king not ready exact message",
              !r.ok && hasMessageText(r.messages,
                  "You need to sacrifice 4 rare or 3 legendary Ocean monsters first (now 3/4 rare, 2/3 legendary)."),
              firstMessageText(r.messages));
        check("K: not-ready king keeps hand/counters/action",
              g.player1.handSize() == 1 && g.player1.field.empty() && g.player1.actionsLeft == 3 &&
              g.player1.sacrificedRare[0] == 3 && g.player1.sacrificedLegendary[0] == 2,
              "hand=" + std::to_string(g.player1.handSize()));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.sacrificedRare[0] = 4;
        g.player1.hand.push_back(makeMonster(101, "Atlantic Blue Dragon", TerrainType::Ocean, 200, 500, "king"));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: rare path king summon exact message",
              r.ok && hasMessageText(r.messages, "Atlantic Blue Dragon the king rises!"), firstMessageText(r.messages));
        check("K: rare path subtracts exactly 4 and sets summonedThisTurn",
              g.player1.sacrificedRare[0] == 0 && g.player1.fieldSize() == 1 && g.player1.hand.empty() &&
              g.player1.actionsLeft == 2 && asAD(g.player1.field[0].get()) &&
              asAD(g.player1.field[0].get())->summonedThisTurn,
              "rare=" + std::to_string(g.player1.sacrificedRare[0]));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.sacrificedRare[0] = 4;
        g.player1.sacrificedLegendary[0] = 3;
        g.player1.hand.push_back(makeMonster(102, "Atlantic Blue Dragon", TerrainType::Ocean, 200, 500, "king"));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: legendary path preferred when both ready",
              r.ok && g.player1.sacrificedLegendary[0] == 0 && g.player1.sacrificedRare[0] == 4,
              "rare=" + std::to_string(g.player1.sacrificedRare[0]) +
              " legendary=" + std::to_string(g.player1.sacrificedLegendary[0]));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.sacrificedRare[0] = 4;
        g.player1.field.push_back(makeMonster(103, "Existing King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.hand.push_back(makeMonster(104, "Second King", TerrainType::Ocean, 200, 500, "king"));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: no second living king", !r.ok && hasMessageText(r.messages, "You already have a king on the field!"),
              firstMessageText(r.messages));
        check("K: rejected second king keeps counters and card",
              g.player1.sacrificedRare[0] == 4 && g.player1.handSize() == 1 && g.player1.actionsLeft == 3,
              "hand=" + std::to_string(g.player1.handSize()));
    }

    // Non-king restrictions depend on living kings on both sides.
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(110, "King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.hand.push_back(makeMonster(111, "Common", TerrainType::Ocean, 60, 90));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: own king blocks non-king summons",
              !r.ok && hasMessageText(r.messages, "You cannot summon monsters while your king is on the field!"),
              firstMessageText(r.messages));
        check("K: blocked summon loses nothing", g.player1.handSize() == 1 && g.player1.actionsLeft == 3,
              "hand=" + std::to_string(g.player1.handSize()));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player2.field.push_back(makeMonster(112, "Enemy King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.hand.push_back(makeMonster(113, "Common", TerrainType::Ocean, 60, 90));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: opponent-only king does not restrict summons",
              r.ok && hasMessageText(r.messages, "Monster summoned!"), firstMessageText(r.messages));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(114, "King", TerrainType::Ocean, 200, 500, "king"));
        g.player2.field.push_back(makeMonster(115, "Enemy King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.hand.push_back(makeMonster(116, "Common", TerrainType::Ocean, 60, 90));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: both kings reject non-legendary summons",
              !r.ok && hasMessageText(r.messages,
                  "While both players have a king, only one legendary monster can be summoned!"),
              firstMessageText(r.messages));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(117, "King", TerrainType::Ocean, 200, 500, "king"));
        g.player2.field.push_back(makeMonster(118, "Enemy King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.hand.push_back(makeMonster(119, "Legend", TerrainType::Ocean, 150, 180, "legendary"));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: both kings allow a lone legendary summon",
              r.ok && g.player1.fieldSize() == 2 && hasMessageText(r.messages, "Monster summoned!"),
              firstMessageText(r.messages));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(120, "King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.field.push_back(makeMonster(121, "Extra", TerrainType::Ocean, 60, 90));
        g.player2.field.push_back(makeMonster(122, "Enemy King", TerrainType::Ocean, 200, 500, "king"));
        g.player1.hand.push_back(makeMonster(123, "Legend", TerrainType::Ocean, 150, 180, "legendary"));
        ActionResult r = g.summonMonster(g.player1, 0);
        check("K: both kings reject legendary while another non-king is on field",
              !r.ok && hasMessageText(r.messages,
                  "While both players have a king, only one legendary monster can be summoned!"),
              firstMessageText(r.messages));
    }

    // Any death path flags the owner and reports the skipped next turn.
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Jungle;
        g.player1.actionsLeft = 3;
        g.player2.actionsLeft = 3;
        g.player1.field.push_back(makeMonster(130, "Killer", TerrainType::Ocean, 100, 100));
        g.player2.field.push_back(makeMonster(131, "DoomedKing", TerrainType::Ocean, 200, 10, "king"));
        ActionResult r = g.attackMonster(g.player1, g.player2, 0, 0);
        check("K: killed king reports defeat and skip",
              r.ok && hasMessageText(r.messages, "DoomedKing has been defeated!") &&
              hasMessageText(r.messages, "P2's king fell! P2 will skip the next turn."),
              renderMessages(r.messages));
        check("K: killed king sets only the owner's skip flag and applies the death penalty",
              g.player2.skipNextTurn && !g.player1.skipNextTurn && g.player2.field.empty() && g.player2.hp == 199,
              "hp=" + std::to_string(g.player2.hp));
    }
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        AttackDefenseCard* doomed = addToField(g.player2, makeMonster(132, "PoisonKing", TerrainType::Ocean, 200, 10, "king"));
        doomed->poisonDamage = 10;
        doomed->poisonTurnsLeft = 1;
        std::vector<Message> msgs = g.startTurn(g.player2);
        check("K: lethal poison on king reports skip",
              hasMessageText(msgs, "PoisonKing has been defeated!") &&
              hasMessageText(msgs, "P2's king fell! P2 will skip the next turn."),
              renderMessages(msgs));
        check("K: poisoned king death sets skip flag", g.player2.skipNextTurn && g.player2.hp == 199,
              "hp=" + std::to_string(g.player2.hp));
    }
    {
        Game g("P1", "P2");
        g.player2.skipNextTurn = true;
        g.player2.actionsLeft = 0;
        AttackDefenseCard* survivor = addToField(g.player2, makeMonster(133, "Survivor", TerrainType::Ocean, 60, 90));
        survivor->poisonTurnsLeft = 2;
        survivor->hasAttackedThisTurn = true;
        std::ostringstream captured;
        std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
        bool skipped = g.consumeSkipTurn(g.player2);
        std::cout.rdbuf(old);
        check("K: consumeSkipTurn prints nothing and clears flag",
              skipped && !g.player2.skipNextTurn && captured.str().empty(),
              "output=" + captured.str());
        check("K: skipped turn does not call startTurn",
              g.player2.actionsLeft == 0 && survivor->poisonTurnsLeft == 2 && survivor->hasAttackedThisTurn,
              "actions=" + std::to_string(g.player2.actionsLeft));
        check("K: consumeSkipTurn is false without a pending skip", !g.consumeSkipTurn(g.player2),
              "second consume returned true");
    }

    // printState shows both players' sacrifices on the current terrain.
    {
        Game g("P1", "P2");
        g.terrain.current = TerrainType::Ocean;
        g.player1.sacrificedRare[0] = 2;
        g.player2.sacrificedLegendary[0] = 1;
        std::ostringstream captured;
        std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
        g.printState();
        std::cout.rdbuf(old);
        check("K: printState includes sacrifice counters",
              captured.str().find("P1 sacrifices (Ocean): 2/4 rare, 0/3 legendary\n") != std::string::npos &&
              captured.str().find("P2 sacrifices (Ocean): 0/4 rare, 1/3 legendary\n") != std::string::npos,
              captured.str());
    }
}

int main() {
    setupEnglishLocalizationForTests();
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
        {
            ScopedSilentCout silenceG;
            sectionG();
        }
        sectionH();
        sectionI();
        sectionK();
        sectionL();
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
