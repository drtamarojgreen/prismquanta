#include "sdd.h"
#include "builder/BuildEngine.h"
#include "catalog/ProjectCatalog.h"
#include "platform/Platform.h"
#include "probe/SystemProbe.h"

#include <string>
#include <vector>

namespace {

pq::platform::HostOs parseHostOs(const std::string& name) {
    if (name == "windows") {
        return pq::platform::HostOs::Windows;
    }
    if (name == "linux") {
        return pq::platform::HostOs::Linux;
    }
    return pq::platform::HostOs::Other;
}

pq::catalog::DependencyId parseDep(const std::string& key) {
    using D = pq::catalog::DependencyId;
    if (key == "cxx") return D::CxxCompiler;
    if (key == "cxx20") return D::Cxx20Compiler;
    if (key == "cmake") return D::CMake;
    if (key == "make") return D::Make;
    if (key == "libpq") return D::LibPq;
    if (key == "net_crypto") return D::OpenSslCurlIcal;
    if (key == "qt5") return D::Qt5;
    if (key == "python") return D::Python;
    if (key == "python_ml") return D::PythonMlHeavy;
    if (key == "nodejs") return D::NodeJs;
    if (key == "r_lang") return D::RLang;
    return D::None;
}

pq::probe::PackageManager parsePkgMgr(const std::string& name) {
    using P = pq::probe::PackageManager;
    if (name == "apt") return P::Apt;
    if (name == "dnf") return P::Dnf;
    if (name == "pacman") return P::Pacman;
    if (name == "zypper") return P::Zypper;
    if (name == "winget") return P::Winget;
    if (name == "choco") return P::Choco;
    if (name == "scoop") return P::Scoop;
    if (name == "msys_pacman") return P::MsysPacman;
    return P::None;
}

} // namespace

SDD_CARD(installer_default_bin_dir) {
    const std::string raw = pq::platform::defaultBinDir();
    const std::string norm = pq::platform::normalizePathForCompare(raw, true);
    const std::string suffix = ".quanta/bin";
    const bool matchesSuffix = norm.size() >= suffix.size() &&
                               norm.compare(norm.size() - suffix.size(), suffix.size(), suffix) == 0;
    pq::builder::InstallConfig cfg;
    ctx.actual("EndsWithQuantaBin", matchesSuffix);
    ctx.actual("AddToPathDefault", cfg.addToPath);
    ctx.actual("ReleaseDefault", cfg.releaseBuild);
    ctx.actual("CleanTempDefault", cfg.cleanTempBuild);
}

SDD_CARD(installer_windows_path_policy) {
    const std::string initialPath = ctx.given("InitialPath");
    const std::string targetDir = ctx.given("TargetDir");
    const std::string removeDir = ctx.given("RemoveDir");

    const bool detectedBefore = pq::platform::pathListContains(initialPath, targetDir, ';', true);
    bool alreadyPresent = false;
    const std::string afterAppend = pq::platform::appendToPathList(initialPath, targetDir, ';', true, alreadyPresent);
    const bool presentAfterAppend = pq::platform::pathListContains(afterAppend, targetDir, ';', true);
    bool removedChanged = false;
    const std::string afterRemove = pq::platform::removeFromPathList(afterAppend, removeDir, ';', true, removedChanged);
    const bool presentAfterRemove = pq::platform::pathListContains(afterRemove, removeDir, ';', true);

    ctx.actual("DetectedBefore", detectedBefore);
    ctx.actual("AlreadyPresent", alreadyPresent);
    ctx.actual("PresentAfterAppend", presentAfterAppend);
    ctx.actual("RemovedChanged", removedChanged);
    ctx.actual("PresentAfterRemove", presentAfterRemove);
}

SDD_CARD(installer_linux_profile_policy) {
    const std::string initialProfile = ctx.given("InitialProfile");
    const std::string binDir = ctx.given("BinDir");

    bool firstAlready = false;
    const std::string firstPass = pq::platform::upsertPosixProfileBlock(initialProfile, binDir, firstAlready);
    bool secondAlready = false;
    const std::string secondPass = pq::platform::upsertPosixProfileBlock(firstPass, binDir, secondAlready);
    bool removedChanged = false;
    const std::string cleaned = pq::platform::removePosixProfileBlock(secondPass, removedChanged);

    ctx.actual("FirstAlreadyPresent", firstAlready);
    ctx.actual("SecondAlreadyPresent", secondAlready);
    ctx.actual("Idempotent", firstPass == secondPass);
    ctx.actual("ContainsBlock", firstPass.find("# >>> PrismQuanta installer >>>") != std::string::npos);
    ctx.actual("RemovedChanged", removedChanged);
    ctx.actual("BlockGoneAfterRemove", cleaned.find("# >>> PrismQuanta installer >>>") == std::string::npos);
}

SDD_CARD(installer_project_eligibility) {
    const pq::platform::HostOs os = parseHostOs(ctx.given("HostOs"));
    const std::string projectId = ctx.given("ProjectId");
    const auto installedDeps = Sorrel::Sdd::splitList(ctx.given("InstalledDeps"));
    const auto enabledDeps = Sorrel::Sdd::splitList(ctx.given("EnabledOptionalDeps"));

    pq::probe::SystemProbeResult probe;
    probe.os = os;
    probe.cpuCores = 4;
    probe.freeRamMb = 4096;
    probe.freeDiskMb = 12000;
    probe.workspaceRoot = (os == pq::platform::HostOs::Windows) ? "C:/workspace" : "/workspace";
    probe.binDir = (os == pq::platform::HostOs::Windows) ? "C:/Users/dev/.quanta/bin" : "/home/dev/.quanta/bin";

    for (const auto& p : pq::catalog::allProjects()) {
        probe.repoExists[p.id] = true;
    }
    for (const auto& key : installedDeps) {
        auto d = parseDep(key);
        if (d != pq::catalog::DependencyId::None) {
            probe.deps[d] = {true, "detected", "", ""};
        }
    }

    pq::builder::InstallConfig cfg;
    cfg.binDir = probe.binDir;
    cfg.quantaHome = (os == pq::platform::HostOs::Windows) ? "C:/Users/dev/.quanta" : "/home/dev/.quanta";
    for (const auto& key : enabledDeps) {
        auto d = parseDep(key);
        if (d != pq::catalog::DependencyId::None) {
            cfg.enabledOptionalDeps.insert(d);
        }
    }

    pq::builder::InstallManifest manifest;
    const auto* proj = pq::catalog::findProjectById(projectId);
    if (!proj) {
        ctx.actual("Selectable", false);
        ctx.actual("StatusBadge", "UNKNOWN");
        ctx.actual("ActiveTargets", "");
        ctx.actual("GatedCount", 0);
        return;
    }

    const auto elig = pq::builder::evaluateProjectEligibility(*proj, probe, cfg, manifest);
    std::vector<std::string> activeNames;
    for (const auto& t : elig.activeTargets) {
        activeNames.push_back(t.installName);
    }

    ctx.actual("Selectable", elig.selectable());
    ctx.actual("StatusBadge", elig.statusBadge);
    ctx.actual("ActiveTargets", Sorrel::Sdd::joinList(activeNames));
    ctx.actual("GatedCount", elig.gatedTargetNames.size());
}

SDD_CARD(installer_package_prompt_command) {
    const pq::platform::HostOs os = parseHostOs(ctx.given("HostOs"));
    const pq::probe::PackageManager pm = parsePkgMgr(ctx.given("PackageManager"));
    const pq::catalog::DependencyId dep = parseDep(ctx.given("Dependency"));
    const std::string expectedToken = ctx.given("RequiredToken");

    const std::string cmd = pq::probe::packageInstallCommandFor(dep, pm, os);
    const std::string hint = pq::probe::manualInstallHintFor(dep, os);

    ctx.actual("HasInstallCommand", !cmd.empty());
    ctx.actual("ContainsToken", !expectedToken.empty() && cmd.find(expectedToken) != std::string::npos);
    ctx.actual("HasManualHint", !hint.empty());
}
