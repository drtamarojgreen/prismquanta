#pragma once

#include <map>
#include <string>
#include <vector>

namespace pq::builder {

struct InstalledProjectRecord {
    std::string projectId;
    std::string installedAt;
    std::vector<std::string> binaries;   // File names inside binDir
    std::string shareDir;                // Directory inside ~/.quanta/share/<project>
    std::vector<std::string> extraFiles; // Extra copied files (e.g. ~/.glia/rules.xml)
};

struct InstallManifest {
    std::string binDir;
    bool pathModified = false;
    std::map<std::string, InstalledProjectRecord> projects;

    bool hasProject(const std::string& projectId) const;
    const InstalledProjectRecord* findProject(const std::string& projectId) const;
};

std::string defaultManifestPath(const std::string& quantaHome);
InstallManifest loadManifest(const std::string& manifestPath);
bool saveManifest(const std::string& manifestPath, const InstallManifest& manifest);
std::string serializeManifest(const InstallManifest& manifest);
InstallManifest parseManifest(const std::string& content);

} // namespace pq::builder
