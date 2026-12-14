#pragma once

#include "platform/Platform.h"

#include <string>
#include <vector>

namespace pq::catalog {

enum class PlatformSupport {
    CrossPlatform,
    LinuxOnly,
    PosixOnly,
    WindowsOnly
};

enum class DependencyId {
    None,
    CxxCompiler,
    Cxx20Compiler,
    CMake,
    Make,
    LibPq,
    OpenSslCurlIcal,
    Qt5,
    Python,
    PythonMlHeavy,
    NodeJs,
    RLang
};

enum class BuildMethod {
    DirectCompile,
    SharedObjectsCompile,
    CMakeTargets,
    MakeTargets
};

struct BinaryTarget {
    std::string installName;                 // Final binary name in ~/.quanta/bin (no .exe)
    std::string buildTarget;                 // CMake/Make target name (or same as installName)
    std::string builtRelPath;                // Expected output path relative to build dir (optional)
    std::vector<std::string> sourceFiles;    // Explicit paths or "glob:dir/*.cpp" relative to repo root
    std::vector<std::string> includeDirs;    // Relative to repo root
    std::vector<std::string> linkLibsLinux;
    std::vector<std::string> linkLibsWindows;
    DependencyId optionalGate = DependencyId::None; // If != None, requires this optional dep enabled & present
    bool windowsOnly = false;
    bool linuxOnly = false;
};

struct AssetCopy {
    std::string srcRelPath;         // File or directory relative to repo root
    std::string destShareRelPath;   // Relative to ~/.quanta/share/<projectId>/
    std::string extraHomeRelPath;   // Optional copy relative to user home (e.g. ".glia/rules.xml")
};

struct OptionalRuntimeStep {
    DependencyId gate = DependencyId::None;
    std::string label;
    int estDiskMb = 0;
    std::string commandLinux;
    std::string commandWindows;
    bool heavyDiskWarning = false;
};

struct ProjectSpec {
    std::string id;
    std::string displayName;
    std::string summary;
    std::string repoUrl;
    PlatformSupport platform = PlatformSupport::CrossPlatform;
    BuildMethod buildMethod = BuildMethod::DirectCompile;
    std::string cppStd = "17";
    std::string buildSubdir;
    std::vector<std::string> sharedSources;
    std::vector<std::string> sharedIncludeDirs;
    std::vector<BinaryTarget> targets;
    std::vector<AssetCopy> assets;
    std::vector<DependencyId> requiredDeps;
    std::vector<OptionalRuntimeStep> optionalRuntimes;
    std::string testCommandLinux;
    std::string testCommandWindows;
    int estInstalledMb = 2;
    int estTempBuildMb = 8;
    int estBuildSeconds = 10;
    bool coreZeroDep = false;
    std::string notes;
};

struct OptionalDepInfo {
    DependencyId id;
    std::string key;
    std::string label;
    std::string description;
    int estDiskMb = 0;
    bool heavyWarning = false;
};

const std::vector<ProjectSpec>& allProjects();
const ProjectSpec* findProjectById(const std::string& id);
const std::vector<OptionalDepInfo>& optionalDependencyCatalog();

std::string platformBadge(PlatformSupport p);
std::string dependencyName(DependencyId dep);
bool isProjectSupportedOnHost(const ProjectSpec& proj, pq::platform::HostOs os);
bool isTargetSupportedOnHost(const BinaryTarget& target, pq::platform::HostOs os);

} // namespace pq::catalog
