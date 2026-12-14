#include "builder/BuildEngine.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace pq::builder {

namespace {

std::string currentIsoTimestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%dT%H:%M:%S");
    return oss.str();
}

std::string currentFileStamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y%m%d_%H%M%S");
    return oss.str();
}

bool endsWith(const std::string& str, const std::string& suffix) {
    if (suffix.size() > str.size()) return false;
    return str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool copyFileWithExecPerms(const fs::path& src, const fs::path& dst, std::string& err) {
    std::error_code ec;
    if (dst.has_parent_path()) {
        fs::create_directories(dst.parent_path(), ec);
    }
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        err = "Copy failed (" + src.string() + " -> " + dst.string() + "): " + ec.message();
        return false;
    }
#ifndef _WIN32
    fs::permissions(dst,
                    fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec |
                        fs::perms::group_read | fs::perms::group_exec |
                        fs::perms::others_read | fs::perms::others_exec,
                    fs::perm_options::replace,
                    ec);
#endif
    return true;
}

fs::path locateBuiltExecutable(const fs::path& buildDir,
                               const std::string& builtRelPath,
                               const std::string& targetName) {
    const std::string ext = pq::platform::exeExtension();
    std::error_code ec;

    std::vector<fs::path> candidates;
    if (!builtRelPath.empty()) {
        candidates.push_back(buildDir / (builtRelPath + ext));
        candidates.push_back(buildDir / builtRelPath);
    }
    candidates.push_back(buildDir / (targetName + ext));
    candidates.push_back(buildDir / "Release" / (targetName + ext));
    candidates.push_back(buildDir / "Debug" / (targetName + ext));
    candidates.push_back(buildDir / "bin" / (targetName + ext));

    for (const auto& c : candidates) {
        if (fs::is_regular_file(c, ec)) {
            return c;
        }
    }

    // Secondary recursive scan inside buildDir
    const std::string expectedFile = targetName + ext;
    for (const auto& entry : fs::recursive_directory_iterator(buildDir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::string fname = entry.path().filename().string();
        if (fname == expectedFile || fname == targetName) {
            return entry.path();
        }
    }
    return {};
}

} // namespace

std::string buildPhaseName(BuildPhase phase) {
    switch (phase) {
        case BuildPhase::Queued: return "QUEUED";
        case BuildPhase::Building: return "BUILDING";
        case BuildPhase::Testing: return "TESTING";
        case BuildPhase::Installing: return "INSTALLING";
        case BuildPhase::Installed: return "INSTALLED";
        case BuildPhase::Skipped: return "SKIPPED";
        case BuildPhase::Failed: return "FAILED";
        case BuildPhase::Cancelled: return "CANCELLED";
    }
    return "UNKNOWN";
}

std::vector<std::string> resolveSourcePatterns(const std::string& repoDir,
                                               const std::vector<std::string>& patterns) {
    std::vector<std::string> resolved;
    std::set<std::string> seen;
    std::error_code ec;

    for (const auto& pat : patterns) {
        if (pat.rfind("glob:", 0) == 0) {
            std::string body = pat.substr(5);
            size_t starPos = body.find('*');
            std::string dirPart;
            std::string extPart;
            if (starPos != std::string::npos) {
                size_t slashPos = body.rfind('/', starPos);
                if (slashPos != std::string::npos) {
                    dirPart = body.substr(0, slashPos);
                }
                extPart = body.substr(starPos + 1);
            } else {
                dirPart = body;
            }
            fs::path searchDir = dirPart.empty() ? fs::path(repoDir) : (fs::path(repoDir) / dirPart);
            if (!fs::is_directory(searchDir, ec)) continue;
            std::vector<std::string> matched;
            for (const auto& entry : fs::directory_iterator(searchDir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::string fname = entry.path().filename().string();
                if (extPart.empty() || endsWith(fname, extPart)) {
                    std::string rel = fs::relative(entry.path(), repoDir, ec).generic_string();
                    if (!rel.empty()) matched.push_back(rel);
                }
            }
            std::sort(matched.begin(), matched.end());
            for (const auto& m : matched) {
                if (seen.insert(m).second) resolved.push_back(m);
            }
        } else {
            fs::path p = fs::path(repoDir) / pat;
            if (fs::is_regular_file(p, ec)) {
                std::string norm = fs::path(pat).generic_string();
                if (seen.insert(norm).second) resolved.push_back(norm);
            }
        }
    }
    return resolved;
}

ProjectEligibility evaluateProjectEligibility(const pq::catalog::ProjectSpec& proj,
                                              const pq::probe::SystemProbeResult& probe,
                                              const InstallConfig& config,
                                              const InstallManifest& manifest) {
    using D = pq::catalog::DependencyId;
    ProjectEligibility e;
    e.hostSupported = pq::catalog::isProjectSupportedOnHost(proj, probe.os);
    auto repoIt = probe.repoExists.find(proj.id);
    e.repoPresent = (repoIt != probe.repoExists.end() && repoIt->second);
    e.alreadyInstalled = manifest.hasProject(proj.id);

    if (!e.hostSupported) {
        if (proj.platform == pq::catalog::PlatformSupport::WindowsOnly) {
            e.statusBadge = "WIN ONLY";
            e.detailReason = "Requires Windows Win32 console APIs (not buildable on Linux).";
        } else {
            e.statusBadge = "LINUX ONLY";
            e.detailReason = "Requires Linux/POSIX headers (not supported on native Windows).";
        }
        return e;
    }

    if (!e.repoPresent) {
        if (config.autoCloneMissing && !probe.gitPath.empty() && !proj.repoUrl.empty()) {
            e.willClone = true;
        } else {
            e.statusBadge = "NO REPO";
            e.detailReason = "Directory '" + proj.id + "' not found under " + probe.workspaceRoot;
            return e;
        }
    }

    // Check required project dependencies (including optional-gated project deps like libpq/openssl for quanta_serene)
    for (D dep : proj.requiredDeps) {
        bool isOptionalCategory = (dep == D::LibPq || dep == D::OpenSslCurlIcal || dep == D::Qt5 ||
                                   dep == D::Python || dep == D::PythonMlHeavy || dep == D::NodeJs || dep == D::RLang);
        bool enabled = !isOptionalCategory || (config.enabledOptionalDeps.count(dep) > 0);
        if (!probe.hasDep(dep) || !enabled) {
            e.missingRequiredDeps.push_back(dep);
        }
    }
    e.depsSatisfied = e.missingRequiredDeps.empty();

    // Filter targets based on host OS & optional dependency gates
    for (const auto& t : proj.targets) {
        if (!pq::catalog::isTargetSupportedOnHost(t, probe.os)) continue;
        if (t.optionalGate != D::None) {
            bool enabled = config.enabledOptionalDeps.count(t.optionalGate) > 0;
            bool installed = probe.hasDep(t.optionalGate);
            if (!enabled || !installed) {
                e.gatedTargetNames.push_back(t.installName + " (needs " + pq::catalog::dependencyName(t.optionalGate) + ")");
                continue;
            }
        }
        e.activeTargets.push_back(t);
    }

    if (!e.depsSatisfied) {
        e.statusBadge = "GATED";
        std::ostringstream oss;
        oss << "Requires: ";
        for (size_t i = 0; i < e.missingRequiredDeps.size(); ++i) {
            if (i > 0) oss << ", ";
            D dep = e.missingRequiredDeps[i];
            oss << pq::catalog::dependencyName(dep);
            if (!probe.hasDep(dep)) oss << " [missing]";
            else oss << " [toggle off]";
        }
        e.detailReason = oss.str();
        return e;
    }

    if (e.activeTargets.empty()) {
        e.statusBadge = "NO TARGETS";
        e.detailReason = "No buildable targets active for current options.";
        return e;
    }

    if (e.alreadyInstalled) {
        e.statusBadge = "INSTALLED";
    } else if (e.willClone) {
        e.statusBadge = "WILL CLONE";
    } else {
        e.statusBadge = "READY";
    }
    e.detailReason = e.willClone
                         ? ("Will shallow-clone from " + proj.repoUrl + ". " + proj.notes)
                         : proj.notes;
    return e;
}

PlanSummary computeInstallPlanSummary(const std::vector<std::string>& selectedIds,
                                      const pq::probe::SystemProbeResult& probe,
                                      const InstallConfig& config,
                                      const InstallManifest& manifest) {
    PlanSummary s;
    int seqSeconds = 0;
    int maxTempMb = 0;
    int sumTempMb = 0;
    std::set<pq::catalog::DependencyId> seenMissingOpt;

    for (const auto& dep : config.enabledOptionalDeps) {
        if (!probe.hasDep(dep) && seenMissingOpt.insert(dep).second) {
            s.missingEnabledOptionalDeps.push_back(dep);
        }
    }

    for (const auto& id : selectedIds) {
        const auto* proj = pq::catalog::findProjectById(id);
        if (!proj) continue;
        auto elig = evaluateProjectEligibility(*proj, probe, config, manifest);
        if (!elig.selectable()) continue;

        ++s.selectedProjects;
        s.totalBinaries += static_cast<int>(elig.activeTargets.size());
        int instMb = config.releaseBuild ? proj->estInstalledMb : (proj->estInstalledMb * 3);
        int tmpMb = config.releaseBuild ? proj->estTempBuildMb : (proj->estTempBuildMb * 2);
        s.estInstalledMb += instMb;
        sumTempMb += tmpMb;
        if (tmpMb > maxTempMb) maxTempMb = tmpMb;

        int projSec = proj->estBuildSeconds;
        if (probe.os == pq::platform::HostOs::Windows) {
            projSec = static_cast<int>(projSec * 1.35);
        }
        if (config.runTests) {
            projSec = static_cast<int>(projSec * 2.5);
        }
        seqSeconds += projSec;

        for (const auto& rt : proj->optionalRuntimes) {
            if (config.enabledOptionalDeps.count(rt.gate) > 0 && probe.hasDep(rt.gate)) {
                s.estRuntimeDepsMb += rt.estDiskMb;
                if (rt.heavyDiskWarning) s.hasHeavyMlWarning = true;
            }
        }
    }

    int workers = std::max(1, config.parallelJobs);
    s.estPeakTempMb = config.cleanTempBuild ? (maxTempMb * std::min(workers, std::max(1, s.selectedProjects))) : sumTempMb;
    s.estSeconds = (s.selectedProjects > 0) ? std::max(2, seqSeconds / std::min(workers, std::max(1, s.selectedProjects))) : 0;

    uint64_t totalNeededMb = static_cast<uint64_t>(s.estInstalledMb + s.estPeakTempMb + s.estRuntimeDepsMb);
    if (probe.freeDiskMb > 0 && totalNeededMb + 256ULL > probe.freeDiskMb) {
        s.diskInsufficient = true;
    }
    return s;
}

namespace {

bool buildAndInstallSingleProject(const pq::catalog::ProjectSpec& proj,
                                  const ProjectEligibility& elig,
                                  const pq::probe::SystemProbeResult& probe,
                                  const InstallConfig& config,
                                  ProjectBuildOutcome& out,
                                  InstalledProjectRecord& outRecord,
                                  const std::function<void(const std::string&)>& logLine,
                                  const std::function<void(BuildPhase, const std::string&)>& setStatus,
                                  std::atomic<bool>* cancelFlag) {
    using namespace pq::platform;
    using M = pq::catalog::BuildMethod;

    const auto startTime = std::chrono::steady_clock::now();
    auto finishTimer = [&]() {
        auto endTime = std::chrono::steady_clock::now();
        out.elapsedSec = std::chrono::duration<double>(endTime - startTime).count();
    };

    const fs::path repoDir = fs::path(probe.workspaceRoot) / proj.id;
    const fs::path tempRoot = fs::path(config.quantaHome) / "tmp_build" / proj.id;
    const fs::path binDir(config.binDir);
    const fs::path shareDir = fs::path(config.quantaHome) / "share" / proj.id;
    const std::string ext = exeExtension();
    const std::string cxx = probe.cxxCompilerPath.empty() ? "g++" : probe.cxxCompilerPath;
    const std::string optFlag = config.releaseBuild ? "-O2" : "-g";

    std::error_code ec;
    if (!config.dryRun) {
        fs::remove_all(tempRoot, ec);
        fs::create_directories(tempRoot, ec);
        fs::create_directories(binDir, ec);
    }

    auto cleanupTemp = [&]() {
        if (config.cleanTempBuild && !config.dryRun) {
            std::error_code cec;
            fs::remove_all(tempRoot, cec);
        }
    };

    setStatus(BuildPhase::Building, "Preparing " + proj.displayName + "...");
    logLine("=== [" + proj.id + "] Starting build (" + proj.displayName + ") ===");

    auto runStep = [&](const std::string& cmd, const std::string& workDir) -> bool {
        logLine("[" + proj.id + "] $ " + cmd);
        if (config.dryRun) {
            return true;
        }
        auto res = runCommand(
            cmd,
            workDir,
            [&](const std::string& l) { logLine("[" + proj.id + "] " + l); },
            cancelFlag);
        if (res.cancelled) {
            out.phase = BuildPhase::Cancelled;
            out.message = "Cancelled by user.";
            return false;
        }
        if (res.exitCode != 0) {
            out.phase = BuildPhase::Failed;
            out.message = "Command failed (exit " + std::to_string(res.exitCode) + ").";
            return false;
        }
        return true;
    };

    if (!fs::is_directory(repoDir, ec)) {
        if (!config.autoCloneMissing || proj.repoUrl.empty()) {
            out.phase = BuildPhase::Failed;
            out.message = "Repository directory missing and auto-clone disabled.";
            cleanupTemp();
            finishTimer();
            return false;
        }
        if (!config.dryRun) {
            fs::create_directories(fs::path(probe.workspaceRoot), ec);
        }
        setStatus(BuildPhase::Building, "Cloning " + proj.id + "...");
        const std::string gitBin = probe.gitPath.empty() ? "git" : probe.gitPath;
        const std::string cloneCmd = quoteShellArg(gitBin) + " clone --depth 1 " +
                                     quoteShellArg(proj.repoUrl) + " " +
                                     quoteShellArg(repoDir.string());
        if (!runStep(cloneCmd, config.dryRun ? "" : probe.workspaceRoot)) {
            cleanupTemp();
            finishTimer();
            return false;
        }
        if (config.dryRun) {
            for (const auto& t : elig.activeTargets) {
                std::string binFileName = t.installName + ext;
                logLine("[" + proj.id + "] (dry-run) build and install " + binFileName + " -> " + (binDir / binFileName).string());
                outRecord.binaries.push_back(binFileName);
                out.installedBinaries.push_back(binFileName);
            }
            outRecord.projectId = proj.id;
            outRecord.installedAt = currentIsoTimestamp();
            finishTimer();
            out.phase = BuildPhase::Installed;
            out.message = "Dry-run clone and install planned.";
            setStatus(BuildPhase::Installed, out.message);
            return true;
        }
    }

    setStatus(BuildPhase::Building, "Compiling " + proj.displayName + "...");

    std::vector<std::pair<std::string, fs::path>> builtBinaries; // (installName, builtPath)

    if (proj.buildMethod == M::DirectCompile) {
        for (const auto& t : elig.activeTargets) {
            auto srcs = resolveSourcePatterns(repoDir.string(), t.sourceFiles);
            if (srcs.empty()) {
                out.phase = BuildPhase::Failed;
                out.message = "No source files resolved for target " + t.installName;
                cleanupTemp();
                finishTimer();
                return false;
            }
            fs::path outBin = tempRoot / (t.installName + ext);
            std::ostringstream cmd;
            cmd << quoteShellArg(cxx) << " -std=c++" << proj.cppStd << " " << optFlag;
            for (const auto& inc : t.includeDirs) {
                cmd << " -I" << quoteShellArg((repoDir / inc).string());
            }
            if (t.optionalGate == pq::catalog::DependencyId::LibPq && !probe.pgIncludeDir.empty()) {
                cmd << " -I" << quoteShellArg(probe.pgIncludeDir);
            }
            for (const auto& s : srcs) {
                cmd << " " << quoteShellArg((repoDir / s).string());
            }
            cmd << " -o " << quoteShellArg(outBin.string());
            const auto& libs = (probe.os == HostOs::Windows) ? t.linkLibsWindows : t.linkLibsLinux;
            for (const auto& l : libs) {
                cmd << " " << l;
            }
            if (!runStep(cmd.str(), repoDir.string())) {
                cleanupTemp();
                finishTimer();
                return false;
            }
            builtBinaries.push_back({t.installName, outBin});
        }
    } else if (proj.buildMethod == M::SharedObjectsCompile) {
        fs::path objDir = tempRoot / "obj";
        if (!config.dryRun) fs::create_directories(objDir, ec);
        auto sharedSrcs = resolveSourcePatterns(repoDir.string(), proj.sharedSources);
        std::vector<fs::path> sharedObjs;

        for (size_t i = 0; i < sharedSrcs.size(); ++i) {
            fs::path objPath = objDir / ("shared_" + std::to_string(i) + ".o");
            std::ostringstream cmd;
            cmd << quoteShellArg(cxx) << " -std=c++" << proj.cppStd << " " << optFlag;
            for (const auto& inc : proj.sharedIncludeDirs) {
                cmd << " -I" << quoteShellArg((repoDir / inc).string());
            }
            cmd << " -c " << quoteShellArg((repoDir / sharedSrcs[i]).string())
                << " -o " << quoteShellArg(objPath.string());
            if (!runStep(cmd.str(), repoDir.string())) {
                cleanupTemp();
                finishTimer();
                return false;
            }
            sharedObjs.push_back(objPath);
        }

        for (const auto& t : elig.activeTargets) {
            auto mainSrcs = resolveSourcePatterns(repoDir.string(), t.sourceFiles);
            fs::path outBin = tempRoot / (t.installName + ext);
            std::ostringstream cmd;
            cmd << quoteShellArg(cxx) << " -std=c++" << proj.cppStd << " " << optFlag;
            for (const auto& inc : t.includeDirs) {
                cmd << " -I" << quoteShellArg((repoDir / inc).string());
            }
            for (const auto& s : mainSrcs) {
                cmd << " " << quoteShellArg((repoDir / s).string());
            }
            for (const auto& o : sharedObjs) {
                cmd << " " << quoteShellArg(o.string());
            }
            cmd << " -o " << quoteShellArg(outBin.string());
            const auto& libs = (probe.os == HostOs::Windows) ? t.linkLibsWindows : t.linkLibsLinux;
            for (const auto& l : libs) cmd << " " << l;
            if (!runStep(cmd.str(), repoDir.string())) {
                cleanupTemp();
                finishTimer();
                return false;
            }
            builtBinaries.push_back({t.installName, outBin});
        }
    } else if (proj.buildMethod == M::CMakeTargets) {
        fs::path srcDir = proj.buildSubdir.empty() ? repoDir : (repoDir / proj.buildSubdir);
        std::ostringstream cfg;
        cfg << quoteShellArg(probe.cmakePath.empty() ? "cmake" : probe.cmakePath)
            << " -S " << quoteShellArg(srcDir.string())
            << " -B " << quoteShellArg(tempRoot.string())
            << " -DCMAKE_BUILD_TYPE=" << (config.releaseBuild ? "Release" : "Debug");
        if (!probe.ninjaPath.empty()) {
            cfg << " -G Ninja";
        } else if (probe.os == HostOs::Windows && !probe.makePath.empty()) {
            cfg << " -G \"MinGW Makefiles\"";
        }
        if (!runStep(cfg.str(), repoDir.string())) {
            cleanupTemp();
            finishTimer();
            return false;
        }

        std::ostringstream bld;
        bld << quoteShellArg(probe.cmakePath.empty() ? "cmake" : probe.cmakePath)
            << " --build " << quoteShellArg(tempRoot.string())
            << " --target";
        for (const auto& t : elig.activeTargets) {
            bld << " " << quoteShellArg(t.buildTarget);
        }
        bld << " -j " << std::max(1, config.parallelJobs);
        if (!runStep(bld.str(), repoDir.string())) {
            cleanupTemp();
            finishTimer();
            return false;
        }

        for (const auto& t : elig.activeTargets) {
            if (config.dryRun) {
                builtBinaries.push_back({t.installName, tempRoot / (t.buildTarget + ext)});
            } else {
                fs::path found = locateBuiltExecutable(tempRoot, t.builtRelPath, t.buildTarget);
                if (found.empty()) {
                    out.phase = BuildPhase::Failed;
                    out.message = "Built executable not found for target " + t.buildTarget;
                    cleanupTemp();
                    finishTimer();
                    return false;
                }
                builtBinaries.push_back({t.installName, found});
            }
        }
    } else if (proj.buildMethod == M::MakeTargets) {
        fs::path makeDir = proj.buildSubdir.empty() ? repoDir : (repoDir / proj.buildSubdir);
        std::ostringstream mk;
        mk << quoteShellArg(probe.makePath.empty() ? "make" : probe.makePath);
        for (const auto& t : elig.activeTargets) {
            std::string tgt = t.buildTarget;
            if (probe.os == HostOs::Windows && !endsWith(tgt, ext) && tgt.find('/') == std::string::npos) {
                tgt += ext;
            }
            mk << " " << quoteShellArg(tgt);
        }
        if (proj.id == "quanta_serene" && probe.os == HostOs::Windows && !probe.pgRootDir.empty()) {
            std::string pgNorm = probe.pgRootDir;
            std::replace(pgNorm.begin(), pgNorm.end(), '\\', '/');
            mk << " PG_DIR=" << quoteShellArg(pgNorm);
        }
        if (!runStep(mk.str(), makeDir.string())) {
            cleanupTemp();
            finishTimer();
            return false;
        }
        for (const auto& t : elig.activeTargets) {
            if (config.dryRun) {
                builtBinaries.push_back({t.installName, makeDir / (t.builtRelPath + ext)});
            } else {
                fs::path found = locateBuiltExecutable(makeDir, t.builtRelPath, t.buildTarget);
                if (found.empty()) {
                    out.phase = BuildPhase::Failed;
                    out.message = "Built executable not found for target " + t.buildTarget;
                    cleanupTemp();
                    finishTimer();
                    return false;
                }
                builtBinaries.push_back({t.installName, found});
            }
        }
    }

    // Optional verification tests before install
    if (config.runTests) {
        const std::string& testCmd = (probe.os == HostOs::Windows) ? proj.testCommandWindows : proj.testCommandLinux;
        if (!testCmd.empty()) {
            setStatus(BuildPhase::Testing, "Running tests for " + proj.displayName + "...");
            fs::path testWorkDir = (proj.buildMethod == M::CMakeTargets && testCmd.rfind("ctest", 0) == 0) ? tempRoot : repoDir;
            if (!runStep(testCmd, testWorkDir.string())) {
                cleanupTemp();
                finishTimer();
                return false;
            }
        }
    }

    // Install binaries into ~/.quanta/bin
    setStatus(BuildPhase::Installing, "Installing binaries to " + binDir.string());
    outRecord.projectId = proj.id;
    outRecord.installedAt = currentIsoTimestamp();
    outRecord.binaries.clear();
    outRecord.extraFiles.clear();

    for (const auto& [installName, srcBin] : builtBinaries) {
        std::string binFileName = installName + ext;
        fs::path destBin = binDir / binFileName;
        if (config.dryRun) {
            logLine("[" + proj.id + "] (dry-run) install " + srcBin.string() + " -> " + destBin.string());
        } else {
            std::string copyErr;
            if (!copyFileWithExecPerms(srcBin, destBin, copyErr)) {
                out.phase = BuildPhase::Failed;
                out.message = copyErr;
                cleanupTemp();
                finishTimer();
                return false;
            }
            logLine("[" + proj.id + "] Installed " + destBin.string());
        }
        outRecord.binaries.push_back(binFileName);
        out.installedBinaries.push_back(binFileName);
    }

    // Copy companion runtime data assets into ~/.quanta/share/<project>
    if (!proj.assets.empty()) {
        outRecord.shareDir = shareDir.string();
        for (const auto& asset : proj.assets) {
            fs::path srcAsset = repoDir / asset.srcRelPath;
            if (!fs::exists(srcAsset, ec)) continue;
            fs::path dstAsset = shareDir / asset.destShareRelPath;
            if (config.dryRun) {
                logLine("[" + proj.id + "] (dry-run) copy asset " + srcAsset.string() + " -> " + dstAsset.string());
            } else {
                if (fs::is_directory(srcAsset, ec)) {
                    fs::create_directories(dstAsset, ec);
                    fs::copy(srcAsset, dstAsset, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
                } else {
                    if (dstAsset.has_parent_path()) fs::create_directories(dstAsset.parent_path(), ec);
                    fs::copy_file(srcAsset, dstAsset, fs::copy_options::overwrite_existing, ec);
                }
            }
            if (!asset.extraHomeRelPath.empty()) {
                fs::path extraDst = fs::path(homeDir()) / asset.extraHomeRelPath;
                if (config.dryRun) {
                    logLine("[" + proj.id + "] (dry-run) copy extra asset -> " + extraDst.string());
                } else if (fs::is_regular_file(srcAsset, ec)) {
                    if (extraDst.has_parent_path()) fs::create_directories(extraDst.parent_path(), ec);
                    fs::copy_file(srcAsset, extraDst, fs::copy_options::overwrite_existing, ec);
                }
                outRecord.extraFiles.push_back(extraDst.string());
            }
        }
    }

    // Execute enabled optional runtime steps (Python/Node/R/Qt5)
    for (const auto& rt : proj.optionalRuntimes) {
        if (config.enabledOptionalDeps.count(rt.gate) > 0 && probe.hasDep(rt.gate)) {
            const std::string& rtCmd = (probe.os == HostOs::Windows) ? rt.commandWindows : rt.commandLinux;
            if (!rtCmd.empty()) {
                logLine("[" + proj.id + "] Optional step: " + rt.label);
                runStep(rtCmd, repoDir.string());
            }
        }
    }

    cleanupTemp();
    finishTimer();
    out.phase = BuildPhase::Installed;
    out.message = "Installed " + std::to_string(out.installedBinaries.size()) + " binary(ies).";
    setStatus(BuildPhase::Installed, out.message);
    return true;
}

} // namespace

InstallRunReport runInstallPlan(const std::vector<std::string>& selectedIds,
                                const pq::probe::SystemProbeResult& probe,
                                const InstallConfig& config,
                                InstallManifest& manifest,
                                const BuildCallbacks& callbacks,
                                std::atomic<bool>* cancelFlag) {
    InstallRunReport report;
    std::error_code ec;

    fs::path logsDir = fs::path(config.quantaHome) / "logs";
    report.logFilePath = (logsDir / ("install_" + currentFileStamp() + ".log")).string();
    std::ofstream logFile;
    if (!config.dryRun) {
        fs::create_directories(logsDir, ec);
        logFile.open(report.logFilePath, std::ios::out | std::ios::trunc);
    }

    std::mutex logMutex;
    std::mutex manifestMutex;

    auto emitLog = [&](const std::string& line) {
        std::lock_guard<std::mutex> lk(logMutex);
        if (logFile.is_open()) {
            logFile << line << "\n";
            logFile.flush();
        }
        if (callbacks.onLogLine) callbacks.onLogLine(line);
    };

    auto emitStatus = [&](const std::string& pid, BuildPhase phase, const std::string& note) {
        std::lock_guard<std::mutex> lk(logMutex);
        if (callbacks.onStatus) callbacks.onStatus(pid, phase, note);
    };

    struct WorkItem {
        const pq::catalog::ProjectSpec* proj;
        ProjectEligibility elig;
        size_t outcomeIndex;
    };

    std::vector<WorkItem> queue;
    report.outcomes.reserve(selectedIds.size());

    for (const auto& id : selectedIds) {
        ProjectBuildOutcome o;
        o.projectId = id;
        const auto* proj = pq::catalog::findProjectById(id);
        if (!proj) {
            o.phase = BuildPhase::Skipped;
            o.message = "Unknown project id.";
            report.skipped++;
            report.outcomes.push_back(o);
            continue;
        }
        auto elig = evaluateProjectEligibility(*proj, probe, config, manifest);
        if (!elig.selectable()) {
            o.phase = BuildPhase::Skipped;
            o.message = elig.detailReason;
            report.skipped++;
            emitStatus(id, BuildPhase::Skipped, o.message);
            report.outcomes.push_back(o);
            continue;
        }
        o.phase = BuildPhase::Queued;
        emitStatus(id, BuildPhase::Queued, "Waiting for worker...");
        size_t idx = report.outcomes.size();
        report.outcomes.push_back(o);
        queue.push_back({proj, std::move(elig), idx});
    }

    std::atomic<size_t> nextIdx{0};
    int workerCount = std::max(1, std::min(config.parallelJobs, static_cast<int>(queue.size())));
    if (queue.empty()) workerCount = 0;

    std::vector<std::thread> workers;
    workers.reserve(static_cast<size_t>(workerCount));

    for (int w = 0; w < workerCount; ++w) {
        workers.emplace_back([&]() {
            while (true) {
                if (cancelFlag && cancelFlag->load()) break;
                size_t i = nextIdx.fetch_add(1);
                if (i >= queue.size()) break;

                const auto& item = queue[i];
                ProjectBuildOutcome outcome;
                outcome.projectId = item.proj->id;
                InstalledProjectRecord rec;

                bool ok = buildAndInstallSingleProject(
                    *item.proj,
                    item.elig,
                    probe,
                    config,
                    outcome,
                    rec,
                    emitLog,
                    [&](BuildPhase ph, const std::string& note) { emitStatus(item.proj->id, ph, note); },
                    cancelFlag);

                std::lock_guard<std::mutex> lk(manifestMutex);
                report.outcomes[item.outcomeIndex] = outcome;
                if (ok) {
                    report.succeeded++;
                    if (!config.dryRun) {
                        manifest.binDir = config.binDir;
                        manifest.projects[item.proj->id] = rec;
                        saveManifest(defaultManifestPath(config.quantaHome), manifest);
                    }
                } else if (outcome.phase == BuildPhase::Cancelled) {
                    report.cancelled = true;
                    emitStatus(item.proj->id, BuildPhase::Cancelled, outcome.message);
                } else {
                    report.failed++;
                    emitStatus(item.proj->id, BuildPhase::Failed, outcome.message);
                }
            }
        });
    }

    for (auto& t : workers) {
        if (t.joinable()) t.join();
    }

    // Check PATH first, then add ~/.quanta/bin only if requested and not already present
    if (config.addToPath && !report.cancelled) {
        if (config.dryRun) {
            bool already = pq::platform::isDirInAnyPath(config.binDir);
            report.pathResult.ok = true;
            report.pathResult.alreadyPresent = already;
            report.pathResult.changed = !already;
            report.pathResult.message = already
                                            ? "(dry-run) " + config.binDir + " is already in PATH (no change)."
                                            : "(dry-run) Would add " + config.binDir + " to persistent PATH.";
        } else {
            report.pathResult = pq::platform::ensureDirInPersistentPath(config.binDir);
            if (report.pathResult.ok && report.pathResult.changed) {
                manifest.pathModified = true;
                manifest.binDir = config.binDir;
                saveManifest(defaultManifestPath(config.quantaHome), manifest);
            }
        }
        emitLog("[PATH] " + report.pathResult.message);
    }

    if (config.cleanTempBuild && !config.dryRun) {
        fs::remove_all(fs::path(config.quantaHome) / "tmp_build", ec);
    }

    return report;
}

bool uninstallProject(const std::string& projectId,
                      const std::string& quantaHome,
                      InstallManifest& manifest,
                      std::string& outMessage) {
    auto it = manifest.projects.find(projectId);
    if (it == manifest.projects.end()) {
        outMessage = "Project '" + projectId + "' is not recorded in manifest.";
        return false;
    }

    std::error_code ec;
    const fs::path binDir(manifest.binDir.empty() ? pq::platform::defaultBinDir() : manifest.binDir);
    int removedCount = 0;

    for (const auto& bin : it->second.binaries) {
        fs::path p = binDir / bin;
        if (fs::exists(p, ec)) {
            fs::remove(p, ec);
            if (!ec) ++removedCount;
        }
    }
    if (!it->second.shareDir.empty() && fs::exists(it->second.shareDir, ec)) {
        fs::remove_all(it->second.shareDir, ec);
    }
    for (const auto& extra : it->second.extraFiles) {
        if (fs::exists(extra, ec)) {
            fs::remove(extra, ec);
        }
    }

    manifest.projects.erase(it);
    saveManifest(defaultManifestPath(quantaHome), manifest);
    outMessage = "Removed " + projectId + " (" + std::to_string(removedCount) + " binary(ies)).";
    return true;
}

bool uninstallAllProjects(const std::string& quantaHome,
                          bool removeFromPath,
                          InstallManifest& manifest,
                          std::string& outMessage) {
    std::vector<std::string> ids;
    for (const auto& [id, _] : manifest.projects) {
        ids.push_back(id);
    }
    int count = 0;
    for (const auto& id : ids) {
        std::string msg;
        if (uninstallProject(id, quantaHome, manifest, msg)) {
            ++count;
        }
    }
    std::string pathMsg;
    if (removeFromPath) {
        std::string dir = manifest.binDir.empty() ? pq::platform::defaultBinDir() : manifest.binDir;
        auto pr = pq::platform::removeDirFromPersistentPath(dir);
        pathMsg = " " + pr.message;
        manifest.pathModified = false;
        saveManifest(defaultManifestPath(quantaHome), manifest);
    }
    outMessage = "Uninstalled " + std::to_string(count) + " project(s)." + pathMsg;
    return true;
}

} // namespace pq::builder
