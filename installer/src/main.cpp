#include "builder/BuildEngine.h"
#include "builder/Manifest.h"
#include "catalog/ProjectCatalog.h"
#include "platform/Platform.h"
#include "probe/SystemProbe.h"
#include "tui/InstallerTui.h"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

void printUsage() {
    std::cout
        << "PrismQuanta Local Binary Installer (Zero-Dependency C++17)\n"
        << "Usage:\n"
        << "  prismquanta_installer [OPTIONS]\n\n"
        << "Run with no mode flags to launch the interactive TUI.\n\n"
        << "Modes:\n"
        << "  --list                  List all 19 quanta_* projects, OS support, status, and binaries\n"
        << "  --status                Show host probe, toolchains, dependencies, PATH check, and installed manifest\n"
        << "  --install-core          Build and install all compatible core zero-dependency projects\n"
        << "  --projects a,b,c        Build and install specific comma-separated projects\n"
        << "  --uninstall ID          Uninstall one recorded project\n"
        << "  --uninstall-all         Uninstall all recorded projects\n\n"
        << "Options:\n"
        << "  --workspace-root DIR    Parent directory containing quanta_* repos (auto-detected)\n"
        << "  --bin-dir DIR           Install directory for binaries (default: ~/.quanta/bin)\n"
        << "  --quanta-home DIR       Data/manifest home directory (default: ~/.quanta)\n"
        << "  --enable-dep KEY        Enable optional dep (libpq, net_crypto, qt5, python, python_ml, nodejs, r_lang)\n"
        << "  --no-path               Do not add bin-dir to PATH (default: checked, verifies PATH first)\n"
        << "  --remove-path           With --uninstall-all, also remove bin-dir from persistent PATH\n"
        << "  --debug                 Build with -g instead of Release -O2\n"
        << "  --keep-temp             Keep temporary build directories after installing\n"
        << "  --no-clone              Do not auto-clone missing quanta_* repositories\n"
        << "  --with-tests            Run project test suites before installing binaries\n"
        << "  --jobs N                Parallel build worker count (default: RAM-safe auto)\n"
        << "  --dry-run               Print commands and actions without modifying disk or PATH\n"
        << "  -h, --help              Show this help\n";
}

std::vector<std::string> splitComma(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(',', start);
        std::string part = (pos == std::string::npos) ? s.substr(start) : s.substr(start, pos - start);
        if (!part.empty()) out.push_back(part);
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

bool parseDepKey(const std::string& key, pq::catalog::DependencyId& out) {
    for (const auto& d : pq::catalog::optionalDependencyCatalog()) {
        if (d.key == key) {
            out = d.id;
            return true;
        }
    }
    return false;
}

void printStatus(const pq::probe::SystemProbeResult& probe,
                 const pq::builder::InstallConfig& config,
                 const pq::builder::InstallManifest& manifest) {
    std::cout << "=== PrismQuanta Host Probe ===\n";
    std::cout << "OS:             " << probe.osName << "\n";
    std::cout << "CPU / RAM:      " << probe.cpuCores << " threads | "
              << probe.freeRamMb << " MB free / " << probe.totalRamMb << " MB total (auto jobs: "
              << probe.recommendedParallelJobs() << ")\n";
    std::cout << "Free Disk:      " << probe.freeDiskMb << " MB at " << config.binDir << "\n";
    std::cout << "Workspace Root: " << probe.workspaceRoot << "\n";
    std::cout << "Install BinDir: " << config.binDir << "\n";
    std::cout << "PATH Check:     current=" << (probe.binDirInCurrentPath ? "YES" : "NO")
              << ", persistent=" << (probe.binDirInPersistentPath ? "YES" : "NO") << "\n";
    std::cout << "Package Mgr:    " << probe.packageManagerName << "\n\n";

    std::cout << "Toolchains & Dependencies:\n";
    for (const auto& [id, st] : probe.deps) {
        std::cout << "  " << std::left << std::setw(40) << pq::catalog::dependencyName(id)
                  << (st.installed ? "[INSTALLED] " : "[MISSING]   ")
                  << st.detail << "\n";
    }
    std::cout << "\nInstalled Projects (" << manifest.projects.size() << "):\n";
    for (const auto& [id, rec] : manifest.projects) {
        std::cout << "  - " << id << " (" << rec.installedAt << "): ";
        for (size_t i = 0; i < rec.binaries.size(); ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << rec.binaries[i];
        }
        std::cout << "\n";
    }
}

void printProjectList(const pq::probe::SystemProbeResult& probe,
                      const pq::builder::InstallConfig& config,
                      const pq::builder::InstallManifest& manifest) {
    std::cout << std::left
              << std::setw(18) << "PROJECT"
              << std::setw(8) << "OS"
              << std::setw(12) << "STATUS"
              << "BINARIES\n";
    std::cout << std::string(78, '-') << "\n";
    for (const auto& proj : pq::catalog::allProjects()) {
        auto elig = pq::builder::evaluateProjectEligibility(proj, probe, config, manifest);
        std::cout << std::left
                  << std::setw(18) << proj.id
                  << std::setw(8) << pq::catalog::platformBadge(proj.platform)
                  << std::setw(12) << elig.statusBadge;
        const auto& tgts = elig.activeTargets.empty() ? proj.targets : elig.activeTargets;
        for (size_t i = 0; i < tgts.size(); ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << tgts[i].installName;
        }
        std::cout << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    pq::builder::InstallConfig config;
    config.quantaHome = pq::platform::defaultQuantaHome();
    config.binDir = pq::platform::defaultBinDir();
    config.addToPath = true; // Default checked; always checks PATH first before adding

    std::string mode;
    std::vector<std::string> requestedProjects;
    std::string uninstallTarget;
    bool removePathOnUninstall = false;
    bool jobsOverridden = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto needVal = [&](const std::string& flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << flag << "\n";
                std::exit(2);
            }
            return argv[++i];
        };

        if (arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else if (arg == "--list") {
            mode = "list";
        } else if (arg == "--status") {
            mode = "status";
        } else if (arg == "--install-core") {
            mode = "install-core";
        } else if (arg == "--projects") {
            mode = "install-projects";
            requestedProjects = splitComma(needVal(arg));
        } else if (arg == "--uninstall") {
            mode = "uninstall";
            uninstallTarget = needVal(arg);
        } else if (arg == "--uninstall-all") {
            mode = "uninstall-all";
        } else if (arg == "--workspace-root") {
            config.workspaceRoot = pq::platform::expandPath(needVal(arg));
        } else if (arg == "--bin-dir") {
            config.binDir = pq::platform::expandPath(needVal(arg));
        } else if (arg == "--quanta-home") {
            config.quantaHome = pq::platform::expandPath(needVal(arg));
        } else if (arg == "--enable-dep") {
            pq::catalog::DependencyId dep = pq::catalog::DependencyId::None;
            std::string key = needVal(arg);
            if (!parseDepKey(key, dep)) {
                std::cerr << "Unknown dependency key: " << key << "\n";
                return 2;
            }
            config.enabledOptionalDeps.insert(dep);
        } else if (arg == "--no-path") {
            config.addToPath = false;
        } else if (arg == "--remove-path") {
            removePathOnUninstall = true;
        } else if (arg == "--debug") {
            config.releaseBuild = false;
        } else if (arg == "--keep-temp") {
            config.cleanTempBuild = false;
        } else if (arg == "--no-clone") {
            config.autoCloneMissing = false;
        } else if (arg == "--with-tests") {
            config.runTests = true;
        } else if (arg == "--dry-run") {
            config.dryRun = true;
        } else if (arg == "--jobs") {
            config.parallelJobs = std::max(1, std::stoi(needVal(arg)));
            jobsOverridden = true;
        } else {
            std::cerr << "Unknown argument: " << arg << "\n";
            printUsage();
            return 2;
        }
    }

    auto probe = pq::probe::runSystemProbe(config.workspaceRoot, config.binDir);
    config.workspaceRoot = probe.workspaceRoot;
    if (!jobsOverridden) {
        config.parallelJobs = probe.recommendedParallelJobs();
    }
    auto manifest = pq::builder::loadManifest(pq::builder::defaultManifestPath(config.quantaHome));

    if (mode == "list") {
        printProjectList(probe, config, manifest);
        return 0;
    }
    if (mode == "status") {
        printStatus(probe, config, manifest);
        return 0;
    }
    if (mode == "uninstall") {
        std::string msg;
        bool ok = pq::builder::uninstallProject(uninstallTarget, config.quantaHome, manifest, msg);
        std::cout << msg << "\n";
        return ok ? 0 : 1;
    }
    if (mode == "uninstall-all") {
        std::string msg;
        bool ok = pq::builder::uninstallAllProjects(config.quantaHome, removePathOnUninstall, manifest, msg);
        std::cout << msg << "\n";
        return ok ? 0 : 1;
    }
    if (mode == "install-core" || mode == "install-projects") {
        if (mode == "install-core") {
            for (const auto& proj : pq::catalog::allProjects()) {
                if (!proj.coreZeroDep) continue;
                auto elig = pq::builder::evaluateProjectEligibility(proj, probe, config, manifest);
                if (elig.selectable()) requestedProjects.push_back(proj.id);
            }
        }

        // Check for missing enabled optional deps and prompt interactively in CLI mode if TTY
        auto summary = pq::builder::computeInstallPlanSummary(requestedProjects, probe, config, manifest);
        for (auto dep : summary.missingEnabledOptionalDeps) {
            const auto* st = probe.depStatus(dep);
            std::cout << "[MISSING] " << pq::catalog::dependencyName(dep) << "\n";
            if (st && !st->installCommand.empty()) {
                std::cout << "  Install command: " << st->installCommand << "\n";
                if (!config.dryRun && pq::platform::isStdoutTty()) {
                    std::cout << "  Install now? [y/N]: " << std::flush;
                    std::string ans;
                    std::getline(std::cin, ans);
                    if (!ans.empty() && (ans[0] == 'y' || ans[0] == 'Y')) {
                        pq::platform::runInteractiveCommand(st->installCommand, config.workspaceRoot);
                        probe = pq::probe::runSystemProbe(config.workspaceRoot, config.binDir);
                    }
                }
            } else if (st && !st->manualHint.empty()) {
                std::cout << "  Manual setup: " << st->manualHint << "\n";
            }
        }

        pq::builder::BuildCallbacks cbs;
        cbs.onLogLine = [](const std::string& l) { std::cout << l << "\n"; };
        auto report = pq::builder::runInstallPlan(requestedProjects, probe, config, manifest, cbs, nullptr);

        std::cout << "\nSummary: succeeded=" << report.succeeded
                  << ", failed=" << report.failed
                  << ", skipped=" << report.skipped << "\n";
        if (!report.pathResult.message.empty()) {
            std::cout << "PATH: " << report.pathResult.message << "\n";
        }
        return report.failed == 0 ? 0 : 1;
    }

    // Default: interactive TUI
    pq::tui::InstallerTui tui(std::move(config), std::move(probe));
    return tui.run();
}
