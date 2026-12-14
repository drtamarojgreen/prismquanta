#ifdef _WIN32

#include "platform/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace pq::platform {

namespace {

DWORD g_origOutMode = 0;
DWORD g_origInMode = 0;
UINT g_origOutCp = 0;
bool g_savedModes = false;

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

bool readUserPathRegistry(std::string& outPath, DWORD& outType) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD sizeBytes = 0;
    outType = REG_EXPAND_SZ;
    LONG rc = RegQueryValueExW(hKey, L"Path", nullptr, &outType, nullptr, &sizeBytes);
    if (rc == ERROR_FILE_NOT_FOUND) {
        RegCloseKey(hKey);
        outPath.clear();
        outType = REG_EXPAND_SZ;
        return true;
    }
    if (rc != ERROR_SUCCESS || sizeBytes == 0) {
        RegCloseKey(hKey);
        return false;
    }
    std::wstring buf(sizeBytes / sizeof(wchar_t) + 1, L'\0');
    rc = RegQueryValueExW(hKey, L"Path", nullptr, &outType, reinterpret_cast<LPBYTE>(&buf[0]), &sizeBytes);
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS) {
        return false;
    }
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    outPath = wideToUtf8(buf);
    return true;
}

bool writeUserPathRegistry(const std::string& newPath, DWORD valueType) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring w = utf8ToWide(newPath);
    DWORD bytes = static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t));
    DWORD regType = (valueType == REG_SZ || valueType == REG_EXPAND_SZ) ? valueType : REG_EXPAND_SZ;
    LONG rc = RegSetValueExW(hKey, L"Path", 0, regType, reinterpret_cast<const BYTE*>(w.c_str()), bytes);
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS) {
        return false;
    }
    DWORD_PTR result = 0;
    SendMessageTimeoutW(HWND_BROADCAST,
                        WM_SETTINGCHANGE,
                        0,
                        reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG,
                        2000,
                        &result);
    return true;
}

} // namespace

HostOs currentOs() {
    return HostOs::Windows;
}

std::string osDisplayName() {
    return "Windows (native)";
}

std::string exeExtension() {
    return ".exe";
}

char pathListSeparator() {
    return ';';
}

std::string getEnvVar(const std::string& name) {
    std::wstring wname = utf8ToWide(name);
    DWORD needed = GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
    if (needed == 0) return "";
    std::wstring buf(needed, L'\0');
    DWORD got = GetEnvironmentVariableW(wname.c_str(), &buf[0], needed);
    if (got == 0) return "";
    buf.resize(got);
    return wideToUtf8(buf);
}

std::string homeDir() {
    std::string p = getEnvVar("USERPROFILE");
    if (!p.empty()) return p;
    std::string drive = getEnvVar("HOMEDRIVE");
    std::string hpath = getEnvVar("HOMEPATH");
    if (!drive.empty() && !hpath.empty()) return drive + hpath;
    return getEnvVar("HOME");
}

MemoryInfo queryMemoryInfo() {
    MemoryInfo info;
    MEMORYSTATUSEX st{};
    st.dwLength = sizeof(st);
    if (GlobalMemoryStatusEx(&st)) {
        info.totalMb = static_cast<uint64_t>(st.ullTotalPhys / (1024ULL * 1024ULL));
        info.freeMb = static_cast<uint64_t>(st.ullAvailPhys / (1024ULL * 1024ULL));
    }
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
    std::vector<std::string> candidates = {name};
    if (name.find('.') == std::string::npos) {
        candidates.push_back(name + ".exe");
        candidates.push_back(name + ".cmd");
        candidates.push_back(name + ".bat");
    }

    const std::string pathEnv = getEnvVar("PATH");
    size_t start = 0;
    std::error_code ec;
    while (start <= pathEnv.size()) {
        size_t pos = pathEnv.find(';', start);
        std::string dir = (pos == std::string::npos) ? pathEnv.substr(start) : pathEnv.substr(start, pos - start);
        if (!dir.empty()) {
            if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') {
                dir = dir.substr(1, dir.size() - 2);
            }
            for (const auto& cand : candidates) {
                fs::path full = fs::path(dir) / cand;
                if (fs::is_regular_file(full, ec)) {
                    return full.string();
                }
            }
        }
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return "";
}

bool isDirInPersistentPath(const std::string& dir) {
    std::string regPath;
    DWORD regType = REG_EXPAND_SZ;
    if (!readUserPathRegistry(regPath, regType)) {
        return false;
    }
    return pathListContains(regPath, expandPath(dir), ';', true);
}

PathUpdateResult ensureDirInPersistentPath(const std::string& dir) {
    PathUpdateResult res;
    const std::string target = expandPath(dir);

    // Always check current process PATH and persistent user PATH first.
    if (isDirInCurrentPath(target)) {
        res.ok = true;
        res.alreadyPresent = true;
        res.changed = false;
        res.message = "Already present in current PATH (no changes made).";
        return res;
    }

    std::string regPath;
    DWORD regType = REG_EXPAND_SZ;
    if (!readUserPathRegistry(regPath, regType)) {
        res.ok = false;
        res.message = "Could not read HKCU\\Environment\\Path.";
        return res;
    }

    bool already = false;
    std::string updated = appendToPathList(regPath, target, ';', true, already);
    if (already) {
        res.ok = true;
        res.alreadyPresent = true;
        res.changed = false;
        res.message = "Already present in user PATH (open a fresh terminal to use it).";
        return res;
    }

    if (!writeUserPathRegistry(updated, regType)) {
        res.ok = false;
        res.message = "Failed to update HKCU\\Environment\\Path.";
        return res;
    }

    // Also update current process PATH so subsequent probes see it immediately.
    std::string cur = getEnvVar("PATH");
    bool curAlready = false;
    std::string newCur = appendToPathList(cur, target, ';', true, curAlready);
    if (!curAlready) {
        SetEnvironmentVariableW(L"PATH", utf8ToWide(newCur).c_str());
    }

    res.ok = true;
    res.alreadyPresent = false;
    res.changed = true;
    res.message = "Added " + target + " to user PATH (HKCU\\Environment).";
    return res;
}

PathUpdateResult removeDirFromPersistentPath(const std::string& dir) {
    PathUpdateResult res;
    const std::string target = expandPath(dir);
    std::string regPath;
    DWORD regType = REG_EXPAND_SZ;
    if (!readUserPathRegistry(regPath, regType)) {
        res.ok = false;
        res.message = "Could not read HKCU\\Environment\\Path.";
        return res;
    }
    bool changed = false;
    std::string updated = removeFromPathList(regPath, target, ';', true, changed);
    if (!changed) {
        res.ok = true;
        res.changed = false;
        res.message = "Install directory was not in user PATH.";
        return res;
    }
    if (!writeUserPathRegistry(updated, regType)) {
        res.ok = false;
        res.message = "Failed to update HKCU\\Environment\\Path.";
        return res;
    }
    res.ok = true;
    res.changed = true;
    res.message = "Removed " + target + " from user PATH.";
    return res;
}

std::string quoteShellArg(const std::string& arg) {
    if (arg.empty()) return "\"\"";
    bool needsQuotes = arg.find_first_of(" \t\"&|<>^") != std::string::npos;
    if (!needsQuotes) return arg;
    std::string out = "\"";
    for (char c : arg) {
        if (c == '"') out += "\\\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

ProcessResult runCommand(const std::string& command,
                         const std::string& workingDir,
                         OutputLineCallback onLine,
                         std::atomic<bool>* cancelFlag) {
    ProcessResult result;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        result.exitCode = -1;
        result.output = "Failed to create output pipe.\n";
        return result;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    std::wstring cmdLine = utf8ToWide("cmd.exe /d /s /c \"" + command + "\"");
    std::wstring workDirW = workingDir.empty() ? L"" : utf8ToWide(workingDir);

    BOOL ok = CreateProcessW(
        nullptr,
        &cmdLine[0],
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        workingDir.empty() ? nullptr : workDirW.c_str(),
        &si,
        &pi);

    CloseHandle(writePipe);

    if (!ok) {
        CloseHandle(readPipe);
        result.exitCode = -1;
        result.output = "Failed to spawn command: " + command + "\n";
        return result;
    }

    std::string pendingLine;
    char buf[1024];

    auto flushLines = [&](const char* data, DWORD len) {
        result.output.append(data, len);
        for (DWORD i = 0; i < len; ++i) {
            char c = data[i];
            if (c == '\r') continue;
            if (c == '\n') {
                if (onLine) onLine(pendingLine);
                pendingLine.clear();
            } else {
                pendingLine.push_back(c);
            }
        }
    };

    while (true) {
        if (cancelFlag && cancelFlag->load()) {
            TerminateProcess(pi.hProcess, 130);
            result.cancelled = true;
            break;
        }
        DWORD avail = 0;
        if (PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD toRead = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
            DWORD readNow = 0;
            if (ReadFile(readPipe, buf, toRead, &readNow, nullptr) && readNow > 0) {
                flushLines(buf, readNow);
            }
            continue;
        }

        DWORD waitRc = WaitForSingleObject(pi.hProcess, 25);
        if (waitRc == WAIT_OBJECT_0) {
            // Drain any remaining bytes in pipe
            while (PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                DWORD toRead = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
                DWORD readNow = 0;
                if (!ReadFile(readPipe, buf, toRead, &readNow, nullptr) || readNow == 0) break;
                flushLines(buf, readNow);
            }
            break;
        }
    }

    if (!pendingLine.empty() && onLine) {
        onLine(pendingLine);
    }

    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    result.exitCode = result.cancelled ? 130 : static_cast<int>(exitCode);

    CloseHandle(readPipe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return result;
}

int runInteractiveCommand(const std::string& command, const std::string& workingDir) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    std::wstring cmdLine = utf8ToWide("cmd.exe /d /s /c \"" + command + "\"");
    std::wstring workDirW = workingDir.empty() ? L"" : utf8ToWide(workingDir);

    if (!CreateProcessW(nullptr,
                        &cmdLine[0],
                        nullptr,
                        nullptr,
                        TRUE,
                        0,
                        nullptr,
                        workingDir.empty() ? nullptr : workDirW.c_str(),
                        &si,
                        &pi)) {
        return -1;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(exitCode);
}

TerminalGuard::TerminalGuard() = default;

TerminalGuard::~TerminalGuard() {
    leave();
}

bool TerminalGuard::enter() {
    if (active_) return true;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE || hIn == INVALID_HANDLE_VALUE) {
        return false;
    }
    if (!GetConsoleMode(hOut, &g_origOutMode) || !GetConsoleMode(hIn, &g_origInMode)) {
        return false;
    }
    g_origOutCp = GetConsoleOutputCP();
    g_savedModes = true;

    SetConsoleOutputCP(CP_UTF8);
    DWORD outMode = g_origOutMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
    SetConsoleMode(hOut, outMode);

    DWORD inMode = (g_origInMode | ENABLE_WINDOW_INPUT) &
                   ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT);
    SetConsoleMode(hIn, inMode);

    writeStdout("\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H");
    active_ = true;
    return true;
}

void TerminalGuard::leave() {
    if (!active_) return;
    writeStdout("\x1b[0m\x1b[?25h\x1b[?1049l");
    if (g_savedModes) {
        SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), g_origOutMode);
        SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_origInMode);
        SetConsoleOutputCP(g_origOutCp);
    }
    active_ = false;
}

TermSize getTerminalSize() {
    TermSize sz;
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
        sz.cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        sz.rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    }
    if (sz.cols < 40) sz.cols = 80;
    if (sz.rows < 15) sz.rows = 24;
    return sz;
}

KeyEvent pollKey(int timeoutMs) {
    KeyEvent ev;
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hIn == INVALID_HANDLE_VALUE) return ev;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (true) {
        auto now = std::chrono::steady_clock::now();
        DWORD waitMs = 0;
        if (now < deadline) {
            waitMs = static_cast<DWORD>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        }
        DWORD rc = WaitForSingleObject(hIn, waitMs);
        if (rc != WAIT_OBJECT_0) {
            return ev;
        }
        INPUT_RECORD rec{};
        DWORD readCount = 0;
        if (!ReadConsoleInputW(hIn, &rec, 1, &readCount) || readCount == 0) {
            return ev;
        }
        if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            ev.type = KeyType::Resize;
            return ev;
        }
        if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown) {
            const WORD vk = rec.Event.KeyEvent.wVirtualKeyCode;
            const wchar_t wc = rec.Event.KeyEvent.uChar.UnicodeChar;
            const bool ctrl = (rec.Event.KeyEvent.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;

            if (ctrl && (vk == 'C' || wc == 3)) {
                ev.type = KeyType::Char;
                ev.ch = 3;
                return ev;
            }
            switch (vk) {
                case VK_UP: ev.type = KeyType::Up; return ev;
                case VK_DOWN: ev.type = KeyType::Down; return ev;
                case VK_LEFT: ev.type = KeyType::Left; return ev;
                case VK_RIGHT: ev.type = KeyType::Right; return ev;
                case VK_PRIOR: ev.type = KeyType::PageUp; return ev;
                case VK_NEXT: ev.type = KeyType::PageDown; return ev;
                case VK_HOME: ev.type = KeyType::Home; return ev;
                case VK_END: ev.type = KeyType::End; return ev;
                case VK_RETURN: ev.type = KeyType::Enter; return ev;
                case VK_BACK: ev.type = KeyType::Backspace; return ev;
                case VK_DELETE: ev.type = KeyType::Delete; return ev;
                case VK_TAB: ev.type = KeyType::Tab; return ev;
                case VK_ESCAPE: ev.type = KeyType::Escape; return ev;
                default: break;
            }
            if (wc >= 32 && wc < 127) {
                ev.type = KeyType::Char;
                ev.ch = static_cast<char>(wc);
                return ev;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return ev;
        }
    }
}

bool supportsAnsiColor() {
    if (!getEnvVar("NO_COLOR").empty()) return false;
    return isStdoutTty();
}

bool isStdoutTty() {
    DWORD mode = 0;
    return GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) != 0;
}

void writeStdout(const std::string& data) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    if (hOut != INVALID_HANDLE_VALUE && isStdoutTty()) {
        WriteFile(hOut, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    } else {
        std::cout << data << std::flush;
    }
}

} // namespace pq::platform

#endif // _WIN32
