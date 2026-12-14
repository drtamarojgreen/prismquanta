#pragma once

#include "builder/Manifest.h"
#include "catalog/ProjectCatalog.h"
#include "probe/SystemProbe.h"

#include <atomic>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace pq::builder {

struct InstallConfig {
    std::string workspaceRoot;
    std::string quantaHome;
    std::string binDir;
    bool addToPath = true;       // Default checked; checks PATH first before adding
    bool releaseBuild = true;    // -O2 by default
    bool cleanTempBuild = true;  // Clean temp build dirs after each project
    bool autoCloneMissing = true;// Shallow-clone missing quanta_* repos automatically via git
    bool runTests = false;
    bool dryRun = false;
    int parallelJobs = 2;
    std::set<pq::catalog::DependencyId> enabledOptionalDeps;
};

struct ProjectEligibility {
    bool hostSupported = false;
    bool repoPresent = false;
    bool willClone = false;
    bool depsSatisfied = false;
    bool alreadyInstalled = false;
    std::vector<pq::catalog::DependencyId> missingRequiredDeps;
    std::vector<pq::catalog::BinaryTarget> activeTargets;
    std::vector<std::string> gatedTargetNames;
    std::string statusBadge;
    std::string detailReason;

    bool selectable() const {
        return hostSupported && (repoPresent || willClone) && depsSatisfied && !activeTargets.empty();
    }
};

struct PlanSummary {
    int selectedProjects = 0;
    int totalBinaries = 0;
    int estInstalledMb = 0;
    int estPeakTempMb = 0;
    int estRuntimeDepsMb = 0;
    int estSeconds = 0;
    bool hasHeavyMlWarning = false;
    bool diskInsufficient = false;
    std::vector<pq::catalog::DependencyId> missingEnabledOptionalDeps;
};

enum class BuildPhase {
    Queued,
    Building,
    Testing,
    Installing,
    Installed,
    Skipped,
    Failed,
    Cancelled
};

struct ProjectBuildOutcome {
    std::string projectId;
    BuildPhase phase = BuildPhase::Queued;
    double elapsedSec = 0.0;
    std::vector<std::string> installedBinaries;
    std::string message;
};

struct InstallRunReport {
    int succeeded = 0;
    int failed = 0;
    int skipped = 0;
    bool cancelled = false;
    pq::platform::PathUpdateResult pathResult;
    std::string logFilePath;
    std::vector<ProjectBuildOutcome> outcomes;
};

struct BuildCallbacks {
    std::function<void(const std::string& projectId, BuildPhase phase, const std::string& note)> onStatus;
    std::function<void(const std::string& line)> onLogLine;
};

ProjectEligibility evaluateProjectEligibility(const pq::catalog::ProjectSpec& proj,
                                              const pq::probe::SystemProbeResult& probe,
                                              const InstallConfig& config,
                                              const InstallManifest& manifest);

PlanSummary computeInstallPlanSummary(const std::vector<std::string>& selectedIds,
                                      const pq::probe::SystemProbeResult& probe,
                                      const InstallConfig& config,
                                      const InstallManifest& manifest);

std::vector<std::string> resolveSourcePatterns(const std::string& repoDir,
                                               const std::vector<std::string>& patterns);

InstallRunReport runInstallPlan(const std::vector<std::string>& selectedIds,
                                const pq::probe::SystemProbeResult& probe,
                                const InstallConfig& config,
                                InstallManifest& manifest,
                                const BuildCallbacks& callbacks = {},
                                std::atomic<bool>* cancelFlag = nullptr);

bool uninstallProject(const std::string& projectId,
                      const std::string& quantaHome,
                      InstallManifest& manifest,
                      std::string& outMessage);

bool uninstallAllProjects(const std::string& quantaHome,
                          bool removeFromPath,
                          InstallManifest& manifest,
                          std::string& outMessage);

std::string buildPhaseName(BuildPhase phase);

} // namespace pq::builder
