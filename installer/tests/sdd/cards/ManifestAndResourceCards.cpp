#include "sdd.h"
#include "builder/BuildEngine.h"
#include "builder/Manifest.h"
#include "probe/SystemProbe.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

SDD_CARD(installer_ram_safe_jobs) {
    const unsigned int cores = static_cast<unsigned int>(std::stoul(ctx.given("CpuCores")));
    const uint64_t freeRamMb = static_cast<uint64_t>(std::stoull(ctx.given("FreeRamMb")));
    const int jobs = pq::probe::computeSafeParallelJobs(cores, freeRamMb);
    ctx.actual("SafeJobs", jobs);
}

SDD_CARD(installer_plan_resource_guard) {
    const std::string osName = ctx.given("HostOs");
    const uint64_t freeDiskMb = static_cast<uint64_t>(std::stoull(ctx.given("FreeDiskMb")));
    const auto selected = Sorrel::Sdd::splitList(ctx.given("SelectedProjects"));
    const auto enabledOpt = Sorrel::Sdd::splitList(ctx.given("EnabledOptionalDeps"));

    pq::probe::SystemProbeResult probe;
    probe.os = (osName == "windows") ? pq::platform::HostOs::Windows : pq::platform::HostOs::Linux;
    probe.cpuCores = 4;
    probe.freeRamMb = 4096;
    probe.freeDiskMb = freeDiskMb;
    probe.workspaceRoot = "/workspace";
    probe.binDir = "/home/dev/.quanta/bin";

    using D = pq::catalog::DependencyId;
    probe.deps[D::CxxCompiler] = {true, "g++ 14", "", ""};
    probe.deps[D::Cxx20Compiler] = {true, "g++ 14", "", ""};
    probe.deps[D::CMake] = {true, "cmake", "", ""};
    probe.deps[D::Make] = {true, "make", "", ""};
    probe.deps[D::PythonMlHeavy] = {true, "torch", "", ""};
    probe.deps[D::Python] = {true, "python3", "", ""};
    for (const auto& p : pq::catalog::allProjects()) {
        probe.repoExists[p.id] = true;
    }

    pq::builder::InstallConfig cfg;
    cfg.binDir = probe.binDir;
    cfg.quantaHome = "/home/dev/.quanta";
    cfg.parallelJobs = 2;
    for (const auto& k : enabledOpt) {
        if (k == "python_ml") cfg.enabledOptionalDeps.insert(D::PythonMlHeavy);
        if (k == "python") cfg.enabledOptionalDeps.insert(D::Python);
    }

    pq::builder::InstallManifest manifest;
    const auto summary = pq::builder::computeInstallPlanSummary(selected, probe, cfg, manifest);

    ctx.actual("SelectedProjects", summary.selectedProjects);
    ctx.actual("HeavyMlWarning", summary.hasHeavyMlWarning);
    ctx.actual("DiskInsufficient", summary.diskInsufficient);
}

SDD_CARD(installer_manifest_lifecycle) {
    const std::string projectId = ctx.given("ProjectId");
    const auto binList = Sorrel::Sdd::splitList(ctx.given("Binaries"));

    const fs::path home = fs::current_path() / "quanta_home";
    const fs::path binDir = home / "bin";
    const fs::path shareDir = home / "share" / projectId;
    fs::create_directories(binDir);
    fs::create_directories(shareDir);

    for (const auto& b : binList) {
        std::ofstream out(binDir / b, std::ios::binary);
        out << "ELF_OR_PE_CONTENT";
    }
    {
        std::ofstream assetOut(shareDir / "rules.xml");
        assetOut << "<rules/>";
    }

    pq::builder::InstallManifest m;
    m.binDir = binDir.string();
    m.pathModified = true;
    pq::builder::InstalledProjectRecord rec;
    rec.projectId = projectId;
    rec.installedAt = "2026-12-13T18:00:00";
    rec.binaries = binList;
    rec.shareDir = shareDir.string();
    m.projects[projectId] = rec;

    const std::string manifestFile = pq::builder::defaultManifestPath(home.string());
    const bool saved = pq::builder::saveManifest(manifestFile, m);
    pq::builder::InstallManifest reloaded = pq::builder::loadManifest(manifestFile);

    const bool hasBeforeUninstall = reloaded.hasProject(projectId);
    const size_t binCountBefore = hasBeforeUninstall ? reloaded.findProject(projectId)->binaries.size() : 0;

    std::string msg;
    const bool uninstalled = pq::builder::uninstallProject(projectId, home.string(), reloaded, msg);

    bool anyBinRemaining = false;
    for (const auto& b : binList) {
        if (fs::exists(binDir / b)) anyBinRemaining = true;
    }

    ctx.actual("Saved", saved);
    ctx.actual("HasBeforeUninstall", hasBeforeUninstall);
    ctx.actual("BinCountBefore", binCountBefore);
    ctx.actual("Uninstalled", uninstalled);
    ctx.actual("HasAfterUninstall", reloaded.hasProject(projectId));
    ctx.actual("AnyBinaryRemaining", anyBinRemaining);
    ctx.actual("ShareDirRemaining", fs::exists(shareDir));
}
