#include "probe/SystemProbe.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <sstream>

namespace fs = std::filesystem;

namespace pq::probe {

namespace {

std::string trimLine(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

int parseMajorVersion(const std::string& raw) {
    std::string t = trimLine(raw);
    size_t i = 0;
    while (i < t.size() && !std::isdigit(static_cast<unsigned char>(t[i]))) ++i;
    int val = 0;
    while (i < t.size() && std::isdigit(static_cast<unsigned char>(t[i]))) {
        val = val * 10 + (t[i] - '0');
        ++i;
    }
    return val;
}

int countQuantaDirsIn(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return 0;
    int count = 0;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_directory(ec)) continue;
        std::string name = entry.path().filename().string();
        if (name.rfind("quanta_", 0) == 0) {
            ++count;
        }
    }
    return count;
}

PackageManager detectPackageManager(pq::platform::HostOs os, std::string& outName) {
    if (os == pq::platform::HostOs::Windows) {
        if (!pq::platform::findExecutableInPath("winget").empty()) {
            outName = "winget";
            return PackageManager::Winget;
        }
        if (!pq::platform::findExecutableInPath("choco").empty()) {
            outName = "choco";
            return PackageManager::Choco;
        }
        if (!pq::platform::findExecutableInPath("scoop").empty()) {
            outName = "scoop";
            return PackageManager::Scoop;
        }
        if (!pq::platform::findExecutableInPath("pacman").empty()) {
            outName = "MSYS2 pacman";
            return PackageManager::MsysPacman;
        }
        outName = "none";
        return PackageManager::None;
    }

    if (!pq::platform::findExecutableInPath("apt-get").empty()) {
        outName = "apt-get";
        return PackageManager::Apt;
    }
    if (!pq::platform::findExecutableInPath("dnf").empty()) {
        outName = "dnf";
        return PackageManager::Dnf;
    }
    if (!pq::platform::findExecutableInPath("pacman").empty()) {
        outName = "pacman";
        return PackageManager::Pacman;
    }
    if (!pq::platform::findExecutableInPath("zypper").empty()) {
        outName = "zypper";
        return PackageManager::Zypper;
    }
    outName = "none";
    return PackageManager::None;
}

bool probePkgConfigExists(const std::string& packages) {
    if (pq::platform::findExecutableInPath("pkg-config").empty()) return false;
    auto res = pq::platform::runCommand("pkg-config --exists " + packages, "");
    return res.exitCode == 0;
}

bool findWindowsPostgres(std::string& outRoot, std::string& outInclude) {
    std::error_code ec;
    const std::vector<std::string> baseDirs = {
        "C:/Program Files/PostgreSQL",
        "C:/Program Files (x86)/PostgreSQL"
    };
    for (const auto& base : baseDirs) {
        if (!fs::is_directory(base, ec)) continue;
        std::vector<fs::path> versions;
        for (const auto& entry : fs::directory_iterator(base, ec)) {
            if (entry.is_directory(ec)) versions.push_back(entry.path());
        }
        std::sort(versions.rbegin(), versions.rend());
        for (const auto& ver : versions) {
            fs::path hdr = ver / "include" / "libpq-fe.h";
            if (fs::is_regular_file(hdr, ec)) {
                outRoot = ver.string();
                outInclude = (ver / "include").string();
                return true;
            }
        }
    }
    return false;
}

} // namespace

bool SystemProbeResult::hasDep(pq::catalog::DependencyId id) const {
    if (id == pq::catalog::DependencyId::None) return true;
    auto it = deps.find(id);
    return it != deps.end() && it->second.installed;
}

const DependencyStatus* SystemProbeResult::depStatus(pq::catalog::DependencyId id) const {
    auto it = deps.find(id);
    return (it != deps.end()) ? &it->second : nullptr;
}

int SystemProbeResult::recommendedParallelJobs() const {
    return computeSafeParallelJobs(cpuCores, freeRamMb);
}

int computeSafeParallelJobs(unsigned int cpuCores, uint64_t freeRamMb) {
    int cores = static_cast<int>(cpuCores > 0 ? cpuCores : 2);
    int ramBound = 1;
    if (freeRamMb == 0) {
        ramBound = std::min(cores, 2);
    } else {
        // Reserve ~600 MB per concurrent C++ compiler invocation to avoid OOM/swap thrashing.
        ramBound = static_cast<int>(freeRamMb / 600ULL);
        if (ramBound < 1) ramBound = 1;
    }
    int jobs = std::min({cores, ramBound, 4});
    return std::max(1, jobs);
}

std::string detectWorkspaceRoot(const std::string& explicitRoot) {
    std::error_code ec;
    if (!explicitRoot.empty()) {
        fs::path p = fs::path(pq::platform::expandPath(explicitRoot));
        if (fs::exists(p, ec)) {
            return fs::weakly_canonical(p, ec).string();
        }
        return p.string();
    }

    fs::path cur = fs::current_path(ec);
    for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
        if (countQuantaDirsIn(cur) >= 3) {
            return cur.string();
        }
        fs::path parent = cur.parent_path();
        if (parent == cur) break;
        cur = parent;
    }

    // Default to parent of current working directory
    fs::path parentDir = fs::current_path(ec).parent_path();
    return parentDir.empty() ? "." : parentDir.string();
}

std::string packageInstallCommandFor(pq::catalog::DependencyId dep, PackageManager pm, pq::platform::HostOs os) {
    using D = pq::catalog::DependencyId;
    if (os == pq::platform::HostOs::Windows) {
        switch (pm) {
            case PackageManager::Winget:
                switch (dep) {
                    case D::CxxCompiler:
                    case D::Cxx20Compiler: return "winget install -e --id BrechtSanders.WinLibs.POSIX.UCRT";
                    case D::CMake: return "winget install -e --id Kitware.CMake";
                    case D::Make: return "winget install -e --id GnuWin32.Make";
                    case D::LibPq: return "winget install -e --id PostgreSQL.PostgreSQL";
                    case D::OpenSslCurlIcal: return "winget install -e --id ShiningLight.OpenSSL.Dev";
                    case D::Qt5: return "winget install -e --id Qt.Qt";
                    case D::Python: return "winget install -e --id Python.Python.3.12";
                    case D::PythonMlHeavy: return "python -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                    case D::NodeJs: return "winget install -e --id OpenJS.NodeJS.LTS";
                    case D::RLang: return "winget install -e --id RProject.R";
                    default: return "";
                }
            case PackageManager::Choco:
                switch (dep) {
                    case D::CxxCompiler:
                    case D::Cxx20Compiler: return "choco install -y mingw";
                    case D::CMake: return "choco install -y cmake";
                    case D::Make: return "choco install -y make";
                    case D::LibPq: return "choco install -y postgresql";
                    case D::OpenSslCurlIcal: return "choco install -y openssl curl";
                    case D::Qt5: return "choco install -y qt5-default";
                    case D::Python: return "choco install -y python";
                    case D::PythonMlHeavy: return "python -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                    case D::NodeJs: return "choco install -y nodejs-lts";
                    case D::RLang: return "choco install -y r.project";
                    default: return "";
                }
            case PackageManager::MsysPacman:
                switch (dep) {
                    case D::CxxCompiler:
                    case D::Cxx20Compiler: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-gcc";
                    case D::CMake: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-cmake";
                    case D::Make: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-make";
                    case D::LibPq: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-postgresql";
                    case D::OpenSslCurlIcal: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-libical";
                    case D::Qt5: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-qt5-base";
                    case D::Python: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-python";
                    case D::NodeJs: return "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-nodejs";
                    default: return "";
                }
            default:
                if (dep == D::PythonMlHeavy) {
                    return "python -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                }
                return "";
        }
    }

    // Linux package managers
    switch (pm) {
        case PackageManager::Apt:
            switch (dep) {
                case D::CxxCompiler:
                case D::Cxx20Compiler: return "sudo apt-get update && sudo apt-get install -y g++ build-essential";
                case D::CMake: return "sudo apt-get update && sudo apt-get install -y cmake ninja-build";
                case D::Make: return "sudo apt-get update && sudo apt-get install -y make";
                case D::LibPq: return "sudo apt-get update && sudo apt-get install -y libpq-dev postgresql-client";
                case D::OpenSslCurlIcal: return "sudo apt-get update && sudo apt-get install -y libssl-dev libcurl4-openssl-dev libical-dev pkg-config";
                case D::Qt5: return "sudo apt-get update && sudo apt-get install -y qtbase5-dev";
                case D::Python: return "sudo apt-get update && sudo apt-get install -y python3 python3-pip python3-venv";
                case D::PythonMlHeavy: return "python3 -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                case D::NodeJs: return "sudo apt-get update && sudo apt-get install -y nodejs npm";
                case D::RLang: return "sudo apt-get update && sudo apt-get install -y r-base";
                default: return "";
            }
        case PackageManager::Dnf:
            switch (dep) {
                case D::CxxCompiler:
                case D::Cxx20Compiler: return "sudo dnf install -y gcc-c++ make";
                case D::CMake: return "sudo dnf install -y cmake ninja-build";
                case D::Make: return "sudo dnf install -y make";
                case D::LibPq: return "sudo dnf install -y libpq-devel";
                case D::OpenSslCurlIcal: return "sudo dnf install -y openssl-devel libcurl-devel libical-devel pkgconf-pkg-config";
                case D::Qt5: return "sudo dnf install -y qt5-qtbase-devel";
                case D::Python: return "sudo dnf install -y python3 python3-pip";
                case D::PythonMlHeavy: return "python3 -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                case D::NodeJs: return "sudo dnf install -y nodejs npm";
                case D::RLang: return "sudo dnf install -y R";
                default: return "";
            }
        case PackageManager::Pacman:
            switch (dep) {
                case D::CxxCompiler:
                case D::Cxx20Compiler: return "sudo pacman -S --needed gcc base-devel";
                case D::CMake: return "sudo pacman -S --needed cmake ninja";
                case D::Make: return "sudo pacman -S --needed make";
                case D::LibPq: return "sudo pacman -S --needed postgresql-libs";
                case D::OpenSslCurlIcal: return "sudo pacman -S --needed openssl curl libical pkgconf";
                case D::Qt5: return "sudo pacman -S --needed qt5-base";
                case D::Python: return "sudo pacman -S --needed python python-pip";
                case D::PythonMlHeavy: return "python3 -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                case D::NodeJs: return "sudo pacman -S --needed nodejs npm";
                case D::RLang: return "sudo pacman -S --needed r";
                default: return "";
            }
        case PackageManager::Zypper:
            switch (dep) {
                case D::CxxCompiler:
                case D::Cxx20Compiler: return "sudo zypper install -y gcc-c++ make";
                case D::CMake: return "sudo zypper install -y cmake ninja";
                case D::Make: return "sudo zypper install -y make";
                case D::LibPq: return "sudo zypper install -y postgresql-devel";
                case D::OpenSslCurlIcal: return "sudo zypper install -y libopenssl-devel libcurl-devel libical-devel pkg-config";
                case D::Qt5: return "sudo zypper install -y libqt5-qtbase-devel";
                case D::Python: return "sudo zypper install -y python3 python3-pip";
                case D::PythonMlHeavy: return "python3 -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
                case D::NodeJs: return "sudo zypper install -y nodejs npm";
                case D::RLang: return "sudo zypper install -y R-base";
                default: return "";
            }
        default:
            if (dep == D::PythonMlHeavy) {
                return "python3 -m pip install --user torch transformers spacy scikit-learn shap pandas scipy matplotlib";
            }
            return "";
    }
}

std::string manualInstallHintFor(pq::catalog::DependencyId dep, pq::platform::HostOs os) {
    using D = pq::catalog::DependencyId;
    if (os == pq::platform::HostOs::Windows) {
        switch (dep) {
            case D::CxxCompiler:
            case D::Cxx20Compiler: return "Install MinGW-w64 (WinLibs or MSYS2 UCRT64 g++ 10+) and add bin/ to PATH.";
            case D::CMake: return "Install CMake from https://cmake.org/download/ and add to PATH.";
            case D::Make: return "Install mingw32-make (bundled with MinGW-w64) or GNU Make.";
            case D::LibPq: return "Install PostgreSQL (with Development headers) or MSYS2 mingw-w64-postgresql.";
            case D::OpenSslCurlIcal: return "Install OpenSSL, libcurl, and libical dev headers (recommended via MSYS2 UCRT64 pacman).";
            case D::Qt5: return "Install Qt 5 Base dev kit and ensure qmake is on PATH.";
            case D::Python: return "Install Python 3 from https://www.python.org/downloads/.";
            case D::PythonMlHeavy: return "Run: python -m pip install -r quanta_porto/scripts/ml/requirements.txt (requires 3-10 GB).";
            case D::NodeJs: return "Install Node.js LTS from https://nodejs.org/.";
            case D::RLang: return "Install R from https://cran.r-project.org/ and add Rscript.exe to PATH.";
            default: return "";
        }
    }
    switch (dep) {
        case D::CxxCompiler:
        case D::Cxx20Compiler: return "Install g++ (10+ for C++20) via your Linux distribution's package manager.";
        case D::CMake: return "Install cmake (3.16+) via your package manager.";
        case D::Make: return "Install GNU make via your package manager.";
        case D::LibPq: return "Install libpq-dev (Debian/Ubuntu) or libpq-devel (Fedora/RHEL).";
        case D::OpenSslCurlIcal: return "Install libssl-dev, libcurl4-openssl-dev, and libical-dev.";
        case D::Qt5: return "Install qtbase5-dev (Debian/Ubuntu) or qt5-qtbase-devel (Fedora).";
        case D::Python: return "Install python3, python3-pip, and python3-venv.";
        case D::PythonMlHeavy: return "Run: python3 -m pip install -r quanta_porto/scripts/ml/requirements.txt (requires 3-10 GB).";
        case D::NodeJs: return "Install nodejs and npm.";
        case D::RLang: return "Install r-base / R so Rscript is on PATH.";
        default: return "";
    }
}

SystemProbeResult runSystemProbe(const std::string& workspaceRoot, const std::string& binDir) {
    using D = pq::catalog::DependencyId;
    SystemProbeResult r;
    r.os = pq::platform::currentOs();
    r.osName = pq::platform::osDisplayName();
    r.cpuCores = pq::platform::cpuCoreCount();
    auto mem = pq::platform::queryMemoryInfo();
    r.totalRamMb = mem.totalMb;
    r.freeRamMb = mem.freeMb;
    r.workspaceRoot = detectWorkspaceRoot(workspaceRoot);
    r.binDir = pq::platform::expandPath(binDir.empty() ? pq::platform::defaultBinDir() : binDir);
    r.freeDiskMb = pq::platform::queryFreeDiskMb(r.binDir);

    // Check PATH BEFORE ever offering/attempting to modify it
    r.binDirInCurrentPath = pq::platform::isDirInCurrentPath(r.binDir);
    r.binDirInPersistentPath = pq::platform::isDirInPersistentPath(r.binDir);

    r.packageManager = detectPackageManager(r.os, r.packageManagerName);

    auto registerDep = [&](D id, bool installed, const std::string& detail) {
        DependencyStatus st;
        st.installed = installed;
        st.detail = detail;
        st.installCommand = packageInstallCommandFor(id, r.packageManager, r.os);
        st.manualHint = manualInstallHintFor(id, r.os);
        r.deps[id] = std::move(st);
    };

    // C++ compiler probe
    r.cxxCompilerPath = pq::platform::findExecutableInPath("g++");
    if (!r.cxxCompilerPath.empty()) {
        r.cxxCompilerName = "g++";
    } else {
        r.cxxCompilerPath = pq::platform::findExecutableInPath("clang++");
        if (!r.cxxCompilerPath.empty()) r.cxxCompilerName = "clang++";
    }
    if (!r.cxxCompilerPath.empty()) {
        auto ver = pq::platform::runCommand(pq::platform::quoteShellArg(r.cxxCompilerPath) + " -dumpversion", "");
        r.cxxMajorVersion = parseMajorVersion(ver.output);
        std::string verStr = trimLine(ver.output);
        registerDep(D::CxxCompiler, true, r.cxxCompilerName + " " + verStr);
        bool supports20 = (r.cxxCompilerName == "g++" && r.cxxMajorVersion >= 10) ||
                          (r.cxxCompilerName == "clang++" && r.cxxMajorVersion >= 12) ||
                          (r.cxxMajorVersion == 0);
        registerDep(D::Cxx20Compiler, supports20,
                    supports20 ? (r.cxxCompilerName + " " + verStr + " (C++20)") : ("Need g++ 10+ (found " + verStr + ")"));
    } else {
        registerDep(D::CxxCompiler, false, "g++/clang++ not found in PATH");
        registerDep(D::Cxx20Compiler, false, "g++/clang++ not found in PATH");
    }

    // CMake, Make, Ninja, Git
    r.cmakePath = pq::platform::findExecutableInPath("cmake");
    registerDep(D::CMake, !r.cmakePath.empty(), r.cmakePath.empty() ? "Not found" : r.cmakePath);

    r.makePath = (r.os == pq::platform::HostOs::Windows)
                     ? pq::platform::findFirstExecutable({"mingw32-make", "make"})
                     : pq::platform::findFirstExecutable({"make", "gmake"});
    registerDep(D::Make, !r.makePath.empty(), r.makePath.empty() ? "Not found" : r.makePath);

    r.ninjaPath = pq::platform::findExecutableInPath("ninja");
    r.gitPath = pq::platform::findExecutableInPath("git");

    // libpq probe
    bool hasLibPq = false;
    std::string libPqDetail = "libpq-fe.h not found";
    if (r.os == pq::platform::HostOs::Windows) {
        if (findWindowsPostgres(r.pgRootDir, r.pgIncludeDir)) {
            hasLibPq = true;
            libPqDetail = r.pgRootDir;
        } else if (probePkgConfigExists("libpq")) {
            hasLibPq = true;
            libPqDetail = "Found via pkg-config";
        }
    } else {
        std::string pgCfg = pq::platform::findExecutableInPath("pg_config");
        if (!pgCfg.empty()) {
            auto inc = pq::platform::runCommand("pg_config --includedir", "");
            std::string dir = trimLine(inc.output);
            std::error_code ec;
            if (!dir.empty() && fs::is_regular_file(fs::path(dir) / "libpq-fe.h", ec)) {
                hasLibPq = true;
                r.pgIncludeDir = dir;
                libPqDetail = dir;
            }
        }
        if (!hasLibPq && probePkgConfigExists("libpq")) {
            hasLibPq = true;
            libPqDetail = "Found via pkg-config";
        }
    }
    registerDep(D::LibPq, hasLibPq, libPqDetail);

    // OpenSSL + libcurl + libical probe
    bool hasNetCrypto = false;
    std::string netCryptoDetail = "Missing openssl/libcurl/libical dev headers";
    if (probePkgConfigExists("openssl libcurl libical")) {
        hasNetCrypto = true;
        netCryptoDetail = "Found via pkg-config";
    } else if (r.os == pq::platform::HostOs::Windows && !r.cxxCompilerPath.empty()) {
        // Check adjacent MinGW include directory for openssl/curl/libical
        fs::path compilerDir = fs::path(r.cxxCompilerPath).parent_path();
        fs::path incDir = compilerDir.parent_path() / "include";
        std::error_code ec;
        bool hasSsl = fs::exists(incDir / "openssl" / "ssl.h", ec);
        bool hasCurl = fs::exists(incDir / "curl" / "curl.h", ec);
        bool hasIcal = fs::exists(incDir / "libical" / "ical.h", ec);
        if (hasSsl && hasCurl && hasIcal) {
            hasNetCrypto = true;
            netCryptoDetail = incDir.string();
        } else {
            std::ostringstream miss;
            miss << "Missing in MinGW include:";
            if (!hasSsl) miss << " openssl";
            if (!hasCurl) miss << " libcurl";
            if (!hasIcal) miss << " libical";
            netCryptoDetail = miss.str();
        }
    }
    registerDep(D::OpenSslCurlIcal, hasNetCrypto, netCryptoDetail);

    // Qt5 probe
    bool hasQt5 = false;
    std::string qtDetail = "Qt5 not found";
    if (probePkgConfigExists("Qt5Widgets")) {
        hasQt5 = true;
        qtDetail = "Found via pkg-config";
    } else {
        std::string qmake = pq::platform::findFirstExecutable({"qmake-qt5", "qmake"});
        if (!qmake.empty()) {
            auto qv = pq::platform::runCommand(pq::platform::quoteShellArg(qmake) + " -query QT_VERSION", "");
            std::string ver = trimLine(qv.output);
            if (ver.rfind("5.", 0) == 0) {
                hasQt5 = true;
                qtDetail = "Qt " + ver;
            } else if (!ver.empty()) {
                qtDetail = "Found Qt " + ver + " (Qt5 required)";
            }
        }
    }
    registerDep(D::Qt5, hasQt5, qtDetail);

    // Python probe
    std::string pyExe = (r.os == pq::platform::HostOs::Windows)
                            ? pq::platform::findFirstExecutable({"python", "python3"})
                            : pq::platform::findFirstExecutable({"python3", "python"});
    registerDep(D::Python, !pyExe.empty(), pyExe.empty() ? "python3 not found" : pyExe);

    // Heavy Python ML stack probe (fast import check only if python exists)
    bool hasMl = false;
    std::string mlDetail = "Requires torch + transformers (~3-10 GB)";
    if (!pyExe.empty()) {
        auto mlRes = pq::platform::runCommand(
            pq::platform::quoteShellArg(pyExe) + " -c \"import importlib.util,sys; sys.exit(0 if (importlib.util.find_spec('torch') and importlib.util.find_spec('transformers')) else 1)\"",
            "");
        if (mlRes.exitCode == 0) {
            hasMl = true;
            mlDetail = "torch + transformers detected";
        }
    }
    registerDep(D::PythonMlHeavy, hasMl, mlDetail);

    // Node.js probe
    std::string nodeExe = pq::platform::findExecutableInPath("node");
    std::string npmExe = pq::platform::findExecutableInPath("npm");
    bool hasNode = !nodeExe.empty() && !npmExe.empty();
    registerDep(D::NodeJs, hasNode, hasNode ? nodeExe : "node/npm not found");

    // R probe
    std::string rExe = pq::platform::findExecutableInPath("Rscript");
    registerDep(D::RLang, !rExe.empty(), rExe.empty() ? "Rscript not found" : rExe);

    // Check which quanta_* repositories exist in workspaceRoot
    std::error_code ec;
    for (const auto& proj : pq::catalog::allProjects()) {
        fs::path repoPath = fs::path(r.workspaceRoot) / proj.id;
        r.repoExists[proj.id] = fs::is_directory(repoPath, ec);
    }

    return r;
}

} // namespace pq::probe
