#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pq::platform {

enum class HostOs {
    Windows,
    Linux,
    Other
};

struct MemoryInfo {
    uint64_t totalMb = 0;
    uint64_t freeMb = 0;
};

struct PathUpdateResult {
    bool ok = false;
    bool alreadyPresent = false;
    bool changed = false;
    std::string message;
};

struct ProcessResult {
    int exitCode = -1;
    std::string output;
    bool cancelled = false;
};

using OutputLineCallback = std::function<void(const std::string& line)>;

struct TermSize {
    int cols = 100;
    int rows = 30;
};

enum class KeyType {
    None,
    Char,
    Up,
    Down,
    Left,
    Right,
    PageUp,
    PageDown,
    Home,
    End,
    Enter,
    Backspace,
    Delete,
    Tab,
    Escape,
    Resize
};

struct KeyEvent {
    KeyType type = KeyType::None;
    char ch = 0;
};

// Host OS & environment
HostOs currentOs();
std::string osDisplayName();
std::string exeExtension();
char pathListSeparator();
std::string getEnvVar(const std::string& name);
std::string homeDir();
std::string defaultQuantaHome();
std::string defaultBinDir();
std::string expandPath(const std::string& input);

// Hardware & filesystem queries
MemoryInfo queryMemoryInfo();
uint64_t queryFreeDiskMb(const std::string& path);
unsigned int cpuCoreCount();
std::string findExecutableInPath(const std::string& name);
std::string findFirstExecutable(const std::vector<std::string>& names);

// Pure PATH & profile manipulation helpers (cross-platform, unit-testable)
std::string normalizePathForCompare(const std::string& path, bool caseInsensitive);
bool pathListContains(const std::string& pathEnv, const std::string& targetDir, char sep, bool caseInsensitive);
std::string appendToPathList(const std::string& pathEnv, const std::string& targetDir, char sep, bool caseInsensitive, bool& alreadyPresent);
std::string removeFromPathList(const std::string& pathEnv, const std::string& targetDir, char sep, bool caseInsensitive, bool& changed);
std::string upsertPosixProfileBlock(const std::string& content, const std::string& binDir, bool& alreadyPresent);
std::string removePosixProfileBlock(const std::string& content, bool& changed);

// Live & persistent PATH operations (always check before modifying)
bool isDirInCurrentPath(const std::string& dir);
bool isDirInPersistentPath(const std::string& dir);
bool isDirInAnyPath(const std::string& dir);
PathUpdateResult ensureDirInPersistentPath(const std::string& dir);
PathUpdateResult removeDirFromPersistentPath(const std::string& dir);

// Process execution
std::string quoteShellArg(const std::string& arg);
ProcessResult runCommand(const std::string& command,
                         const std::string& workingDir,
                         OutputLineCallback onLine = nullptr,
                         std::atomic<bool>* cancelFlag = nullptr);
int runInteractiveCommand(const std::string& command, const std::string& workingDir);

// Terminal control
class TerminalGuard {
public:
    TerminalGuard();
    ~TerminalGuard();

    TerminalGuard(const TerminalGuard&) = delete;
    TerminalGuard& operator=(const TerminalGuard&) = delete;

    bool enter();
    void leave();
    bool active() const {
        return active_;
    }

private:
    bool active_ = false;
};

TermSize getTerminalSize();
KeyEvent pollKey(int timeoutMs);
bool supportsAnsiColor();
bool isStdoutTty();
void writeStdout(const std::string& data);

} // namespace pq::platform
