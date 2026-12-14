#pragma once

#include "catalog/ProjectCatalog.h"
#include "platform/Platform.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pq::probe {

enum class PackageManager {
    None,
    Apt,
    Dnf,
    Pacman,
    Zypper,
    Winget,
    Choco,
    Scoop,
    MsysPacman
};

struct DependencyStatus {
    bool installed = false;
    std::string detail;
    std::string installCommand;
    std::string manualHint;
};

struct SystemProbeResult {
    pq::platform::HostOs os = pq::platform::HostOs::Other;
    std::string osName;
    unsigned int cpuCores = 2;
    uint64_t totalRamMb = 0;
    uint64_t freeRamMb = 0;
    uint64_t freeDiskMb = 0;

    std::string workspaceRoot;
    std::string binDir;
    bool binDirInCurrentPath = false;
    bool binDirInPersistentPath = false;

    std::string cxxCompilerPath;
    std::string cxxCompilerName;
    int cxxMajorVersion = 0;
    std::string cmakePath;
    std::string makePath;
    std::string ninjaPath;
    std::string gitPath;
    std::string pgIncludeDir;
    std::string pgRootDir;

    PackageManager packageManager = PackageManager::None;
    std::string packageManagerName;

    std::map<pq::catalog::DependencyId, DependencyStatus> deps;
    std::map<std::string, bool> repoExists;

    bool hasDep(pq::catalog::DependencyId id) const;
    const DependencyStatus* depStatus(pq::catalog::DependencyId id) const;
    int recommendedParallelJobs() const;
};

std::string detectWorkspaceRoot(const std::string& explicitRoot = "");
int computeSafeParallelJobs(unsigned int cpuCores, uint64_t freeRamMb);
SystemProbeResult runSystemProbe(const std::string& workspaceRoot, const std::string& binDir);
std::string packageInstallCommandFor(pq::catalog::DependencyId dep, PackageManager pm, pq::platform::HostOs os);
std::string manualInstallHintFor(pq::catalog::DependencyId dep, pq::platform::HostOs os);

} // namespace pq::probe
