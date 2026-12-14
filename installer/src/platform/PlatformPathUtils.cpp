#include "platform/Platform.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

namespace fs = std::filesystem;

namespace pq::platform {

namespace {

constexpr const char* kBlockStart = "# >>> PrismQuanta installer >>>";
constexpr const char* kBlockEnd = "# <<< PrismQuanta installer <<<";

std::string trimWhitespace(const std::string& s) {
    const std::string ws = " \t\r\n";
    size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

std::string expandHomeTokenForCompare(const std::string& raw) {
    std::string s = trimWhitespace(raw);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        s = s.substr(1, s.size() - 2);
    }
    const std::string home = homeDir();
    if (!home.empty()) {
        if (s == "~") {
            return home;
        }
        if (s.size() >= 2 && s[0] == '~' && (s[1] == '/' || s[1] == '\\')) {
            return home + s.substr(1);
        }
        if (s.rfind("$HOME", 0) == 0) {
            return home + s.substr(5);
        }
        if (s.rfind("${HOME}", 0) == 0) {
            return home + s.substr(7);
        }
        std::string lower = s;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (lower.rfind("%userprofile%", 0) == 0) {
            return home + s.substr(13);
        }
    }
    return s;
}

} // namespace

std::string defaultQuantaHome() {
    std::string h = homeDir();
    if (h.empty()) {
        return ".quanta";
    }
    return (fs::path(h) / ".quanta").string();
}

std::string defaultBinDir() {
    return (fs::path(defaultQuantaHome()) / "bin").string();
}

std::string expandPath(const std::string& input) {
    std::string s = trimWhitespace(input);
    if (s.empty()) return s;
    const std::string h = homeDir();
    if (!h.empty()) {
        if (s == "~") return h;
        if (s.size() >= 2 && s[0] == '~' && (s[1] == '/' || s[1] == '\\')) {
            return (fs::path(h) / s.substr(2)).string();
        }
        if (s.rfind("$HOME/", 0) == 0) {
            return (fs::path(h) / s.substr(6)).string();
        }
        if (s.rfind("${HOME}/", 0) == 0) {
            return (fs::path(h) / s.substr(8)).string();
        }
    }
    return s;
}

std::string findFirstExecutable(const std::vector<std::string>& names) {
    for (const auto& n : names) {
        std::string found = findExecutableInPath(n);
        if (!found.empty()) return found;
    }
    return "";
}

std::string normalizePathForCompare(const std::string& path, bool caseInsensitive) {
    std::string s = expandHomeTokenForCompare(path);
    std::replace(s.begin(), s.end(), '\\', '/');
    // Collapse duplicate slashes except leading UNC //
    std::string collapsed;
    collapsed.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '/' && i > 0 && s[i - 1] == '/' && !(i == 1)) {
            continue;
        }
        collapsed.push_back(s[i]);
    }
    // Strip trailing slashes (preserve root "/" or "C:/")
    while (collapsed.size() > 1 && collapsed.back() == '/') {
        if (collapsed.size() == 3 && collapsed[1] == ':') break;
        collapsed.pop_back();
    }
    if (caseInsensitive) {
        std::transform(collapsed.begin(), collapsed.end(), collapsed.begin(),
                       [](unsigned char c) {
                           return static_cast<char>(std::tolower(c));
                       });
    }
    return collapsed;
}

bool pathListContains(const std::string& pathEnv, const std::string& targetDir, char sep, bool caseInsensitive) {
    const std::string normTarget = normalizePathForCompare(targetDir, caseInsensitive);
    if (normTarget.empty()) return false;

    size_t start = 0;
    while (start <= pathEnv.size()) {
        size_t pos = pathEnv.find(sep, start);
        std::string entry = (pos == std::string::npos)
                                ? pathEnv.substr(start)
                                : pathEnv.substr(start, pos - start);
        if (!entry.empty()) {
            if (normalizePathForCompare(entry, caseInsensitive) == normTarget) {
                return true;
            }
        }
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return false;
}

std::string appendToPathList(const std::string& pathEnv,
                             const std::string& targetDir,
                             char sep,
                             bool caseInsensitive,
                             bool& alreadyPresent) {
    if (pathListContains(pathEnv, targetDir, sep, caseInsensitive)) {
        alreadyPresent = true;
        return pathEnv;
    }
    alreadyPresent = false;
    if (pathEnv.empty()) {
        return targetDir;
    }
    if (pathEnv.back() == sep) {
        return pathEnv + targetDir;
    }
    return pathEnv + sep + targetDir;
}

std::string removeFromPathList(const std::string& pathEnv,
                               const std::string& targetDir,
                               char sep,
                               bool caseInsensitive,
                               bool& changed) {
    changed = false;
    const std::string normTarget = normalizePathForCompare(targetDir, caseInsensitive);
    std::vector<std::string> kept;

    size_t start = 0;
    while (start <= pathEnv.size()) {
        size_t pos = pathEnv.find(sep, start);
        std::string entry = (pos == std::string::npos)
                                ? pathEnv.substr(start)
                                : pathEnv.substr(start, pos - start);
        if (!entry.empty()) {
            if (normalizePathForCompare(entry, caseInsensitive) == normTarget) {
                changed = true;
            } else {
                kept.push_back(entry);
            }
        }
        if (pos == std::string::npos) break;
        start = pos + 1;
    }

    std::string out;
    for (size_t i = 0; i < kept.size(); ++i) {
        if (i > 0) out.push_back(sep);
        out += kept[i];
    }
    return out;
}

std::string upsertPosixProfileBlock(const std::string& content, const std::string& binDir, bool& alreadyPresent) {
    alreadyPresent = false;

    const std::string normBin = normalizePathForCompare(binDir, false);
    const std::string normHome = normalizePathForCompare(homeDir(), false);
    std::string exportPathExpr = binDir;
    if (!normHome.empty() && normBin.rfind(normHome + "/", 0) == 0) {
        exportPathExpr = "$HOME" + normBin.substr(normHome.size());
    }

    // Check if already exported (either inside our block or manually by user)
    if (content.find(kBlockStart) != std::string::npos &&
        (content.find(exportPathExpr) != std::string::npos || content.find(binDir) != std::string::npos)) {
        alreadyPresent = true;
        return content;
    }
    {
        std::istringstream iss(content);
        std::string line;
        while (std::getline(iss, line)) {
            std::string trimmed = trimWhitespace(line);
            if (trimmed.empty() || trimmed[0] == '#') continue;
            if (trimmed.find("PATH") != std::string::npos &&
                (trimmed.find(exportPathExpr) != std::string::npos ||
                 trimmed.find(binDir) != std::string::npos ||
                 trimmed.find(normBin) != std::string::npos)) {
                alreadyPresent = true;
                return content;
            }
        }
    }

    // Remove any stale block pointing to a different directory first
    bool removedOld = false;
    std::string base = removePosixProfileBlock(content, removedOld);

    std::ostringstream block;
    if (!base.empty() && base.back() != '\n') {
        block << "\n";
    }
    if (!base.empty()) {
        block << "\n";
    }
    block << kBlockStart << "\n"
          << "case \":$PATH:\" in\n"
          << "  *:\"" << exportPathExpr << "\":*) ;;\n"
          << "  *) export PATH=\"" << exportPathExpr << ":$PATH\" ;;\n"
          << "esac\n"
          << kBlockEnd << "\n";
    return base + block.str();
}

std::string removePosixProfileBlock(const std::string& content, bool& changed) {
    changed = false;
    size_t start = content.find(kBlockStart);
    if (start == std::string::npos) {
        return content;
    }
    size_t end = content.find(kBlockEnd, start);
    if (end == std::string::npos) {
        return content;
    }
    end += std::string(kBlockEnd).size();
    while (end < content.size() && (content[end] == '\r' || content[end] == '\n')) {
        ++end;
    }
    while (start > 0 && content[start - 1] == '\n') {
        if (start >= 2 && content[start - 2] == '\n') {
            --start;
        } else {
            break;
        }
    }
    changed = true;
    return content.substr(0, start) + content.substr(end);
}

bool isDirInCurrentPath(const std::string& dir) {
    const std::string pathEnv = getEnvVar("PATH");
    const bool ci = (currentOs() == HostOs::Windows);
    return pathListContains(pathEnv, expandPath(dir), pathListSeparator(), ci);
}

bool isDirInAnyPath(const std::string& dir) {
    return isDirInCurrentPath(dir) || isDirInPersistentPath(dir);
}

} // namespace pq::platform
