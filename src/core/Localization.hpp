#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>
#include "../../include/nlohmann/json.hpp"

// A language-independent user-facing message.
struct Message {
    std::string key;
    std::vector<std::string> args;
};

struct LanguageInfo {
    std::string code;
    std::string menuName;
    std::string path;
};

class Localization {
public:
    static Localization& get() {
        static Localization instance;
        return instance;
    }

    // Loads one language file (strings of that language).
    bool load(const std::string& path) {
        std::unordered_map<std::string, std::string> strings;
        if (!loadStrings(path, strings)) return false;
        strings_ = strings;
        return true;
    }

    // Loads the English file used when a key is missing.
    bool loadFallback(const std::string& path) {
        std::unordered_map<std::string, std::string> strings;
        if (!loadStrings(path, strings)) return false;
        fallback_ = strings;
        return true;
    }

    std::string tr(const std::string& key, const std::vector<std::string>& args = {}) const {
        const std::string* value = findValue(strings_, key);
        if (!value) value = findValue(fallback_, key);
        if (!value) return "[" + key + "]";
        return replacePlaceholders(*value, args);
    }

    std::string render(const Message& m) const {
        return tr(m.key, m.args);
    }

    // Scans a directory for *.json language files.
    static std::vector<LanguageInfo> discover(const std::string& dir) {
        std::vector<LanguageInfo> languages;
        std::error_code ec;
        std::filesystem::path root(dir);
        if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) {
            return languages;
        }

        for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec) || ec) continue;
            if (entry.path().extension() != ".json") continue;

            std::ifstream file(entry.path(), std::ios::binary);
            if (!file.is_open()) {
                std::cerr << "Warning: cannot open language file " << entry.path().generic_string() << "\n";
                continue;
            }

            nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
            if (data.is_discarded() || !data.is_object()) {
                std::cerr << "Warning: invalid language file " << entry.path().generic_string() << "\n";
                continue;
            }
            if (!data.contains("meta") || !data["meta"].is_object()) {
                std::cerr << "Warning: invalid language file " << entry.path().generic_string() << " (missing meta)\n";
                continue;
            }
            const auto& meta = data["meta"];
            if (!meta.contains("code") || !meta["code"].is_string() ||
                !meta.contains("menuName") || !meta["menuName"].is_string()) {
                std::cerr << "Warning: invalid language file " << entry.path().generic_string() << " (missing meta.code/menuName)\n";
                continue;
            }

            LanguageInfo info;
            info.code = meta["code"].get<std::string>();
            info.menuName = meta["menuName"].get<std::string>();
            info.path = entry.path().generic_string();
            if (info.code.empty()) {
                std::cerr << "Warning: invalid language file " << entry.path().generic_string() << " (empty meta.code)\n";
                continue;
            }
            languages.push_back(info);
        }

        std::sort(languages.begin(), languages.end(), [](const LanguageInfo& a, const LanguageInfo& b) {
            if (a.code == "en" && b.code != "en") return true;
            if (b.code == "en" && a.code != "en") return false;
            return a.code < b.code;
        });
        return languages;
    }

private:
    Localization() = default;

    static const std::string* findValue(const std::unordered_map<std::string, std::string>& map,
                                        const std::string& key) {
        std::unordered_map<std::string, std::string>::const_iterator it = map.find(key);
        if (it == map.end()) return nullptr;
        return &it->second;
    }

    static std::string replacePlaceholders(const std::string& text, const std::vector<std::string>& args) {
        std::string out;
        out.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '{') {
                size_t j = i + 1;
                size_t index = 0;
                bool hasDigit = false;
                while (j < text.size() && text[j] >= '0' && text[j] <= '9') {
                    hasDigit = true;
                    index = index * 10 + static_cast<size_t>(text[j] - '0');
                    ++j;
                }
                if (hasDigit && j < text.size() && text[j] == '}') {
                    if (index < args.size()) {
                        out += args[index];
                    } else {
                        out += text.substr(i, j - i + 1);
                    }
                    i = j;
                    continue;
                }
            }
            out += text[i];
        }
        return out;
    }

    static bool loadStrings(const std::string& path, std::unordered_map<std::string, std::string>& out) {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Warning: cannot open language file " << path << "\n";
            return false;
        }

        nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
        if (data.is_discarded() || !data.is_object()) {
            std::cerr << "Warning: invalid language file " << path << "\n";
            return false;
        }
        if (!data.contains("strings") || !data["strings"].is_object()) {
            std::cerr << "Warning: invalid language file " << path << " (missing strings)\n";
            return false;
        }

        const auto& strings = data["strings"];
        for (auto it = strings.begin(); it != strings.end(); ++it) {
            if (!it.value().is_string()) {
                std::cerr << "Warning: invalid language file " << path << " (non-string value for '" << it.key() << "')\n";
                return false;
            }
            out[it.key()] = it.value().get<std::string>();
        }
        return true;
    }

    std::unordered_map<std::string, std::string> strings_;
    std::unordered_map<std::string, std::string> fallback_;
};
