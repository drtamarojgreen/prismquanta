#include "tui/InstallerTui.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

namespace pq::tui {

namespace {

constexpr int kBaseOptionRows = 7; // binDir, addToPath, release, cleanTemp, autoClone, runTests, parallelJobs

std::string joinBinaries(const std::vector<pq::catalog::BinaryTarget>& targets) {
    std::ostringstream oss;
    for (size_t i = 0; i < targets.size(); ++i) {
        if (i > 0) oss << ", ";
        oss << targets[i].installName;
    }
    return oss.str();
}

std::string formatDuration(int seconds) {
    if (seconds < 60) return "~" + std::to_string(seconds) + "s";
    int mins = seconds / 60;
    int rem = seconds % 60;
    std::ostringstream oss;
    oss << "~" << mins << "m";
    if (rem > 0) oss << rem << "s";
    return oss.str();
}

} // namespace

InstallerTui::InstallerTui(pq::builder::InstallConfig config, pq::probe::SystemProbeResult probe)
    : config_(std::move(config)), probe_(std::move(probe)) {
    useColor_ = pq::platform::supportsAnsiColor();
    manifest_ = pq::builder::loadManifest(pq::builder::defaultManifestPath(config_.quantaHome));
    applyPresetCoreZeroDep();
}

InstallerTui::~InstallerTui() {
    buildCancel_.store(true);
    if (buildThread_.joinable()) {
        buildThread_.join();
    }
}

void InstallerTui::refreshProbeAndManifest() {
    probe_ = pq::probe::runSystemProbe(config_.workspaceRoot, config_.binDir);
    manifest_ = pq::builder::loadManifest(pq::builder::defaultManifestPath(config_.quantaHome));
    // Remove selections that are no longer selectable
    std::set<std::string> stillValid;
    for (const auto& id : selectedProjects_) {
        const auto* proj = pq::catalog::findProjectById(id);
        if (!proj) continue;
        auto elig = pq::builder::evaluateProjectEligibility(*proj, probe_, config_, manifest_);
        if (elig.selectable()) stillValid.insert(id);
    }
    selectedProjects_ = std::move(stillValid);
}

void InstallerTui::applyPresetCoreZeroDep() {
    selectedProjects_.clear();
    for (const auto& proj : pq::catalog::allProjects()) {
        if (!proj.coreZeroDep) continue;
        auto elig = pq::builder::evaluateProjectEligibility(proj, probe_, config_, manifest_);
        if (elig.selectable()) {
            selectedProjects_.insert(proj.id);
        }
    }
}

void InstallerTui::applyPresetAllCompatible() {
    selectedProjects_.clear();
    for (const auto& proj : pq::catalog::allProjects()) {
        auto elig = pq::builder::evaluateProjectEligibility(proj, probe_, config_, manifest_);
        if (elig.selectable()) {
            selectedProjects_.insert(proj.id);
        }
    }
}

std::vector<std::string> InstallerTui::selectedProjectVector() const {
    std::vector<std::string> out;
    for (const auto& proj : pq::catalog::allProjects()) {
        if (selectedProjects_.count(proj.id) > 0) {
            out.push_back(proj.id);
        }
    }
    return out;
}

void InstallerTui::openPackagePrompt(pq::catalog::DependencyId dep, bool enableOnSuccess) {
    modal_ = ModalKind::PackageInstallPrompt;
    modalDep_ = dep;
    modalEnableDepOnSuccess_ = enableOnSuccess;
    modalTitle_ = "Install Missing Package: " + pq::catalog::dependencyName(dep);

    const auto* st = probe_.depStatus(dep);
    modalCommand_ = st ? st->installCommand : "";
    std::ostringstream body;
    body << "Dependency '" << pq::catalog::dependencyName(dep) << "' was not detected.\n";
    if (st && !st->detail.empty()) {
        body << "Probe: " << st->detail << "\n";
    }
    if (!modalCommand_.empty()) {
        body << "Detected package manager: " << probe_.packageManagerName << "\n";
        body << "Command: " << modalCommand_ << "\n";
    } else if (st && !st->manualHint.empty()) {
        body << "Manual setup: " << st->manualHint << "\n";
    }
    if (dep == pq::catalog::DependencyId::PythonMlHeavy) {
        body << "WARNING: Heavy ML stack (PyTorch/Transformers) needs 3-10 GB disk!\n";
    }
    modalBody_ = body.str();
}

void InstallerTui::executePackageInstall(pq::platform::TerminalGuard& guard) {
    if (modalCommand_.empty()) {
        toastMessage_ = "No automatic install command available; see manual instructions.";
        modal_ = ModalKind::None;
        return;
    }

    const std::string cmd = modalCommand_;
    const auto dep = modalDep_;
    const bool enableAfter = modalEnableDepOnSuccess_;
    modal_ = ModalKind::None;

    guard.leave();
    std::cout << "\n==================================================================\n";
    std::cout << "PrismQuanta Installer — Installing dependency: "
              << pq::catalog::dependencyName(dep) << "\n";
    std::cout << "Running: " << cmd << "\n";
    std::cout << "==================================================================\n\n" << std::flush;

    int rc = pq::platform::runInteractiveCommand(cmd, config_.workspaceRoot);

    std::cout << "\n==================================================================\n";
    std::cout << "Command finished with exit code " << rc << ".\n";
    std::cout << "Press Enter to return to PrismQuanta Installer..." << std::flush;
    std::string waitInput;
    std::getline(std::cin, waitInput);

    guard.enter();
    refreshProbeAndManifest();
    if (probe_.hasDep(dep)) {
        if (enableAfter) config_.enabledOptionalDeps.insert(dep);
        toastMessage_ = pq::catalog::dependencyName(dep) + " detected and unlocked!";
    } else {
        toastMessage_ = "Finished (exit " + std::to_string(rc) + "); " +
                        pq::catalog::dependencyName(dep) + " still not detected (restart terminal if PATH changed).";
    }
}

void InstallerTui::startInstallJob() {
    if (buildRunning_.load()) return;
    if (buildThread_.joinable()) buildThread_.join();

    auto ids = selectedProjectVector();
    if (ids.empty()) {
        toastMessage_ = "No projects selected. Select projects in Tab [1] first.";
        return;
    }

    auto summary = pq::builder::computeInstallPlanSummary(ids, probe_, config_, manifest_);
    if (summary.diskInsufficient) {
        modal_ = ModalKind::InfoMessage;
        modalTitle_ = "Insufficient Disk Space";
        modalBody_ = "Estimated install + temp space exceeds free disk space (" +
                     std::to_string(probe_.freeDiskMb) + " MB free). Deselect heavy options or free space.";
        return;
    }

    {
        std::lock_guard<std::mutex> lk(buildMutex_);
        livePhases_.clear();
        liveNotes_.clear();
        liveLogs_.clear();
        liveOrder_ = ids;
        for (const auto& id : ids) {
            livePhases_[id] = pq::builder::BuildPhase::Queued;
            liveNotes_[id] = "Queued";
        }
        buildCompleted_ = false;
    }
    buildCancel_.store(false);
    buildRunning_.store(true);
    activeTab_ = Tab::Build;

    const auto cfgCopy = config_;
    const auto probeCopy = probe_;

    buildThread_ = std::thread([this, ids, cfgCopy, probeCopy]() {
        pq::builder::BuildCallbacks cbs;
        cbs.onStatus = [this](const std::string& pid, pq::builder::BuildPhase ph, const std::string& note) {
            std::lock_guard<std::mutex> lk(buildMutex_);
            livePhases_[pid] = ph;
            liveNotes_[pid] = note;
        };
        cbs.onLogLine = [this](const std::string& line) {
            std::lock_guard<std::mutex> lk(buildMutex_);
            liveLogs_.push_back(line);
            while (liveLogs_.size() > 300) {
                liveLogs_.pop_front();
            }
        };

        pq::builder::InstallManifest localManifest =
            pq::builder::loadManifest(pq::builder::defaultManifestPath(cfgCopy.quantaHome));
        auto report = pq::builder::runInstallPlan(ids, probeCopy, cfgCopy, localManifest, cbs, &buildCancel_);

        {
            std::lock_guard<std::mutex> lk(buildMutex_);
            lastReport_ = std::move(report);
            manifest_ = std::move(localManifest);
            buildCompleted_ = true;
        }
        buildRunning_.store(false);
    });
}

void InstallerTui::joinBuildThreadIfDone() {
    if (!buildRunning_.load() && buildThread_.joinable()) {
        buildThread_.join();
        probe_ = pq::probe::runSystemProbe(config_.workspaceRoot, config_.binDir);
    }
}

int InstallerTui::run() {
    pq::platform::TerminalGuard guard;
    if (!guard.enter()) {
        std::cerr << "Interactive terminal not detected. Use CLI flags (e.g. --list, --status, --install-core).\n";
        return 1;
    }

    while (running_) {
        joinBuildThreadIfDone();
        render();
        auto ev = pq::platform::pollKey(buildRunning_.load() ? 80 : 180);
        if (ev.type != pq::platform::KeyType::None) {
            handleKey(ev, guard);
        }
    }

    if (buildRunning_.load()) {
        buildCancel_.store(true);
    }
    if (buildThread_.joinable()) {
        buildThread_.join();
    }
    guard.leave();
    return 0;
}

void InstallerTui::handleKey(const pq::platform::KeyEvent& ev, pq::platform::TerminalGuard& guard) {
    using K = pq::platform::KeyType;

    // Ctrl+C handling
    if (ev.type == K::Char && ev.ch == 3) {
        if (buildRunning_.load()) {
            buildCancel_.store(true);
            toastMessage_ = "Cancelling active builds...";
        } else {
            running_ = false;
        }
        return;
    }

    if (modal_ != ModalKind::None) {
        handleModalKey(ev, guard);
        return;
    }

    if (ev.type == K::Resize) return;

    // Global navigation keys
    if (ev.type == K::Char) {
        if (ev.ch == 'q' || ev.ch == 'Q') {
            if (buildRunning_.load()) {
                toastMessage_ = "Build in progress. Press 'x' to cancel before quitting.";
            } else {
                running_ = false;
            }
            return;
        }
        if (ev.ch == '1') { activeTab_ = Tab::Projects; return; }
        if (ev.ch == '2') { activeTab_ = Tab::Options; return; }
        if (ev.ch == '3') { activeTab_ = Tab::Build; return; }
        if (ev.ch == '4') { activeTab_ = Tab::Installed; return; }
    }
    if (ev.type == K::Tab) {
        int next = (static_cast<int>(activeTab_) + 1) % 4;
        activeTab_ = static_cast<Tab>(next);
        return;
    }

    switch (activeTab_) {
        case Tab::Projects: handleProjectsKey(ev); break;
        case Tab::Options: handleOptionsKey(ev); break;
        case Tab::Build: handleBuildKey(ev); break;
        case Tab::Installed: handleInstalledKey(ev); break;
    }
}

void InstallerTui::handleModalKey(const pq::platform::KeyEvent& ev, pq::platform::TerminalGuard& guard) {
    using K = pq::platform::KeyType;

    if (modal_ == ModalKind::EditBinDir) {
        if (ev.type == K::Escape) {
            modal_ = ModalKind::None;
            return;
        }
        if (ev.type == K::Enter) {
            if (!modalInput_.empty()) {
                config_.binDir = pq::platform::expandPath(modalInput_);
                refreshProbeAndManifest();
                toastMessage_ = "Install dir set to " + config_.binDir;
            }
            modal_ = ModalKind::None;
            return;
        }
        if (ev.type == K::Backspace) {
            if (!modalInput_.empty()) modalInput_.pop_back();
            return;
        }
        if (ev.type == K::Char && ev.ch >= 32 && ev.ch < 127) {
            modalInput_.push_back(ev.ch);
        }
        return;
    }

    if (modal_ == ModalKind::PackageInstallPrompt) {
        if (ev.type == K::Escape || (ev.type == K::Char && (ev.ch == 'c' || ev.ch == 'C' || ev.ch == 'n' || ev.ch == 'N'))) {
            modal_ = ModalKind::None;
            return;
        }
        if (ev.type == K::Char && (ev.ch == 'y' || ev.ch == 'Y')) {
            executePackageInstall(guard);
            return;
        }
        if (ev.type == K::Char && (ev.ch == 's' || ev.ch == 'S')) {
            if (modalEnableDepOnSuccess_) {
                config_.enabledOptionalDeps.insert(modalDep_);
                toastMessage_ = "Enabled toggle (still gated until installed).";
            }
            modal_ = ModalKind::None;
            return;
        }
        return;
    }

    if (modal_ == ModalKind::ConfirmUninstallOne) {
        if (ev.type == K::Escape || (ev.type == K::Char && (ev.ch == 'n' || ev.ch == 'N'))) {
            modal_ = ModalKind::None;
            return;
        }
        if (ev.type == K::Char && (ev.ch == 'y' || ev.ch == 'Y')) {
            std::string msg;
            pq::builder::uninstallProject(modalTargetProject_, config_.quantaHome, manifest_, msg);
            toastMessage_ = msg;
            modal_ = ModalKind::None;
            return;
        }
        return;
    }

    if (modal_ == ModalKind::ConfirmUninstallAll) {
        if (ev.type == K::Escape || (ev.type == K::Char && (ev.ch == 'n' || ev.ch == 'N'))) {
            modal_ = ModalKind::None;
            return;
        }
        if (ev.type == K::Char && (ev.ch == 'y' || ev.ch == 'Y' || ev.ch == 'k' || ev.ch == 'K')) {
            bool removePath = (ev.ch == 'y' || ev.ch == 'Y');
            std::string msg;
            pq::builder::uninstallAllProjects(config_.quantaHome, removePath, manifest_, msg);
            refreshProbeAndManifest();
            toastMessage_ = msg;
            modal_ = ModalKind::None;
            return;
        }
        return;
    }

    if (modal_ == ModalKind::InfoMessage) {
        if (ev.type == K::Escape || ev.type == K::Enter || ev.type == K::Char) {
            modal_ = ModalKind::None;
        }
    }
}

void InstallerTui::handleProjectsKey(const pq::platform::KeyEvent& ev) {
    using K = pq::platform::KeyType;
    const auto& projects = pq::catalog::allProjects();
    int total = static_cast<int>(projects.size());
    if (total == 0) return;

    if (ev.type == K::Up || (ev.type == K::Char && ev.ch == 'k')) {
        if (projectCursor_ > 0) --projectCursor_;
        return;
    }
    if (ev.type == K::Down || (ev.type == K::Char && ev.ch == 'j')) {
        if (projectCursor_ + 1 < total) ++projectCursor_;
        return;
    }
    if (ev.type == K::Home) { projectCursor_ = 0; return; }
    if (ev.type == K::End) { projectCursor_ = total - 1; return; }

    if (ev.type == K::Enter || (ev.type == K::Char && ev.ch == ' ')) {
        const auto& proj = projects[static_cast<size_t>(projectCursor_)];
        auto elig = pq::builder::evaluateProjectEligibility(proj, probe_, config_, manifest_);
        if (elig.selectable()) {
            if (selectedProjects_.count(proj.id) > 0) {
                selectedProjects_.erase(proj.id);
            } else {
                selectedProjects_.insert(proj.id);
            }
            toastMessage_.clear();
        } else if (!elig.missingRequiredDeps.empty()) {
            // Probe-and-gate: prompt to install missing dependency or enable its toggle
            auto dep = elig.missingRequiredDeps.front();
            if (!probe_.hasDep(dep)) {
                openPackagePrompt(dep, true);
            } else {
                config_.enabledOptionalDeps.insert(dep);
                toastMessage_ = "Enabled optional dependency " + pq::catalog::dependencyName(dep) +
                                ". Re-check project selection.";
            }
        } else {
            toastMessage_ = proj.id + ": " + elig.detailReason;
        }
        return;
    }

    if (ev.type == K::Char) {
        if (ev.ch == 'c' || ev.ch == 'C') {
            applyPresetCoreZeroDep();
            toastMessage_ = "Selected core zero-dependency projects for " + probe_.osName + ".";
        } else if (ev.ch == 'a' || ev.ch == 'A') {
            applyPresetAllCompatible();
            toastMessage_ = "Selected all currently buildable projects.";
        } else if (ev.ch == 'n' || ev.ch == 'N') {
            selectedProjects_.clear();
            toastMessage_ = "Cleared project selection.";
        } else if (ev.ch == 'r' || ev.ch == 'R') {
            refreshProbeAndManifest();
            toastMessage_ = "Re-probed toolchains, dependencies, and PATH.";
        } else if (ev.ch == 'i' || ev.ch == 'I') {
            activeTab_ = Tab::Build;
        }
    }
}

void InstallerTui::handleOptionsKey(const pq::platform::KeyEvent& ev) {
    using K = pq::platform::KeyType;
    const auto& optDeps = pq::catalog::optionalDependencyCatalog();
    int totalRows = kBaseOptionRows + static_cast<int>(optDeps.size());

    if (ev.type == K::Up || (ev.type == K::Char && ev.ch == 'k')) {
        if (optionCursor_ > 0) --optionCursor_;
        return;
    }
    if (ev.type == K::Down || (ev.type == K::Char && ev.ch == 'j')) {
        if (optionCursor_ + 1 < totalRows) ++optionCursor_;
        return;
    }

    // Parallel jobs left/right or -/+
    if (optionCursor_ == 6) {
        if (ev.type == K::Left || (ev.type == K::Char && ev.ch == '-')) {
            if (config_.parallelJobs > 1) --config_.parallelJobs;
            return;
        }
        if (ev.type == K::Right || (ev.type == K::Char && (ev.ch == '+' || ev.ch == '='))) {
            if (config_.parallelJobs < static_cast<int>(probe_.cpuCores)) ++config_.parallelJobs;
            return;
        }
    }

    if (ev.type == K::Char && (ev.ch == 'r' || ev.ch == 'R')) {
        refreshProbeAndManifest();
        toastMessage_ = "Re-probed system dependencies & PATH.";
        return;
    }

    if (ev.type == K::Char && (ev.ch == 'p' || ev.ch == 'P')) {
        if (optionCursor_ >= kBaseOptionRows) {
            const auto& dep = optDeps[static_cast<size_t>(optionCursor_ - kBaseOptionRows)];
            if (!probe_.hasDep(dep.id)) {
                openPackagePrompt(dep.id, true);
            } else {
                toastMessage_ = dep.label + " is already installed.";
            }
        } else if (!probe_.hasDep(pq::catalog::DependencyId::CxxCompiler)) {
            openPackagePrompt(pq::catalog::DependencyId::CxxCompiler, false);
        } else if (!probe_.hasDep(pq::catalog::DependencyId::CMake)) {
            openPackagePrompt(pq::catalog::DependencyId::CMake, false);
        } else {
            toastMessage_ = "Core build tools (C++ compiler & CMake) are installed.";
        }
        return;
    }

    if (ev.type == K::Enter || (ev.type == K::Char && (ev.ch == ' ' || ev.ch == 'e' || ev.ch == 'E'))) {
        if (optionCursor_ == 0) {
            modal_ = ModalKind::EditBinDir;
            modalTitle_ = "Edit Install Bin Directory";
            modalInput_ = config_.binDir;
        } else if (optionCursor_ == 1) {
            config_.addToPath = !config_.addToPath;
        } else if (optionCursor_ == 2) {
            config_.releaseBuild = !config_.releaseBuild;
        } else if (optionCursor_ == 3) {
            config_.cleanTempBuild = !config_.cleanTempBuild;
        } else if (optionCursor_ == 4) {
            config_.autoCloneMissing = !config_.autoCloneMissing;
        } else if (optionCursor_ == 5) {
            config_.runTests = !config_.runTests;
        } else if (optionCursor_ == 6) {
            config_.parallelJobs = probe_.recommendedParallelJobs();
            toastMessage_ = "Reset workers to RAM-safe auto (" + std::to_string(config_.parallelJobs) + ").";
        } else {
            const auto& dep = optDeps[static_cast<size_t>(optionCursor_ - kBaseOptionRows)];
            if (config_.enabledOptionalDeps.count(dep.id) > 0) {
                config_.enabledOptionalDeps.erase(dep.id);
                toastMessage_ = "Disabled " + dep.label;
            } else {
                if (probe_.hasDep(dep.id)) {
                    config_.enabledOptionalDeps.insert(dep.id);
                    toastMessage_ = "Enabled " + dep.label + " (installed).";
                } else {
                    // Missing package -> prompt user to install it!
                    openPackagePrompt(dep.id, true);
                }
            }
        }
    }
}

void InstallerTui::handleBuildKey(const pq::platform::KeyEvent& ev) {
    using K = pq::platform::KeyType;
    if (buildRunning_.load()) {
        if (ev.type == K::Char && (ev.ch == 'x' || ev.ch == 'X')) {
            buildCancel_.store(true);
            toastMessage_ = "Cancellation requested...";
        }
        return;
    }
    if (ev.type == K::Enter || (ev.type == K::Char && (ev.ch == 'i' || ev.ch == 'I' || ev.ch == 's' || ev.ch == 'S'))) {
        // Check if any enabled optional dependency is still missing and offer prompt first
        auto summary = pq::builder::computeInstallPlanSummary(selectedProjectVector(), probe_, config_, manifest_);
        if (!summary.missingEnabledOptionalDeps.empty()) {
            openPackagePrompt(summary.missingEnabledOptionalDeps.front(), true);
            return;
        }
        startInstallJob();
    } else if (ev.type == K::Char && (ev.ch == 'd' || ev.ch == 'D')) {
        config_.dryRun = !config_.dryRun;
        toastMessage_ = config_.dryRun ? "Dry-run mode ON (no files written)." : "Dry-run mode OFF.";
    }
}

void InstallerTui::handleInstalledKey(const pq::platform::KeyEvent& ev) {
    using K = pq::platform::KeyType;
    std::vector<std::string> ids;
    for (const auto& [id, _] : manifest_.projects) ids.push_back(id);
    int total = static_cast<int>(ids.size());

    if (ev.type == K::Up || (ev.type == K::Char && ev.ch == 'k')) {
        if (installedCursor_ > 0) --installedCursor_;
        return;
    }
    if (ev.type == K::Down || (ev.type == K::Char && ev.ch == 'j')) {
        if (installedCursor_ + 1 < total) ++installedCursor_;
        return;
    }
    if (installedCursor_ >= total && total > 0) installedCursor_ = total - 1;

    if (ev.type == K::Char) {
        if (ev.ch == 'r' || ev.ch == 'R') {
            refreshProbeAndManifest();
            toastMessage_ = "Refreshed manifest and PATH status.";
        } else if (ev.ch == 'u' && total > 0) {
            modal_ = ModalKind::ConfirmUninstallOne;
            modalTargetProject_ = ids[static_cast<size_t>(installedCursor_)];
            modalTitle_ = "Uninstall " + modalTargetProject_ + "?";
            modalBody_ = "Remove installed binaries and share assets for '" + modalTargetProject_ + "'?";
        } else if (ev.ch == 'U' && total > 0) {
            modal_ = ModalKind::ConfirmUninstallAll;
            modalTitle_ = "Uninstall ALL Installed Projects?";
            modalBody_ = "Press [y] to uninstall all & remove PATH entry, [k] to uninstall all & keep PATH, [n] to cancel.";
        } else if (ev.ch == 'p' || ev.ch == 'P') {
            if (probe_.binDirInCurrentPath || probe_.binDirInPersistentPath) {
                toastMessage_ = config_.binDir + " is already in PATH (checked before modifying).";
            } else {
                auto pr = pq::platform::ensureDirInPersistentPath(config_.binDir);
                refreshProbeAndManifest();
                toastMessage_ = pr.message;
            }
        }
    }
}

void InstallerTui::render() {
    auto sz = pq::platform::getTerminalSize();
    TerminalScreen scr(sz.cols, sz.rows, useColor_);
    scr.beginFrame();

    renderHeader(scr);

    int topRow = 4;
    int bottomRow = sz.rows - 3;
    for (int r = topRow; r <= bottomRow; ++r) {
        scr.writeLineAt(r, "", Color::Default, false);
    }

    switch (activeTab_) {
        case Tab::Projects: renderProjectsTab(scr, topRow, bottomRow); break;
        case Tab::Options: renderOptionsTab(scr, topRow, bottomRow); break;
        case Tab::Build: renderBuildTab(scr, topRow, bottomRow); break;
        case Tab::Installed: renderInstalledTab(scr, topRow, bottomRow); break;
    }

    renderFooter(scr);

    if (modal_ != ModalKind::None) {
        renderModal(scr);
    }

    scr.flush();
}

void InstallerTui::renderHeader(TerminalScreen& scr) {
    std::ostringstream top;
    top << " PrismQuanta Local Binary Installer (Zero-Dep C++17)  |  "
        << probe_.osName << "  |  "
        << (probe_.cxxCompilerName.empty() ? "No C++ compiler!" : (probe_.cxxCompilerName + " " + std::to_string(probe_.cxxMajorVersion)))
        << "  |  PkgMgr: " << probe_.packageManagerName;
    scr.writeLineAt(1, top.str(), Color::HeaderBg, true);

    scr.moveTo(2, 1);
    const char* labels[4] = {"[1] Projects", "[2] Dependencies & Options", "[3] Build & Install", "[4] Installed & Manage"};
    for (int i = 0; i < 4; ++i) {
        bool active = (static_cast<int>(activeTab_) == i);
        scr.setStyle(active ? Color::SelectedBg : Color::Accent, active);
        scr.writeText(std::string(" ") + labels[i] + " ");
        scr.resetStyle();
        scr.writeText("  ");
    }
    scr.clearToEndOfLine();
    scr.drawHorizontalRule(3, '-');
}

void InstallerTui::renderFooter(TerminalScreen& scr) {
    int rRule = scr.rows() - 2;
    scr.drawHorizontalRule(rRule, '-');

    auto summary = pq::builder::computeInstallPlanSummary(selectedProjectVector(), probe_, config_, manifest_);
    std::ostringstream status;
    if (!toastMessage_.empty()) {
        status << " " << toastMessage_;
    } else {
        status << " Selected: " << summary.selectedProjects << " proj (" << summary.totalBinaries
               << " bins) | Est: ~" << summary.estInstalledMb << " MB + ~" << summary.estPeakTempMb
               << " MB temp, " << formatDuration(summary.estSeconds)
               << " | Free: " << (probe_.freeDiskMb / 1024ULL) << "." << ((probe_.freeDiskMb % 1024ULL) * 10ULL / 1024ULL)
               << " GB disk, " << probe_.freeRamMb << " MB RAM | PATH: "
               << ((probe_.binDirInCurrentPath || probe_.binDirInPersistentPath) ? "In PATH" : (config_.addToPath ? "Will add" : "Off"));
    }
    scr.writeLineAt(scr.rows() - 1, status.str(), summary.diskInsufficient ? Color::Red : Color::Cyan, false);

    std::string keys;
    switch (activeTab_) {
        case Tab::Projects:
            keys = " [Space/Enter] Toggle  [c] Core 0-Dep  [a] All Compat  [n] None  [r] Re-probe  [i] Install  [1-4/Tab] Views  [q] Quit";
            break;
        case Tab::Options:
            keys = " [Space/Enter] Toggle/Edit  [-/+] Jobs  [p] Install Missing Pkg  [r] Re-probe  [1-4/Tab] Views  [q] Quit";
            break;
        case Tab::Build:
            keys = buildRunning_.load()
                       ? " [x / Ctrl+C] Cancel Build   (Building in background...)"
                       : " [Enter/i] Start Install  [d] Toggle Dry-Run  [1-4/Tab] Views  [q] Quit";
            break;
        case Tab::Installed:
            keys = " [u] Uninstall Selected  [U] Uninstall All  [p] Check/Add PATH  [r] Refresh  [1-4/Tab] Views  [q] Quit";
            break;
    }
    scr.writeLineAt(scr.rows(), keys, Color::Muted, false);
}

void InstallerTui::renderProjectsTab(TerminalScreen& scr, int topRow, int bottomRow) {
    const auto& projects = pq::catalog::allProjects();
    int total = static_cast<int>(projects.size());

    scr.writeLineAt(topRow,
                    " Sel  Project          OS     Status     Binaries (sorrel: glia_sorrel & lista_sorrel only)    Est",
                    Color::Accent, true);

    int detailHeight = 4;
    int listTop = topRow + 1;
    int listBottom = std::max(listTop, bottomRow - detailHeight);
    int visibleRows = listBottom - listTop + 1;

    if (projectCursor_ < projectScroll_) projectScroll_ = projectCursor_;
    if (projectCursor_ >= projectScroll_ + visibleRows) projectScroll_ = projectCursor_ - visibleRows + 1;

    for (int row = 0; row < visibleRows; ++row) {
        int idx = projectScroll_ + row;
        if (idx >= total) break;
        const auto& proj = projects[static_cast<size_t>(idx)];
        auto elig = pq::builder::evaluateProjectEligibility(proj, probe_, config_, manifest_);
        bool selected = selectedProjects_.count(proj.id) > 0;
        bool isCur = (idx == projectCursor_);

        std::string mark = !elig.selectable() ? "[-]" : (selected ? "[x]" : "[ ]");
        std::string bins = elig.activeTargets.empty() ? joinBinaries(proj.targets) : joinBinaries(elig.activeTargets);
        int binColWidth = std::max(18, scr.cols() - 48);

        std::ostringstream line;
        line << " " << mark << "  "
             << TerminalScreen::padRight(proj.id, 16) << " "
             << TerminalScreen::padRight(pq::catalog::platformBadge(proj.platform), 6) << " "
             << TerminalScreen::padRight(elig.statusBadge, 10) << " "
             << TerminalScreen::padRight(bins, binColWidth) << " "
             << formatDuration(proj.estBuildSeconds);

        Color col = Color::Default;
        if (isCur) col = Color::SelectedBg;
        else if (!elig.hostSupported) col = Color::Muted;
        else if (!elig.depsSatisfied || !elig.repoPresent) col = Color::Yellow;
        else if (elig.alreadyInstalled) col = Color::Green;

        scr.writeLineAt(listTop + row, line.str(), col, isCur);
    }

    int dRow = listBottom + 1;
    scr.drawHorizontalRule(dRow, '-');
    if (projectCursor_ >= 0 && projectCursor_ < total) {
        const auto& proj = projects[static_cast<size_t>(projectCursor_)];
        auto elig = pq::builder::evaluateProjectEligibility(proj, probe_, config_, manifest_);
        scr.writeLineAt(dRow + 1, " " + proj.displayName + " (" + proj.id + "): " + proj.summary, Color::Cyan, true);
        scr.writeLineAt(dRow + 2, " Status: " + elig.detailReason, elig.selectable() ? Color::Default : Color::Yellow, false);
        std::string extra = " Est: ~" + std::to_string(proj.estInstalledMb) + " MB installed, ~" +
                            std::to_string(proj.estTempBuildMb) + " MB temp";
        if (!elig.gatedTargetNames.empty()) {
            extra += " | Optional gated: ";
            for (size_t i = 0; i < elig.gatedTargetNames.size(); ++i) {
                if (i > 0) extra += ", ";
                extra += elig.gatedTargetNames[i];
            }
        }
        scr.writeLineAt(dRow + 3, extra, Color::Muted, false);
    }
}

void InstallerTui::renderOptionsTab(TerminalScreen& scr, int topRow, int bottomRow) {
    int r = topRow;
    scr.writeLineAt(r++, " Build & Install Settings (Enter/Space to edit or toggle):", Color::Accent, true);

    std::string pathState = (probe_.binDirInCurrentPath || probe_.binDirInPersistentPath)
                                ? "[ALREADY IN PATH - will skip]"
                                : "[not in PATH - will add]";

    std::vector<std::string> baseLines = {
        " Install bin dir:         " + config_.binDir + "  (Enter/e to edit)",
        std::string(" ") + (config_.addToPath ? "[x]" : "[ ]") + " Add to PATH:         " + pathState,
        std::string(" ") + (config_.releaseBuild ? "[x]" : "[ ]") + " Release mode (-O2):  Smaller binaries (~25-50 MB vs ~150 MB Debug)",
        std::string(" ") + (config_.cleanTempBuild ? "[x]" : "[ ]") + " Clean temp dirs:     Delete .o/build dirs per project (~100 MB peak)",
        std::string(" ") + (config_.autoCloneMissing ? "[x]" : "[ ]") + " Auto-clone repos:    Shallow-clone missing quanta_* repos via git",
        std::string(" ") + (config_.runTests ? "[x]" : "[ ]") + " Run tests:           Execute test suites before install (+5-15 min)",
        " Parallel workers:        " + std::to_string(config_.parallelJobs) +
            "  (RAM-safe auto: " + std::to_string(probe_.recommendedParallelJobs()) +
            ", CPUs: " + std::to_string(probe_.cpuCores) + ")  [-/+]"
    };

    for (int i = 0; i < kBaseOptionRows && r <= bottomRow; ++i) {
        bool cur = (optionCursor_ == i);
        scr.writeLineAt(r++, baseLines[static_cast<size_t>(i)], cur ? Color::SelectedBg : Color::Default, cur);
    }

    if (r <= bottomRow) scr.drawHorizontalRule(r++, '-');
    if (r <= bottomRow) {
        scr.writeLineAt(r++, " Optional Dependencies (Probed & Gated — Space to toggle, 'p' to install missing):", Color::Accent, true);
    }

    const auto& optDeps = pq::catalog::optionalDependencyCatalog();
    for (size_t i = 0; i < optDeps.size() && r <= bottomRow - 2; ++i) {
        const auto& dep = optDeps[i];
        int rowIdx = kBaseOptionRows + static_cast<int>(i);
        bool cur = (optionCursor_ == rowIdx);
        bool enabled = config_.enabledOptionalDeps.count(dep.id) > 0;
        bool installed = probe_.hasDep(dep.id);

        std::ostringstream line;
        line << " " << (enabled ? "[x]" : "[ ]") << " "
             << TerminalScreen::padRight(dep.label, 30) << " "
             << TerminalScreen::padRight(installed ? "[INSTALLED]" : "[MISSING]", 12) << " "
             << TerminalScreen::padRight("~" + std::to_string(dep.estDiskMb) + " MB", 9) << " "
             << dep.description;

        Color col = cur ? Color::SelectedBg : (dep.heavyWarning ? Color::Red : (installed ? Color::Green : Color::Yellow));
        scr.writeLineAt(r++, line.str(), col, cur);
    }

    if (r <= bottomRow) {
        scr.drawHorizontalRule(bottomRow - 1, '-');
        if (optionCursor_ >= kBaseOptionRows) {
            const auto& dep = optDeps[static_cast<size_t>(optionCursor_ - kBaseOptionRows)];
            const auto* st = probe_.depStatus(dep.id);
            std::string info = " Probe: " + (st ? st->detail : "");
            if (st && !st->installed && !st->installCommand.empty()) {
                info += " | Press [p] to run: " + st->installCommand;
            }
            scr.writeLineAt(bottomRow, info, Color::Cyan, false);
        } else {
            scr.writeLineAt(bottomRow, " Workspace root: " + probe_.workspaceRoot + " | Manifest: " +
                                           pq::builder::defaultManifestPath(config_.quantaHome),
                            Color::Muted, false);
        }
    }
}

void InstallerTui::renderBuildTab(TerminalScreen& scr, int topRow, int bottomRow) {
    int r = topRow;
    bool active = buildRunning_.load();

    std::lock_guard<std::mutex> lk(buildMutex_);
    if (!active && !buildCompleted_) {
        auto ids = selectedProjectVector();
        auto summary = pq::builder::computeInstallPlanSummary(ids, probe_, config_, manifest_);
        scr.writeLineAt(r++, " Pre-Flight Install Summary — Press [Enter] or [i] to Start:", Color::Accent, true);
        scr.writeLineAt(r++, "   Install directory:   " + config_.binDir, Color::Default, false);
        scr.writeLineAt(r++, "   PATH action:         " +
                                 std::string(!config_.addToPath ? "Disabled"
                                             : ((probe_.binDirInCurrentPath || probe_.binDirInPersistentPath)
                                                    ? "Already in PATH (checked — no changes needed)"
                                                    : "Will add to persistent PATH")),
                        Color::Default, false);
        scr.writeLineAt(r++, "   Selected projects:   " + std::to_string(summary.selectedProjects) +
                                 " (" + std::to_string(summary.totalBinaries) + " binaries) | Workers: " +
                                 std::to_string(config_.parallelJobs) + " | Mode: " +
                                 (config_.releaseBuild ? "Release -O2" : "Debug -g") +
                                 (config_.dryRun ? " [DRY-RUN]" : ""),
                        Color::Default, false);
        scr.writeLineAt(r++, "   Estimated disk/time: ~" + std::to_string(summary.estInstalledMb) + " MB installed, ~" +
                                 std::to_string(summary.estPeakTempMb) + " MB peak temp, ~" +
                                 std::to_string(summary.estRuntimeDepsMb) + " MB optional runtimes | " +
                                 formatDuration(summary.estSeconds),
                        Color::Cyan, false);
        if (summary.hasHeavyMlWarning) {
            scr.writeLineAt(r++, "   WARNING: Heavy ML stack enabled (3-10 GB download/install)!", Color::Red, true);
        }
        if (summary.diskInsufficient) {
            scr.writeLineAt(r++, "   ERROR: Estimated disk exceeds available free disk space!", Color::Red, true);
        }
        if (!summary.missingEnabledOptionalDeps.empty()) {
            scr.writeLineAt(r++, "   NOTE: Missing enabled package(s) — pressing Enter will prompt to install them.", Color::Yellow, true);
        }
        if (r <= bottomRow) scr.drawHorizontalRule(r++, '-');
        scr.writeLineAt(r++, " Queued Projects:", Color::Accent, false);
        for (const auto& id : ids) {
            if (r > bottomRow) break;
            const auto* proj = pq::catalog::findProjectById(id);
            if (!proj) continue;
            auto elig = pq::builder::evaluateProjectEligibility(*proj, probe_, config_, manifest_);
            scr.writeLineAt(r++, "   - " + TerminalScreen::padRight(id, 18) + " -> " + joinBinaries(elig.activeTargets),
                            Color::Default, false);
        }
        return;
    }

    // Active or completed build view
    if (active) {
        scr.writeLineAt(r++, " Building & Installing Selected Projects... (Press 'x' to cancel)", Color::Yellow, true);
    } else {
        std::ostringstream doneHdr;
        doneHdr << " Install Complete — Succeeded: " << lastReport_.succeeded
                << " | Failed: " << lastReport_.failed
                << " | Skipped: " << lastReport_.skipped
                << (lastReport_.cancelled ? " (CANCELLED)" : "");
        scr.writeLineAt(r++, doneHdr.str(), lastReport_.failed > 0 ? Color::Red : Color::Green, true);
        if (!lastReport_.pathResult.message.empty()) {
            scr.writeLineAt(r++, " PATH: " + lastReport_.pathResult.message, Color::Cyan, false);
        }
        scr.writeLineAt(r++, " Log:  " + lastReport_.logFilePath, Color::Muted, false);
    }

    int avail = bottomRow - r + 1;
    int projPaneHeight = std::max(4, std::min(static_cast<int>(liveOrder_.size()), avail / 2));

    for (int i = 0; i < projPaneHeight && i < static_cast<int>(liveOrder_.size()) && r <= bottomRow; ++i) {
        const auto& pid = liveOrder_[static_cast<size_t>(i)];
        auto ph = livePhases_[pid];
        const auto& note = liveNotes_[pid];
        Color col = Color::Default;
        if (ph == pq::builder::BuildPhase::Installed) col = Color::Green;
        else if (ph == pq::builder::BuildPhase::Failed) col = Color::Red;
        else if (ph == pq::builder::BuildPhase::Building || ph == pq::builder::BuildPhase::Installing) col = Color::Cyan;
        else if (ph == pq::builder::BuildPhase::Skipped || ph == pq::builder::BuildPhase::Cancelled) col = Color::Yellow;

        scr.writeLineAt(r++, "  " + TerminalScreen::padRight(pq::builder::buildPhaseName(ph), 11) +
                                 TerminalScreen::padRight(pid, 18) + " " + note,
                        col, false);
    }

    if (r <= bottomRow) scr.drawHorizontalRule(r++, '-');
    int logLines = bottomRow - r + 1;
    if (logLines > 0) {
        int start = std::max(0, static_cast<int>(liveLogs_.size()) - logLines);
        for (int i = start; i < static_cast<int>(liveLogs_.size()) && r <= bottomRow; ++i) {
            scr.writeLineAt(r++, " " + liveLogs_[static_cast<size_t>(i)], Color::Muted, false);
        }
    }
}

void InstallerTui::renderInstalledTab(TerminalScreen& scr, int topRow, int bottomRow) {
    int r = topRow;
    scr.writeLineAt(r++, " Installed Quanta Projects (" + config_.binDir + "):", Color::Accent, true);
    scr.writeLineAt(r++, " PATH status: " +
                             std::string(probe_.binDirInCurrentPath ? "Active in current PATH"
                                         : (probe_.binDirInPersistentPath ? "Configured in persistent PATH (open a fresh shell)"
                                                                          : "Not in PATH (press 'p' to add)")),
                    (probe_.binDirInCurrentPath || probe_.binDirInPersistentPath) ? Color::Green : Color::Yellow, false);
    scr.drawHorizontalRule(r++, '-');

    if (manifest_.projects.empty()) {
        scr.writeLineAt(r++, " No projects recorded in " + pq::builder::defaultManifestPath(config_.quantaHome) + ".", Color::Muted, false);
        scr.writeLineAt(r++, " Switch to [1] Projects and press [i] to build and install.", Color::Default, false);
        return;
    }

    int idx = 0;
    std::error_code ec;
    fs::path binDir(manifest_.binDir.empty() ? config_.binDir : manifest_.binDir);
    for (const auto& [id, rec] : manifest_.projects) {
        if (r > bottomRow) break;
        bool cur = (idx == installedCursor_);
        int present = 0;
        std::ostringstream bins;
        for (size_t i = 0; i < rec.binaries.size(); ++i) {
            if (i > 0) bins << ", ";
            bins << rec.binaries[i];
            if (fs::exists(binDir / rec.binaries[i], ec)) ++present;
        }
        std::string health = (present == static_cast<int>(rec.binaries.size())) ? "[OK]" : "[PARTIAL]";
        std::ostringstream line;
        line << " " << TerminalScreen::padRight(id, 18) << " "
             << TerminalScreen::padRight(health, 10) << " "
             << TerminalScreen::padRight(rec.installedAt, 20) << " "
             << bins.str();
        scr.writeLineAt(r++, line.str(), cur ? Color::SelectedBg : (present == static_cast<int>(rec.binaries.size()) ? Color::Green : Color::Yellow), cur);
        ++idx;
    }
}

void InstallerTui::renderModal(TerminalScreen& scr) {
    int boxW = std::min(scr.cols() - 6, 86);
    if (boxW < 42) boxW = scr.cols() - 2;

    std::vector<std::string> lines;
    std::istringstream iss(modalBody_);
    std::string l;
    while (std::getline(iss, l)) {
        lines.push_back(l);
    }
    if (modal_ == ModalKind::EditBinDir) {
        lines.push_back("Path: " + modalInput_ + "_");
        lines.push_back("[Enter] Save   [Esc] Cancel");
    } else if (modal_ == ModalKind::PackageInstallPrompt) {
        lines.push_back("");
        if (!modalCommand_.empty()) {
            lines.push_back("[y] Run install command now   [s] Skip (keep gated)   [c/Esc] Cancel");
        } else {
            lines.push_back("[s] Enable toggle anyway   [c/Esc] Cancel");
        }
    } else if (modal_ == ModalKind::ConfirmUninstallOne) {
        lines.push_back("");
        lines.push_back("[y] Confirm Uninstall   [n/Esc] Cancel");
    } else if (modal_ == ModalKind::InfoMessage) {
        lines.push_back("");
        lines.push_back("[Enter/Esc] Close");
    }

    int boxH = static_cast<int>(lines.size()) + 4;
    int startRow = std::max(3, (scr.rows() - boxH) / 2);
    int startCol = std::max(2, (scr.cols() - boxW) / 2);

    auto drawRow = [&](int row, const std::string& content, Color col, bool bold) {
        scr.moveTo(row, startCol);
        scr.setStyle(col, bold);
        scr.writeText("| " + TerminalScreen::padRight(content, boxW - 4) + " |");
        scr.resetStyle();
    };

    scr.moveTo(startRow, startCol);
    scr.setStyle(Color::HeaderBg, true);
    scr.writeText("+" + std::string(static_cast<size_t>(boxW - 2), '=') + "+");
    scr.resetStyle();

    drawRow(startRow + 1, modalTitle_, Color::HeaderBg, true);

    for (size_t i = 0; i < lines.size(); ++i) {
        drawRow(startRow + 2 + static_cast<int>(i), lines[i], Color::Default, false);
    }

    scr.moveTo(startRow + 2 + static_cast<int>(lines.size()), startCol);
    scr.setStyle(Color::HeaderBg, true);
    scr.writeText("+" + std::string(static_cast<size_t>(boxW - 2), '=') + "+");
    scr.resetStyle();
}

} // namespace pq::tui
