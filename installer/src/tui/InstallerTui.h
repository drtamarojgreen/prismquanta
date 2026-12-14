#pragma once

#include "builder/BuildEngine.h"
#include "builder/Manifest.h"
#include "probe/SystemProbe.h"
#include "tui/TerminalScreen.h"

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace pq::tui {

class InstallerTui {
public:
    InstallerTui(pq::builder::InstallConfig config, pq::probe::SystemProbeResult probe);
    ~InstallerTui();

    int run();

private:
    enum class Tab { Projects = 0, Options = 1, Build = 2, Installed = 3 };

    enum class ModalKind {
        None,
        PackageInstallPrompt,
        EditBinDir,
        ConfirmUninstallOne,
        ConfirmUninstallAll,
        InfoMessage
    };

    pq::builder::InstallConfig config_;
    pq::probe::SystemProbeResult probe_;
    pq::builder::InstallManifest manifest_;

    Tab activeTab_ = Tab::Projects;
    bool running_ = true;
    bool useColor_ = true;

    // Selection & scroll cursors
    std::set<std::string> selectedProjects_;
    int projectCursor_ = 0;
    int projectScroll_ = 0;
    int optionCursor_ = 0;
    int installedCursor_ = 0;

    // Modal state
    ModalKind modal_ = ModalKind::None;
    pq::catalog::DependencyId modalDep_ = pq::catalog::DependencyId::None;
    bool modalEnableDepOnSuccess_ = false;
    std::string modalTitle_;
    std::string modalBody_;
    std::string modalCommand_;
    std::string modalInput_;
    std::string modalTargetProject_;
    std::string toastMessage_;

    // Background build state
    std::mutex buildMutex_;
    std::thread buildThread_;
    std::atomic<bool> buildRunning_{false};
    std::atomic<bool> buildCancel_{false};
    bool buildCompleted_ = false;
    std::map<std::string, pq::builder::BuildPhase> livePhases_;
    std::map<std::string, std::string> liveNotes_;
    std::vector<std::string> liveOrder_;
    std::deque<std::string> liveLogs_;
    pq::builder::InstallRunReport lastReport_;

    // Lifecycle helpers
    void refreshProbeAndManifest();
    void applyPresetCoreZeroDep();
    void applyPresetAllCompatible();
    std::vector<std::string> selectedProjectVector() const;

    // Build thread control
    void startInstallJob();
    void joinBuildThreadIfDone();

    // Package install interactive prompt
    void openPackagePrompt(pq::catalog::DependencyId dep, bool enableOnSuccess);
    void executePackageInstall(pq::platform::TerminalGuard& guard);

    // Input handlers
    void handleKey(const pq::platform::KeyEvent& ev, pq::platform::TerminalGuard& guard);
    void handleModalKey(const pq::platform::KeyEvent& ev, pq::platform::TerminalGuard& guard);
    void handleProjectsKey(const pq::platform::KeyEvent& ev);
    void handleOptionsKey(const pq::platform::KeyEvent& ev);
    void handleBuildKey(const pq::platform::KeyEvent& ev);
    void handleInstalledKey(const pq::platform::KeyEvent& ev);

    // Rendering
    void render();
    void renderHeader(TerminalScreen& scr);
    void renderFooter(TerminalScreen& scr);
    void renderProjectsTab(TerminalScreen& scr, int topRow, int bottomRow);
    void renderOptionsTab(TerminalScreen& scr, int topRow, int bottomRow);
    void renderBuildTab(TerminalScreen& scr, int topRow, int bottomRow);
    void renderInstalledTab(TerminalScreen& scr, int topRow, int bottomRow);
    void renderModal(TerminalScreen& scr);
};

} // namespace pq::tui
