#include "builder/Manifest.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace pq::builder {

namespace {

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::vector<std::string> splitCsv(const std::string& s) {
    std::vector<std::string> items;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find('|', start);
        std::string part = (pos == std::string::npos) ? s.substr(start) : s.substr(start, pos - start);
        part = trim(part);
        if (!part.empty()) items.push_back(part);
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return items;
}

std::string joinCsv(const std::vector<std::string>& items) {
    std::ostringstream oss;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) oss << '|';
        oss << items[i];
    }
    return oss.str();
}

} // namespace

bool InstallManifest::hasProject(const std::string& projectId) const {
    return projects.find(projectId) != projects.end();
}

const InstalledProjectRecord* InstallManifest::findProject(const std::string& projectId) const {
    auto it = projects.find(projectId);
    return (it != projects.end()) ? &it->second : nullptr;
}

std::string defaultManifestPath(const std::string& quantaHome) {
    return (fs::path(quantaHome) / "manifest.ini").string();
}

std::string serializeManifest(const InstallManifest& manifest) {
    std::ostringstream oss;
    oss << "# PrismQuanta Installer Manifest\n";
    oss << "[installer]\n";
    oss << "bin_dir=" << manifest.binDir << "\n";
    oss << "path_modified=" << (manifest.pathModified ? "1" : "0") << "\n\n";

    for (const auto& [id, rec] : manifest.projects) {
        oss << "[project:" << id << "]\n";
        oss << "installed_at=" << rec.installedAt << "\n";
        oss << "binaries=" << joinCsv(rec.binaries) << "\n";
        oss << "share_dir=" << rec.shareDir << "\n";
        oss << "extra_files=" << joinCsv(rec.extraFiles) << "\n\n";
    }
    return oss.str();
}

InstallManifest parseManifest(const std::string& content) {
    InstallManifest m;
    std::istringstream iss(content);
    std::string line;
    std::string currentSection;
    std::string currentProject;

    while (std::getline(iss, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            currentSection = t.substr(1, t.size() - 2);
            currentProject.clear();
            if (currentSection.rfind("project:", 0) == 0) {
                currentProject = currentSection.substr(8);
                if (!currentProject.empty()) {
                    m.projects[currentProject].projectId = currentProject;
                }
            }
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(t.substr(0, eq));
        std::string val = trim(t.substr(eq + 1));

        if (currentSection == "installer") {
            if (key == "bin_dir") m.binDir = val;
            else if (key == "path_modified") m.pathModified = (val == "1" || val == "true");
        } else if (!currentProject.empty()) {
            auto& rec = m.projects[currentProject];
            if (key == "installed_at") rec.installedAt = val;
            else if (key == "binaries") rec.binaries = splitCsv(val);
            else if (key == "share_dir") rec.shareDir = val;
            else if (key == "extra_files") rec.extraFiles = splitCsv(val);
        }
    }
    return m;
}

InstallManifest loadManifest(const std::string& manifestPath) {
    std::ifstream in(manifestPath);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return parseManifest(ss.str());
}

bool saveManifest(const std::string& manifestPath, const InstallManifest& manifest) {
    std::error_code ec;
    fs::path p(manifestPath);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }
    std::ofstream out(manifestPath, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << serializeManifest(manifest);
    return out.good();
}

} // namespace pq::builder
