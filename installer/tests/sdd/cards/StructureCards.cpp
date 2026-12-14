#include "sdd.h"

#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace {

std::string readFileText(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in.is_open()) {
        return "";
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

SDD_CARD(installer_file_exists) {
    const std::string relPath = ctx.given("Path");
    const fs::path full = ctx.repoRoot() / relPath;
    std::error_code ec;
    const bool exists = fs::exists(full, ec);
    const bool isFile = fs::is_regular_file(full, ec);
    const bool nonEmpty = isFile && (fs::file_size(full, ec) > 0);
    ctx.actual("Exists", exists);
    ctx.actual("NonEmpty", nonEmpty);
}

SDD_CARD(installer_source_no_pattern) {
    const std::string relDir = ctx.given("Dir");
    const std::string pattern = ctx.given("Pattern");
    const fs::path targetDir = ctx.repoRoot() / relDir;
    const std::regex rx(pattern, std::regex::icase);

    int matches = 0;
    std::error_code ec;
    if (fs::is_directory(targetDir, ec)) {
        for (const auto& entry : fs::recursive_directory_iterator(targetDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            const std::string ext = entry.path().extension().string();
            if (ext != ".cpp" && ext != ".h" && ext != ".hpp") continue;
            const std::string content = readFileText(entry.path());
            if (std::regex_search(content, rx)) {
                ++matches;
            }
        }
    }
    ctx.actual("MatchCount", matches);
}

SDD_CARD(installer_headers_guarded) {
    const std::string relDir = ctx.given("Dir");
    const fs::path targetDir = ctx.repoRoot() / relDir;
    int headerCount = 0;
    int unguardedCount = 0;
    std::error_code ec;

    if (fs::is_directory(targetDir, ec)) {
        for (const auto& entry : fs::recursive_directory_iterator(targetDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            const std::string ext = entry.path().extension().string();
            if (ext != ".h" && ext != ".hpp") continue;
            ++headerCount;
            const std::string content = readFileText(entry.path());
            const bool guarded = (content.find("#pragma once") != std::string::npos) ||
                                 (content.find("#ifndef ") != std::string::npos);
            if (!guarded) {
                ++unguardedCount;
            }
        }
    }
    ctx.actual("HasHeaders", headerCount > 0);
    ctx.actual("UnguardedCount", unguardedCount);
}

SDD_CARD(installer_no_forbidden_binaries) {
    const std::string relDir = ctx.given("Dir");
    const auto exts = Sorrel::Sdd::splitList(ctx.given("ForbiddenExtensions"));
    const std::set<std::string> forbidden(exts.begin(), exts.end());
    const fs::path targetDir = ctx.repoRoot() / relDir;
    int found = 0;
    std::error_code ec;

    if (fs::is_directory(targetDir, ec)) {
        for (const auto& entry : fs::recursive_directory_iterator(targetDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (forbidden.count(entry.path().extension().string()) > 0) {
                ++found;
            }
        }
    }
    ctx.actual("ForbiddenCount", found);
}

SDD_CARD(installer_build_wires_both_platforms) {
    const std::string relPath = ctx.given("Path");
    const std::string content = readFileText(ctx.repoRoot() / relPath);
    const bool hasWin = content.find("PlatformWindows.cpp") != std::string::npos;
    const bool hasPosix = content.find("PlatformPosix.cpp") != std::string::npos;
    ctx.actual("WiresWindows", hasWin);
    ctx.actual("WiresPosix", hasPosix);
}
