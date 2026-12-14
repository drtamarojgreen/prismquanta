// Cross-platform isolated Sorrel SDD scenario runner (Windows & Linux).
// Exit status: 0 all passed, 1 some failed, 2 untrustworthy / malformed facts.

#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "sdd.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <csignal>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace Sorrel::Sdd;
using Util::FactReader;
using Util::Scenario;
using Util::ScenarioFile;

namespace Sorrel {
namespace Sdd {

static std::map<std::string, Card>& cards() {
    static std::map<std::string, Card> registry;
    return registry;
}

CardRegistration::CardRegistration(const std::string& name, Card card) {
    cards()[name] = std::move(card);
}

void Context::send(const std::string& line) {
    if (reporter_) {
        reporter_(line);
    }
}

static std::string oneLine(std::string text) {
    for (char& c : text) {
        if (c == '\n' || c == '\r') c = ' ';
    }
    return text;
}

std::string Context::given(const std::string& key) {
    auto it = scenario_.given.find(key);
    if (it == scenario_.given.end()) {
        send("FAIL card asked for a fact the file does not give: " + key);
        return "";
    }
    read_.insert(key);
    return it->second;
}

void Context::actual(const std::string& key, const std::string& value) {
    auto it = scenario_.expected.find(key);
    if (it == scenario_.expected.end()) {
        send("FAIL card reported something the file does not expect: " + key + " = " + oneLine(value));
        return;
    }
    if (!reported_.insert(key).second) {
        send("FAIL card reported twice: " + key);
        return;
    }
    if (it->second == value) {
        send("OK " + key);
    } else {
        send("FAIL " + key + ": expected [" + it->second + "], got [" + oneLine(value) + "]");
    }
}

std::string Context::newOutput() {
    std::cout.flush();
    std::cerr.flush();
    std::ifstream in(stdout_path_, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(output_offset_));
    std::stringstream content;
    content << in.rdbuf();
    const std::string text = content.str();
    output_offset_ += text.size();
    return text;
}

void Context::finish() {
    for (const auto& entry : scenario_.given) {
        if (!read_.count(entry.first)) {
            send("FAIL fact never used: " + entry.first);
        }
    }
    for (const auto& entry : scenario_.expected) {
        if (!reported_.count(entry.first)) {
            send("FAIL expectation never evaluated: " + entry.first);
        }
    }
    send("DONE");
}

std::vector<std::string> splitList(const std::string& text) {
    std::vector<std::string> out;
    if (text.empty()) return out;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ',')) {
        out.push_back(item);
    }
    return out;
}

std::string joinList(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        out += (i ? "," : "") + items[i];
    }
    return out;
}

} // namespace Sdd
} // namespace Sorrel

namespace {

struct Outcome {
    bool passed = false;
    std::vector<std::string> problems;
};

#ifdef _WIN32

void winAbortHandler(int) {
    _exit(134);
}

void winSegvHandler(int) {
    _exit(139);
}

LONG WINAPI winUnhandledExceptionFilter(EXCEPTION_POINTERS*) {
    _exit(139);
}

std::string quoteWindowsArg(const std::string& arg) {
    if (arg.empty()) return "\"\"";
    bool needsQuotes = arg.find_first_of(" \t\n\v\"") != std::string::npos;
    if (!needsQuotes) return arg;
    std::string out = "\"";
    size_t backslashes = 0;
    for (char c : arg) {
        if (c == '\\') {
            ++backslashes;
        } else if (c == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
            backslashes = 0;
        } else {
            out.append(backslashes, '\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, '\\');
    out.push_back('"');
    return out;
}

fs::path makeTempDirectory() {
    const fs::path base = fs::temp_directory_path();
    std::random_device rd;
    std::mt19937_64 gen(rd() ^ static_cast<uint64_t>(GetCurrentProcessId()));
    std::uniform_int_distribution<uint64_t> dist;
    for (int attempt = 0; attempt < 100; ++attempt) {
        fs::path candidate = base / ("pq_inst_sdd_" + std::to_string(dist(gen)));
        std::error_code ec;
        if (fs::create_directory(candidate, ec)) return candidate;
    }
    return {};
}

int runChildMode(const std::string& factsPath,
                 size_t scenarioIndex,
                 const fs::path& workDir,
                 const fs::path& repoRoot,
                 const fs::path& reportPath) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetUnhandledExceptionFilter(winUnhandledExceptionFilter);
    std::signal(SIGABRT, winAbortHandler);
    std::signal(SIGSEGV, winSegvHandler);

    const ScenarioFile file = FactReader::readScenarios(factsPath);
    if (scenarioIndex >= file.scenarios.size()) _exit(94);
    const Scenario& scenario = file.scenarios[scenarioIndex];
    auto cardIt = cards().find(scenario.card);
    if (cardIt == cards().end()) _exit(95);

    std::error_code ec;
    fs::current_path(workDir, ec);
    if (ec) _exit(90);

    const std::string output_path = (workDir / ".sdd_stdout").string();
    if (!std::freopen(output_path.c_str(), "a", stdout)) _exit(91);
    if (!std::freopen(output_path.c_str(), "a", stderr)) _exit(92);

    auto appendReport = [&](const std::string& line) {
        std::ofstream rep(reportPath, std::ios::app | std::ios::binary);
        rep << line << "\n";
        rep.flush();
    };

    Context context(scenario, appendReport, output_path, repoRoot);
    try {
        cardIt->second(context);
    } catch (const std::exception& error) {
        appendReport(std::string("FAIL threw an exception: ") + error.what());
        _exit(93);
    } catch (...) {
        appendReport("FAIL threw an unknown exception");
        _exit(93);
    }
    context.finish();
    std::cout.flush();
    std::cerr.flush();
    std::exit(0);
}

Outcome runScenario(const std::string& factsPath,
                    size_t scenarioIndex,
                    const Scenario& scenario,
                    const fs::path& repoRoot) {
    Outcome outcome;
    const fs::path directory = makeTempDirectory();
    if (directory.empty()) {
        outcome.problems.push_back("could not create a temporary directory");
        return outcome;
    }
    const fs::path reportPath = directory / ".sdd_report";
    const fs::path workDir = directory / "work";
    std::error_code ec;
    fs::create_directories(workDir, ec);

    char exePathBuf[MAX_PATH];
    DWORD len = GetModuleFileNameA(nullptr, exePathBuf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        outcome.problems.push_back("could not resolve runner executable path");
        fs::remove_all(directory, ec);
        return outcome;
    }

    const fs::path absFacts = fs::weakly_canonical(factsPath, ec);
    std::string cmd =
        quoteWindowsArg(exePathBuf) + " --sdd-internal-child " +
        quoteWindowsArg(absFacts.string()) + " " +
        std::to_string(scenarioIndex) + " " +
        quoteWindowsArg(workDir.string()) + " " +
        quoteWindowsArg(repoRoot.string()) + " " +
        quoteWindowsArg(reportPath.string());

    std::vector<char> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back('\0');

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::cout.flush();
    std::cerr.flush();

    if (!CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        outcome.problems.push_back("could not launch scenario process");
        fs::remove_all(directory, ec);
        return outcome;
    }

    const DWORD waitMs = static_cast<DWORD>(scenario.timeout_sec) * 1000UL;
    const DWORD waitResult = WaitForSingleObject(pi.hProcess, waitMs);
    bool hung = false;
    DWORD exitCode = 0;

    if (waitResult == WAIT_TIMEOUT) {
        hung = true;
        TerminateProcess(pi.hProcess, 124);
        WaitForSingleObject(pi.hProcess, 5000);
    } else {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::string report;
    {
        std::ifstream repIn(reportPath, std::ios::binary);
        std::ostringstream ss;
        ss << repIn.rdbuf();
        report = ss.str();
    }

    std::stringstream lines(report);
    std::string line;
    bool done = false;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "DONE") done = true;
        else if (line.rfind("FAIL ", 0) == 0) outcome.problems.push_back(line.substr(5));
    }

    if (hung) {
        outcome.problems.push_back("HUNG: no result within " + std::to_string(scenario.timeout_sec) + " seconds");
    } else if (exitCode == 134 || exitCode == 3) {
        outcome.problems.push_back("CRASHED: Aborted");
    } else if (exitCode == 139 || exitCode >= 0x80000000UL) {
        outcome.problems.push_back("CRASHED: Access violation / signal");
    } else if (!done && outcome.problems.empty()) {
        outcome.problems.push_back("stopped early, with exit status " + std::to_string(exitCode));
    } else if (!done && exitCode != 93) {
        outcome.problems.push_back("stopped early, with exit status " + std::to_string(exitCode));
    } else if (done && exitCode != 0) {
        outcome.problems.push_back("failed while exiting, with status " + std::to_string(exitCode));
    }

    outcome.passed = outcome.problems.empty();
    fs::remove_all(directory, ec);
    return outcome;
}

#else

[[noreturn]] void runInChild(const Scenario& scenario,
                             const Card& card,
                             int report_fd,
                             const fs::path& directory,
                             const fs::path& repoRoot) {
    if (::chdir(directory.c_str()) != 0) _exit(90);
    const std::string output_path = (directory / ".sdd_stdout").string();
    if (!std::freopen(output_path.c_str(), "a", stdout)) _exit(91);
    if (!std::freopen(output_path.c_str(), "a", stderr)) _exit(92);
    ::alarm(static_cast<unsigned>(scenario.timeout_sec));

    auto writePipe = [&](const std::string& line) {
        std::string out = line + "\n";
        ssize_t ignored = ::write(report_fd, out.data(), out.size());
        (void)ignored;
    };

    Context context(scenario, writePipe, output_path, repoRoot);
    try {
        card(context);
    } catch (const std::exception& error) {
        writePipe(std::string("FAIL threw an exception: ") + error.what());
        _exit(93);
    } catch (...) {
        writePipe("FAIL threw an unknown exception");
        _exit(93);
    }
    context.finish();
    std::cout.flush();
    std::cerr.flush();
    std::exit(0);
}

Outcome runScenario(const std::string&,
                    size_t,
                    const Scenario& scenario,
                    const fs::path& repoRoot) {
    Outcome outcome;
    auto cardIt = cards().find(scenario.card);
    if (cardIt == cards().end()) {
        outcome.problems.push_back("no card named " + scenario.card);
        return outcome;
    }

    char name[] = "/tmp/pq_inst_sdd_XXXXXX";
    if (!::mkdtemp(name)) {
        outcome.problems.push_back("could not create a temporary directory");
        return outcome;
    }
    const fs::path directory = name;
    int fds[2];
    if (::pipe(fds) != 0) {
        outcome.problems.push_back("could not create a pipe");
        return outcome;
    }
    std::cout.flush();
    const pid_t pid = ::fork();
    if (pid < 0) {
        outcome.problems.push_back("could not fork");
        return outcome;
    }
    if (pid == 0) {
        ::close(fds[0]);
        runInChild(scenario, cardIt->second, fds[1], directory, repoRoot);
    }
    ::close(fds[1]);
    std::string report;
    char buffer[4096];
    ssize_t count;
    while ((count = ::read(fds[0], buffer, sizeof(buffer))) > 0) {
        report.append(buffer, static_cast<size_t>(count));
    }
    ::close(fds[0]);
    int status = 0;
    ::waitpid(pid, &status, 0);

    std::stringstream lines(report);
    std::string line;
    bool done = false;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "DONE") done = true;
        else if (line.rfind("FAIL ", 0) == 0) outcome.problems.push_back(line.substr(5));
    }
    if (WIFSIGNALED(status)) {
        const int signal_number = WTERMSIG(status);
        outcome.problems.push_back(signal_number == SIGALRM
            ? "HUNG: no result within " + std::to_string(scenario.timeout_sec) + " seconds"
            : std::string("CRASHED: ") + ::strsignal(signal_number));
    } else if (!done && outcome.problems.empty()) {
        outcome.problems.push_back("stopped early, with exit status " + std::to_string(WEXITSTATUS(status)));
    } else if (!done && WEXITSTATUS(status) != 93) {
        outcome.problems.push_back("stopped early, with exit status " + std::to_string(WEXITSTATUS(status)));
    } else if (done && WEXITSTATUS(status) != 0) {
        outcome.problems.push_back("failed while exiting, with status " + std::to_string(WEXITSTATUS(status)));
    }
    outcome.passed = outcome.problems.empty();

    std::error_code ignored;
    fs::remove_all(directory, ignored);
    return outcome;
}

#endif

} // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    if (argc == 7 && std::string(argv[1]) == "--sdd-internal-child") {
        return runChildMode(argv[2],
                            static_cast<size_t>(std::stoull(argv[3])),
                            fs::path(argv[4]),
                            fs::path(argv[5]),
                            fs::path(argv[6]));
    }
#endif

    fs::path repoRoot = fs::current_path();
    std::vector<std::string> factsFiles;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--repo" && i + 1 < argc) {
            repoRoot = fs::weakly_canonical(fs::path(argv[++i]));
        } else {
            factsFiles.push_back(arg);
        }
    }

    if (factsFiles.empty()) {
        std::cerr << "Usage: " << argv[0] << " [--repo <path>] <facts file>..." << std::endl;
        return 2;
    }

    bool trustworthy = true;
    int passed = 0;
    int failed = 0;

    for (const auto& factsPath : factsFiles) {
        const ScenarioFile file = FactReader::readScenarios(factsPath);
        for (const auto& error : file.errors) {
            std::cerr << "Error: " << error << std::endl;
            trustworthy = false;
        }
        std::cout << "\n" << factsPath;
        if (!file.situation.empty()) std::cout << " (" << file.situation << ")";
        std::cout << std::endl;

        for (size_t idx = 0; idx < file.scenarios.size(); ++idx) {
            const auto& scenario = file.scenarios[idx];
            auto card = cards().find(scenario.card);
            if (card == cards().end()) {
                std::cerr << "Error: no card named " << scenario.card << " for '" << scenario.name << "'" << std::endl;
                trustworthy = false;
                continue;
            }
            const Outcome outcome = runScenario(factsPath, idx, scenario, repoRoot);
            std::cout << (outcome.passed ? "  PASS  " : "  FAIL  ")
                      << scenario.name << "  [" << scenario.spec << "]" << std::endl;
            for (const auto& problem : outcome.problems) {
                std::cout << "        " << problem << std::endl;
            }
            if (outcome.passed) ++passed;
            else ++failed;
        }
    }

    std::cout << "\nSDD: " << passed << " passed, " << failed << " failed, of " << (passed + failed) << " scenarios." << std::endl;
    if (!trustworthy) {
        std::cerr << "The facts could not all be read, so this result cannot be trusted." << std::endl;
        return 2;
    }
    return failed > 0 ? 1 : 0;
}
