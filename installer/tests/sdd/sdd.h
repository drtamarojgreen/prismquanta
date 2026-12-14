#pragma once

// Specification-by-data (Sorrel SDD) harness for PrismQuanta Installers.
// A card reads given facts, runs real installer code, and reports actual outcomes.
// Expected values live strictly in .facts files with Spec citations.

#include "fact_utils.h"

#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace Sorrel {
namespace Sdd {

class Context {
public:
    Context(const Util::Scenario& scenario,
            std::function<void(const std::string&)> reporter,
            std::string stdout_path,
            std::filesystem::path repo_root)
        : scenario_(scenario),
          reporter_(std::move(reporter)),
          stdout_path_(std::move(stdout_path)),
          repo_root_(std::move(repo_root)) {}

    std::string given(const std::string& key);

    void actual(const std::string& key, const std::string& value);
    void actual(const std::string& key, bool value) {
        actual(key, std::string(value ? "yes" : "no"));
    }
    void actual(const std::string& key, const char* value) {
        actual(key, std::string(value));
    }
    void actual(const std::string& key, long long value) {
        actual(key, std::to_string(value));
    }
    void actual(const std::string& key, int value) {
        actual(key, std::to_string(value));
    }
    void actual(const std::string& key, size_t value) {
        actual(key, std::to_string(value));
    }

    std::string newOutput();

    const std::filesystem::path& repoRoot() const {
        return repo_root_;
    }

    void finish();

private:
    void send(const std::string& line);

    const Util::Scenario& scenario_;
    std::function<void(const std::string&)> reporter_;
    std::string stdout_path_;
    std::filesystem::path repo_root_;
    size_t output_offset_ = 0;
    std::set<std::string> read_;
    std::set<std::string> reported_;
};

using Card = std::function<void(Context&)>;

struct CardRegistration {
    CardRegistration(const std::string& name, Card card);
};

std::vector<std::string> splitList(const std::string& text);
std::string joinList(const std::vector<std::string>& items);

} // namespace Sdd
} // namespace Sorrel

#define SDD_CARD(name)                                                                  \
    static void card_##name(Sorrel::Sdd::Context& ctx);                                 \
    static Sorrel::Sdd::CardRegistration registration_##name(#name, card_##name);       \
    static void card_##name(Sorrel::Sdd::Context& ctx)
