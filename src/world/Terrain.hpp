#pragma once
#include <string>
#include <array>
#include <random>
#include <fstream>
#include <iostream>
#include "TerrainType.hpp"
#include "../../include/nlohmann/json.hpp"

class Terrain {
public:
    TerrainType current;

    // Picks a random terrain and starts with the default relation table
    Terrain() {
        std::array<TerrainType, 6> all = {
            TerrainType::Ocean,
            TerrainType::Jungle,
            TerrainType::Mountain,
            TerrainType::Desert,
            TerrainType::Volcano,
            TerrainType::Ice
        };
        // std::rand without srand always gives the same terrain, so use a real random source
        std::random_device rd;
        std::mt19937 rng(rd());
        std::uniform_int_distribution<int> dist(0, 5);
        current = all[dist(rng)];

        setDefaultRules();
    }

    // Converts the current terrain to text for display
    std::string getName() const {
        switch (current) {
            case TerrainType::Ocean:    return "Ocean";
            case TerrainType::Jungle:   return "Jungle";
            case TerrainType::Mountain: return "Mountain";
            case TerrainType::Desert:   return "Desert";
            case TerrainType::Volcano:  return "Volcano";
            case TerrainType::Ice:      return "Ice";
            default:                    return "None";
        }
    }

    // Loads the relation table from a JSON file.
    // Returns false and keeps the previous rules if the file is missing or invalid.
    bool loadRules(const std::string& path) {
        std::ifstream file(path);
        if (!file.is_open()) {
            std::cerr << "Warning: cannot open " << path << ", using default terrain rules\n";
            return false;
        }
        try {
            nlohmann::json data = nlohmann::json::parse(file);
            if (!data.is_object()) {
                std::cerr << "Warning: " << path << " is not a JSON object, using previous terrain rules\n";
                return false;
            }

            // Build into a local table first, so a bad file never leaves a half-loaded state
            std::array<std::array<int, 6>, 6> table{};
            int same = data.value("same", 5);
            for (int i = 0; i < 6; i++) table[i][i] = same;

            if (data.contains("pairs") && data["pairs"].is_array()) {
                for (const auto& p : data["pairs"]) {
                    try {
                        if (!p.is_object()) continue;
                        int a = indexOf(terrainFromString(p.value("a", std::string())));
                        int b = indexOf(terrainFromString(p.value("b", std::string())));
                        if (a < 0 || b < 0 || a == b) {
                            std::cerr << "Warning: skipping an invalid terrain pair in " << path << "\n";
                            continue;
                        }
                        int bonus = p.value("bonus", 0);
                        table[a][b] = bonus; // symmetric: same bonus in both directions
                        table[b][a] = bonus;
                    } catch (const nlohmann::json::exception& e) {
                        std::cerr << "Warning: skipping an invalid terrain pair in " << path << ": " << e.what() << "\n";
                        continue;
                    }
                }
            }
            relations = table;
            return true;
        } catch (const nlohmann::json::exception& e) {
            std::cerr << "Warning: invalid terrain rules file (" << e.what() << "), using previous rules\n";
            return false;
        }
    }

    // Bonus in percent for a card of the given terrain on the current battlefield
    // (for example 5, 2, 0 or -5)
    int getBonusPercent(TerrainType cardTerrain) const {
        int c = indexOf(cardTerrain);
        int t = indexOf(current);
        if (c < 0 || t < 0) return 0; // TerrainType::None is neutral
        return relations[t][c];
    }

    // Multiplier applied to attack: 1.05 means +5%, 0.95 means -5%
    float getMultiplier(TerrainType cardTerrain) const {
        return 1.0f + static_cast<float>(getBonusPercent(cardTerrain)) / 100.0f;
    }

private:
    // relations[battlefield][cardTerrain] = bonus in percent
    std::array<std::array<int, 6>, 6> relations{};

    // Maps a real terrain to 0..5, and TerrainType::None to -1
    static int indexOf(TerrainType t) {
        int i = static_cast<int>(t);
        return (i >= 0 && i < 6) ? i : -1;
    }

    // Applies a symmetric pair to the relation table
    void setPair(TerrainType x, TerrainType y, int bonus) {
        relations[indexOf(x)][indexOf(y)] = bonus;
        relations[indexOf(y)][indexOf(x)] = bonus;
    }

    // Built-in copy of the table, used when terrain_rules.json is not loaded
    void setDefaultRules() {
        relations = {};
        for (int i = 0; i < 6; i++) relations[i][i] = 5;
        setPair(TerrainType::Ocean,    TerrainType::Ice,      2);
        setPair(TerrainType::Jungle,   TerrainType::Mountain, 2);
        setPair(TerrainType::Desert,   TerrainType::Volcano,  2);
        setPair(TerrainType::Ocean,    TerrainType::Volcano, -5);
        setPair(TerrainType::Jungle,   TerrainType::Desert,  -5);
        setPair(TerrainType::Mountain, TerrainType::Ice,     -5);
    }
};
