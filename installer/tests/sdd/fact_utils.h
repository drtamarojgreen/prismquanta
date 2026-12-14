#pragma once

#include <map>
#include <string>
#include <vector>

namespace Sorrel {
namespace Sdd {
namespace Util {

struct Scenario {
    std::string name;
    std::string spec;
    std::string card;
    int timeout_sec = 20;
    int line = 0;
    std::map<std::string, std::string> given;
    std::map<std::string, std::string> expected;
};

struct ScenarioFile {
    std::string situation;
    std::vector<Scenario> scenarios;
    std::vector<std::string> errors;
};

class FactReader {
public:
    static std::map<std::string, std::string> readFacts(const std::string& filepath);
    static ScenarioFile readScenarios(const std::string& filepath);
};

} // namespace Util
} // namespace Sdd
} // namespace Sorrel
