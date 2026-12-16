#pragma once
#include <string>
#include <vector>
#include <memory>
#include <fstream>
#include <iostream>
#include <unordered_set>
#include <map>
#include "../../include/nlohmann/json.hpp"
#include "AttackDefenseCard.hpp"

class CardLoader {
public:
    // Reads a JSON file and returns a vector of cards
    static std::vector<std::unique_ptr<Card>> loadFromFile(const std::string& path) {
        std::vector<std::unique_ptr<Card>> cards;

        // Open the file
        std::ifstream file(path);
        if (!file.is_open()) {
            std::cerr << "Error: cannot open " << path << "\n";
            return cards;
        }

        // Parse the file content into a JSON object (no-throw parse)
        nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
        if (data.is_discarded()) {
            std::cerr << "Error: " << path << " is not valid JSON (check commas, quotes and brackets)\n";
            return cards;
        }
        if (!data.is_array()) {
            std::cerr << "Error: " << path << " must contain a JSON array of cards\n";
            return cards;
        }

        int skipped = 0;
        std::unordered_set<int> seenIds;

        // Loop through each card entry in the JSON array
        for (size_t i = 0; i < data.size(); i++) {
            const auto& entry = data[i];
            const int cardNumber = static_cast<int>(i) + 1; // 1-based for messages

            try {
                int         id             = entry.at("id");
                std::string name           = entry.at("name");
                std::string description    = entry.at("description");
                std::string terrainStr     = entry.at("terrain");
                int         attack         = entry.at("attack");
                int         hp             = entry.at("hp");
                bool        isTrap         = entry.at("isTrap");
                std::string specialAbility = entry.at("specialAbility");
                std::string rarity         = entry.at("rarity");

                const std::string label = name.empty() ? ("id " + std::to_string(id)) : name;

                // Validation
                if (name.empty()) {
                    std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: name is empty\n";
                    skipped++;
                    continue;
                }
                if (seenIds.count(id)) {
                    std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: duplicate id\n";
                    skipped++;
                    continue;
                }
                if (!isValidTerrainName(terrainStr)) {
                    std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: unknown terrain '" << terrainStr << "'\n";
                    skipped++;
                    continue;
                }
                if (attack < 0 || hp < 0) {
                    std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: attack/hp must not be negative\n";
                    skipped++;
                    continue;
                }
                if (!isTrap && hp <= 0) {
                    std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: a non-trap card must have hp > 0\n";
                    skipped++;
                    continue;
                }

                // Soft warning only (the card still loads)
                if (rarity != "common" && rarity != "rare" && rarity != "legendary" && rarity != "king") {
                    std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << name << ") has unknown rarity '" << rarity << "'\n";
                }

                // Optional ability parameters: a JSON object whose values must all be integers
                std::map<std::string,int> abilityParams;
                if (entry.contains("abilityParams")) {
                    const auto& paramsJson = entry.at("abilityParams");
                    if (!paramsJson.is_object()) {
                        std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: abilityParams must be an object\n";
                        skipped++;
                        continue;
                    }
                    bool abilityParamsValid = true;
                    for (auto it = paramsJson.begin(); it != paramsJson.end(); ++it) {
                        if (!it.value().is_number_integer()) {
                            std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label
                                      << ") skipped: abilityParams value for '" << it.key() << "' must be an integer\n";
                            skipped++;
                            abilityParamsValid = false;
                            break;
                        }
                        abilityParams[it.key()] = it.value().get<int>();
                    }
                    if (!abilityParamsValid) continue;
                }

                // Optional per-card death penalty percent (0-100, default 10)
                int deathPenaltyPercent = 10;
                if (entry.contains("deathPenaltyPercent")) {
                    const auto& percentJson = entry.at("deathPenaltyPercent");
                    if (!percentJson.is_number_integer()) {
                        std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: deathPenaltyPercent must be an integer\n";
                        skipped++;
                        continue;
                    }
                    deathPenaltyPercent = percentJson.get<int>();
                    if (deathPenaltyPercent < 0 || deathPenaltyPercent > 100) {
                        std::cerr << "Warning: " << path << " card #" << cardNumber << " (" << label << ") skipped: deathPenaltyPercent must be between 0 and 100\n";
                        skipped++;
                        continue;
                    }
                }

                // Convert terrain string to enum
                TerrainType terrain = terrainFromString(terrainStr);

                // Create the card and add it to the list
                cards.push_back(std::make_unique<AttackDefenseCard>(id, name, description, terrain, attack, hp, isTrap, specialAbility, rarity, abilityParams, deathPenaltyPercent));
                seenIds.insert(id);
            } catch (const nlohmann::json::exception& e) {
                std::cerr << "Warning: " << path << " card #" << cardNumber << " skipped: " << e.what() << "\n";
                skipped++;
                continue;
            }
        }

        std::cout << "Loaded " << cards.size() << " cards from " << path << " (" << skipped << " skipped)\n";
        return cards;
    }

private:
    // Checks that a terrain name is one of the supported values
    static bool isValidTerrainName(const std::string& s) {
        return s == "Ocean" || s == "Jungle" || s == "Mountain"
            || s == "Desert" || s == "Volcano" || s == "Ice" || s == "None";
    }
};
