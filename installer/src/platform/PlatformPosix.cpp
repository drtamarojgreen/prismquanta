#ifndef _WIN32

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "platform/Platform.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <signal.h>
#include <sstream>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

namespace pq::platform {

namespace {

termios g_origTermios{};
bool g_savedTermios = false;
volatile sig_atomic_t g_gotWinch = 0;

void handleWinch(int) {
    g_gotWinch = 1;
}

std::vector<fs::path> candidateShellProfiles() {
    const std::string home = homeDir();
    if (home.empty()) return {};
    std::vector<fs::path> files;
    const fs::path h(home);
    const std::string shell = getEnvVar("SHELL");

    if (shell.find("zsh") != std::string::npos || fs::exists(h / ".zshrc")) {
        files.push_back(h / ".zshrc");
    }
    if (shell.find("bash") != std::string::npos || fs::exists(h / ".bashrc") || files.empty()) {
        files.push_back(h / ".bashrc");
    }
    files.push_back(h / ".profile");
    return files;
}

std::string readWholeFile(const fs::path& p) {
    std::ifstream in(p);
    if (!in) return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool writeWholeFile(const fs::path& p, const std::string& content) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << content;
    return out.good();
}

} // namespace

HostOs currentOs() {
#ifdef __linux__
    return HostOs::Linux;
#else
    return HostOs::Other;
#endif
}

std::string osDisplayName() {
#ifdef __linux__
    std::ifstream in("/etc/os-release");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("PRETTY_NAME=", 0) == 0) {
            std::string val = line.substr(12);
            if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
                val = val.substr(1, val.size() - 2);
            }
            if (!val.empty()) return val;
        }
    }
    return "Linux";
#else
    return "POSIX";
#endif
}

std::string exeExtension() {
    return "";
}

char pathListSeparator() {
    return ':';
}

std::string getEnvVar(const std::string& name) {
    const char* v = std::getenv(name.c_str());
    return v ? std::string(v) : "";
}

std::string homeDir() {
    return getEnvVar("HOME");
}

MemoryInfo queryMemoryInfo() {
    MemoryInfo info;
    std::ifstream in("/proc/meminfo");
    if (!in) return info;
    std::string key;
    uint64_t kb = 0;
    std::string unit;
    uint64_t memFree = 0;
    uint64_t memAvail = 0;
    while (in >> key >> kb >> unit) {
        if (key == "MemTotal:") info.totalMb = kb / 1024ULL;
        else if (key == "MemAvailable:") memAvail = kb / 1024ULL;
        else if (key == "MemFree:") memFree = kb / 1024ULL;
    }
    info.freeMb = memAvail > 0 ? memAvail : memFree;
    return info;
}

uint64_t queryFreeDiskMb(const std::string& path) {
    std::error_code ec;
    fs::path p = fs::path(expandPath(path));
    while (!p.empty() && !fs::exists(p, ec)) {
        fs::path parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    if (p.empty()) p = fs::current_path(ec);
    auto space = fs::space(p, ec);
    if (ec) return 0;
    return static_cast<uint64_t>(space.available / (1024ULL * 1024ULL));
}

unsigned int cpuCoreCount() {
    unsigned int c = std::thread::hardware_concurrency();
    return c > 0 ? c : 2;
}

std::string findExecutableInPath(const std::string& name) {
    if (name.empty()) return "";
    const std::string pathEnv = getEnvVar("PATH");
    size_t start = 0;
    while (start <= pathEnv.size()) {
        size_t pos = pathEnv.find(':', start);
        std::string dir = (pos == std::string::npos) ? pathEnv.substr(start) : pathEnv.substr(start, pos - start);
        if (!dir.empty()) {
            fs::path full = fs::path(dir) / name;
            if (::access(full.c_str(), X_OK) == 0 && !fs::is_directory(full)) {
                return full.string();
            }
        }
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return "";
}

bool isDirInPersistentPath(const std::string& dir) {
    const std::string target = expandPath(dir);
    const std::string normTarget = normalizePathForCompare(target, false);
    const std::string normHome = normalizePathForCompare(homeDir(), false);
    std::string homeExpr = target;
    if (!normHome.empty() && normTarget.rfind(normHome + "/", 0) == 0) {
        homeExpr = "$HOME" + normTarget.substr(normHome.size());
    }

    for (const auto& p : candidateShellProfiles()) {
        std::string content = readWholeFile(p);
        if (content.empty()) continue;
        std::istringstream iss(content);
        std::string line;
        while (std::getline(iss, line)) {
            if (line.find("PATH") != std::string::npos &&
                (line.find(homeExpr) != std::string::npos ||
                 line.find(target) != std::string::npos ||
                 line.find(normTarget) != std::string::npos)) {
                return true;
            }
        }
    }
    return false;
}

PathUpdateResult ensureDirInPersistentPath(const std::string& dir) {
    PathUpdateResult res;
    const std::string target = expandPath(dir);

    // Check current and persistent PATH first before touching any profile file.
    if (isDirInCurrentPath(target)) {
        res.ok = true;
        res.alreadyPresent = true;
        res.changed = false;
        res.message = "Already present in current PATH (no profile files modified).";
        return res;
    }

    auto profiles = candidateShellProfiles();
    if (profiles.empty()) {
        res.ok = false;
        res.message = "HOME is not set; cannot locate shell profile files.";
        return res;
    }

    std::vector<std::string> modified;
    bool allAlreadyPresent = true;

    for (const auto& p : profiles) {
        std::string content = readWholeFile(p);
        bool already = false;
        std::string updated = upsertPosixProfileBlock(content, target, already);
        if (!already) {
            allAlreadyPresent = false;
            if (!writeWholeFile(p, updated)) {
                res.ok = false;
                res.message = "Failed to write " + p.string();
                return res;
            }
            modified.push_back(p.filename().string());
        }
    }

    // Update current process PATH too
    std::string cur = getEnvVar("PATH");
    bool curAlready = false;
    std::string newCur = appendToPathList(cur, target, ':', false, curAlready);
    if (!curAlready) {
        ::setenv("PATH", newCur.c_str(), 1);
    }

    if (allAlreadyPresent) {
        res.ok = true;
        res.alreadyPresent = true;
        res.changed = false;
        res.message = "Already configured in shell profile(s).";
    } else {
        res.ok = true;
        res.alreadyPresent = false;
        res.changed = true;
        std::ostringstream oss;
        oss << "Added " << target << " to ";
        for (size_t i = 0; i < modified.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << "~/" << modified[i];
        }
        res.message = oss.str();
    }
    return res;
}

PathUpdateResult removeDirFromPersistentPath(const std::string& dir) {
    (void)dir;
    PathUpdateResult res;
    auto profiles = candidateShellProfiles();
    std::vector<std::string> modified;
    for (const auto& p : profiles) {
        if (!fs::exists(p)) continue;
        std::string content = readWholeFile(p);
        bool changed = false;
        std::string updated = removePosixProfileBlock(content, changed);
        if (changed) {
            if (!writeWholeFile(p, updated)) {
                res.ok = false;
                res.message = "Failed to update " + p.string();
                return res;
            }
            modified.push_back(p.filename().string());
        }
    }
    res.ok = true;
    res.changed = !modified.empty();
    if (modified.empty()) {
        res.message = "No PrismQuanta PATH entry found in shell profiles.";
    } else {
        std::ostringstream oss;
        oss << "Removed PrismQuanta PATH block from ";
        for (size_t i = 0; i < modified.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << "~/" << modified[i];
        }
        res.message = oss.str();
    }
    return res;
}

std::string quoteShellArg(const std::string& arg) {
    if (arg.empty()) return "''";
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

ProcessResult runCommand(const std::string& command,
                         const std::string& workingDir,
                         OutputLineCallback onLine,
                         std::atomic<bool>* cancelFlag) {
    ProcessResult result;
    int pipefd[2];
    if (::pipe(pipefd) != 0) {
        result.exitCode = -1;
        result.output = "Failed to create pipe.\n";
        return result;
    }

    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        result.exitCode = -1;
        result.output = "fork() failed.\n";
        return result;
    }

    if (pid == 0) {
        ::setsid();
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        ::dup2(pipefd[1], STDERR_FILENO);
        ::close(pipefd[1]);
        if (!workingDir.empty()) {
            if (::chdir(workingDir.c_str()) != 0) {
                _exit(127);
            }
        }
        ::execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }

    ::close(pipefd[1]);
    int flags = ::fcntl(pipefd[0], F_GETFL, 0);
    ::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

    std::string pendingLine;
    char buf[1024];
    bool eof = false;

    while (!eof) {
        if (cancelFlag && cancelFlag->load()) {
            ::kill(-pid, SIGTERM);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ::kill(-pid, SIGKILL);
            result.cancelled = true;
            break;
        }
        pollfd pfd{};
        pfd.fd = pipefd[0];
        pfd.events = POLLIN | POLLHUP;
        int prc = ::poll(&pfd, 1, 50);
        if (prc > 0) {
            ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
            if (n > 0) {
                result.output.append(buf, static_cast<size_t>(n));
                for (ssize_t i = 0; i < n; ++i) {
                    char c = buf[i];
                    if (c == '\r') continue;
                    if (c == '\n') {
                        if (onLine) onLine(pendingLine);
                        pendingLine.clear();
                    } else {
                        pendingLine.push_back(c);
                    }
                }
            } else if (n == 0) {
                eof = true;
            }
        }
    }

    if (!pendingLine.empty() && onLine) {
        onLine(pendingLine);
    }

    ::close(pipefd[0]);
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (result.cancelled) {
        result.exitCode = 130;
    } else if (WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    } else {
        result.exitCode = 1;
    }
    return result;
}

int runInteractiveCommand(const std::string& command, const std::string& workingDir) {
    pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (!workingDir.empty()) {
            if (::chdir(workingDir.c_str()) != 0) _exit(127);
        }
        ::execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 1;
}

TerminalGuard::TerminalGuard() = default;

TerminalGuard::~TerminalGuard() {
    leave();
}

bool TerminalGuard::enter() {
    if (active_) return true;
    if (!::isatty(STDIN_FILENO) || !::isatty(STDOUT_FILENO)) {
        return false;
    }
    if (::tcgetattr(STDIN_FILENO, &g_origTermios) != 0) {
        return false;
    }
    g_savedTermios = true;
    termios raw = g_origTermios;
    raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_iflag &= ~(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) {
        return false;
    }
    std::signal(SIGWINCH, handleWinch);
    writeStdout("\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H");
    active_ = true;
    return true;
}

void TerminalGuard::leave() {
    if (!active_) return;
    writeStdout("\x1b[0m\x1b[?25h\x1b[?1049l");
    if (g_savedTermios) {
        ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_origTermios);
    }
    active_ = false;
}

TermSize getTerminalSize() {
    TermSize sz;
    winsize ws{};
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        sz.cols = ws.ws_col;
        sz.rows = ws.ws_row;
    }
    if (sz.cols < 40) sz.cols = 80;
    if (sz.rows < 15) sz.rows = 24;
    return sz;
}

KeyEvent pollKey(int timeoutMs) {
    KeyEvent ev;
    if (g_gotWinch) {
        g_gotWinch = 0;
        ev.type = KeyType::Resize;
        return ev;
    }
    pollfd pfd{};
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    int rc = ::poll(&pfd, 1, timeoutMs);
    if (g_gotWinch) {
        g_gotWinch = 0;
        ev.type = KeyType::Resize;
        return ev;
    }
    if (rc <= 0) return ev;

    unsigned char c = 0;
    if (::read(STDIN_FILENO, &c, 1) != 1) return ev;

    if (c == 3) {
        ev.type = KeyType::Char;
        ev.ch = 3;
        return ev;
    }
    if (c == '\r' || c == '\n') {
        ev.type = KeyType::Enter;
        return ev;
    }
    if (c == '\t') {
        ev.type = KeyType::Tab;
        return ev;
    }
    if (c == 127 || c == 8) {
        ev.type = KeyType::Backspace;
        return ev;
    }
    if (c == 27) {
        pollfd seqFd{};
        seqFd.fd = STDIN_FILENO;
        seqFd.events = POLLIN;
        if (::poll(&seqFd, 1, 25) <= 0) {
            ev.type = KeyType::Escape;
            return ev;
        }
        unsigned char seq[4] = {0};
        ssize_t n = ::read(STDIN_FILENO, seq, sizeof(seq));
        if (n >= 2 && seq[0] == '[') {
            if (seq[1] == 'A') { ev.type = KeyType::Up; return ev; }
            if (seq[1] == 'B') { ev.type = KeyType::Down; return ev; }
            if (seq[1] == 'C') { ev.type = KeyType::Right; return ev; }
            if (seq[1] == 'D') { ev.type = KeyType::Left; return ev; }
            if (seq[1] == 'H') { ev.type = KeyType::Home; return ev; }
            if (seq[1] == 'F') { ev.type = KeyType::End; return ev; }
            if (n >= 3 && seq[2] == '~') {
                if (seq[1] == '3') { ev.type = KeyType::Delete; return ev; }
                if (seq[1] == '5') { ev.type = KeyType::PageUp; return ev; }
                if (seq[1] == '6') { ev.type = KeyType::PageDown; return ev; }
                if (seq[1] == '1' || seq[1] == '7') { ev.type = KeyType::Home; return ev; }
                if (seq[1] == '4' || seq[1] == '8') { ev.type = KeyType::End; return ev; }
            }
        }
        ev.type = KeyType::Escape;
        return ev;
    }
    if (c >= 32 && c < 127) {
        ev.type = KeyType::Char;
        ev.ch = static_cast<char>(c);
        return ev;
    }
    return ev;
}

bool supportsAnsiColor() {
    if (!getEnvVar("NO_COLOR").empty()) return false;
    return isStdoutTty();
}

bool isStdoutTty() {
    return ::isatty(STDOUT_FILENO) == 1;
}

void writeStdout(const std::string& data) {
    if (data.empty()) return;
    size_t offset = 0;
    while (offset < data.size()) {
        ssize_t w = ::write(STDOUT_FILENO, data.data() + offset, data.size() - offset);
        if (w <= 0) break;
        offset += static_cast<size_t>(w);
    }
}

} // namespace pq::platform

#endif // !_WIN32
