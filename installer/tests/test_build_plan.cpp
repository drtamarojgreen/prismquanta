#include "test_harness.h"
#include "builder/BuildEngine.h"
#include "probe/SystemProbe.h"

void runBuildPlanTests() {
    using namespace pq::builder;
    using namespace pq::catalog;
    using namespace pq::probe;

    // RAM-safe parallel worker bounds
    CHECK_EQ(computeSafeParallelJobs(8, 1000), 1);  // Low RAM laptop -> 1 worker
    CHECK_EQ(computeSafeParallelJobs(8, 1300), 2);
    CHECK_EQ(computeSafeParallelJobs(8, 8192), 4);  // Capped at 4
    CHECK_EQ(computeSafeParallelJobs(2, 8192), 2);

    // Build synthetic Linux probe
    SystemProbeResult linuxProbe;
    linuxProbe.os = pq::platform::HostOs::Linux;
    linuxProbe.cpuCores = 4;
    linuxProbe.freeRamMb = 4096;
    linuxProbe.freeDiskMb = 10000;
    linuxProbe.workspaceRoot = "/workspace";
    linuxProbe.binDir = "/home/u/.quanta/bin";
    linuxProbe.deps[DependencyId::CxxCompiler] = {true, "g++ 13", "", ""};
    linuxProbe.deps[DependencyId::Cxx20Compiler] = {true, "g++ 13", "", ""};
    linuxProbe.deps[DependencyId::CMake] = {true, "cmake", "", ""};
    linuxProbe.deps[DependencyId::Make] = {true, "make", "", ""};
    linuxProbe.deps[DependencyId::LibPq] = {false, "missing", "sudo apt-get install -y libpq-dev", ""};
    linuxProbe.deps[DependencyId::OpenSslCurlIcal] = {false, "missing", "", ""};
    for (const auto& p : allProjects()) linuxProbe.repoExists[p.id] = true;

    InstallConfig cfg;
    cfg.binDir = linuxProbe.binDir;
    cfg.quantaHome = "/home/u/.quanta";
    cfg.parallelJobs = 2;
    InstallManifest emptyManifest;

    // On Linux: quanta_pie is WIN ONLY
    auto pieElig = evaluateProjectEligibility(*findProjectById("quanta_pie"), linuxProbe, cfg, emptyManifest);
    CHECK(!pieElig.selectable());
    CHECK_EQ(pieElig.statusBadge, "WIN ONLY");

    // On Linux without libpq: quanta_lista is READY with quantalista + lista_sorrel (2 active), tui/bridge gated (2 gated)
    auto listaElig = evaluateProjectEligibility(*findProjectById("quanta_lista"), linuxProbe, cfg, emptyManifest);
    CHECK(listaElig.selectable());
    CHECK_EQ(listaElig.activeTargets.size(), static_cast<size_t>(2));
    CHECK_EQ(listaElig.gatedTargetNames.size(), static_cast<size_t>(2));

    // When libpq is both installed AND toggled on, all 4 quanta_lista targets unlock
    linuxProbe.deps[DependencyId::LibPq].installed = true;
    cfg.enabledOptionalDeps.insert(DependencyId::LibPq);
    auto listaUnlocked = evaluateProjectEligibility(*findProjectById("quanta_lista"), linuxProbe, cfg, emptyManifest);
    CHECK_EQ(listaUnlocked.activeTargets.size(), static_cast<size_t>(4));
    CHECK(listaUnlocked.gatedTargetNames.empty());

    // quanta_serene still gated because OpenSslCurlIcal is missing
    auto sereneGated = evaluateProjectEligibility(*findProjectById("quanta_serene"), linuxProbe, cfg, emptyManifest);
    CHECK(!sereneGated.selectable());
    CHECK_EQ(sereneGated.statusBadge, "GATED");

    // On Windows (native only, no WSL): quanta_lista and quanta_sensa are LINUX ONLY
    SystemProbeResult winProbe = linuxProbe;
    winProbe.os = pq::platform::HostOs::Windows;
    auto listaWin = evaluateProjectEligibility(*findProjectById("quanta_lista"), winProbe, cfg, emptyManifest);
    CHECK(!listaWin.selectable());
    CHECK_EQ(listaWin.statusBadge, "LINUX ONLY");
    auto sensaWin = evaluateProjectEligibility(*findProjectById("quanta_sensa"), winProbe, cfg, emptyManifest);
    CHECK(!sensaWin.selectable());
    CHECK_EQ(sensaWin.statusBadge, "LINUX ONLY");
    auto pieWin = evaluateProjectEligibility(*findProjectById("quanta_pie"), winProbe, cfg, emptyManifest);
    CHECK(pieWin.selectable());

    // Package manager command generation
    CHECK(!packageInstallCommandFor(DependencyId::LibPq, PackageManager::Apt, pq::platform::HostOs::Linux).empty());
    CHECK(!packageInstallCommandFor(DependencyId::LibPq, PackageManager::Dnf, pq::platform::HostOs::Linux).empty());
    CHECK(!packageInstallCommandFor(DependencyId::LibPq, PackageManager::Winget, pq::platform::HostOs::Windows).empty());
}
