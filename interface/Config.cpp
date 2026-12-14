#include "Config.h"

#include <fstream>
#include <iostream>

Config::Config() = default;

bool Config::load(const std::string& configFile) {
    std::ifstream file(configFile);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open config file: " << configFile << std::endl;
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }

        const auto equalsPos = line.find('=');
        if (equalsPos != std::string::npos) {
            std::string key = line.substr(0, equalsPos);
            std::string value = line.substr(equalsPos + 1);

            const auto strTrim = [](std::string& s) {
                const size_t first = s.find_first_not_of(" \t\n\r\f\v");
                if (first == std::string::npos) {
                    s.clear();
                    return;
                }
                const size_t last = s.find_last_not_of(" \t\n\r\f\v");
                s = s.substr(first, last - first + 1);
            };

            strTrim(key);
            strTrim(value);

            if (!key.empty()) {
                m_values[key] = value;
            }
        }
    }
    return true;
}

std::optional<std::string> Config::getString(const std::string& key) const {
    auto it = m_values.find(key);
    if (it != m_values.end()) {
        std::optional<std::string> result(it->second);
        return result;
    }
    return std::nullopt;
}

std::optional<int> Config::getInt(const std::string& key) const {
    auto valueStr = getString(key);
    if (!valueStr) {
        return std::nullopt;
    }
    try {
        int parsed = std::stoi(*valueStr);
        return parsed;
    } catch (const std::invalid_argument&) {
        std::cerr << "Warning: Invalid integer format for key '" << key << "': " << *valueStr << std::endl;
        return std::nullopt;
    } catch (const std::out_of_range&) {
        std::cerr << "Warning: Integer value out of range for key '" << key << "': " << *valueStr << std::endl;
        return std::nullopt;
    }
}
