// prismquanta_interface.cpp
// PrismQuanta - Offline Autonomous LLM Scheduler with Governance & Logging

#include "Config.h"
#include "pq_daemon.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct InterfaceSettings {
    std::string logFile = "logs/interface.log";
    std::string promptFile = "prompts/input_prompt.txt";
    std::string timeoutMarker = "logs/.timeout";
    std::string rulesFile = "config/rules.txt";
    std::string priorityFile = "config/priorities.txt";
    std::string tasksXmlFile = "rules/pql_sample.xml";
    int pollIntervalSec = 60;
    int timeoutDurationSec = 7200;
    int maxRetries = 3;
};

std::string formatCurrentTime() {
    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &now);
#else
    localtime_r(&now, &tmBuf);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmBuf);
    return std::string(buf);
}

void writeLog(const InterfaceSettings& settings, const std::string& entry) {
    std::error_code ec;
    fs::path logPath(settings.logFile);
    if (logPath.has_parent_path() && !fs::exists(logPath.parent_path(), ec)) {
        fs::create_directories(logPath.parent_path(), ec);
    }
    std::ofstream log(settings.logFile, std::ios_base::app);
    if (log.is_open()) {
        log << "[" << formatCurrentTime() << "] " << entry << "\n";
    }
}

bool isInTimeout(const InterfaceSettings& settings) {
    std::error_code ec;
    if (!fs::exists(settings.timeoutMarker, ec)) {
        return false;
    }

    auto lastModified = fs::last_write_time(settings.timeoutMarker, ec);
    if (ec) {
        return false;
    }
    auto now = fs::file_time_type::clock::now();
    auto diff = std::chrono::duration_cast<std::chrono::seconds>(now - lastModified).count();

    if (diff < settings.timeoutDurationSec) {
        writeLog(settings, "Timeout marker active. Skipping task execution.");
        return true;
    }
    fs::remove(settings.timeoutMarker, ec);
    writeLog(settings, "Timeout expired. Removed timeout marker.");
    return false;
}

void activateTimeout(const InterfaceSettings& settings) {
    std::error_code ec;
    fs::path markerPath(settings.timeoutMarker);
    if (markerPath.has_parent_path()) {
        fs::create_directories(markerPath.parent_path(), ec);
    }
    std::ofstream out(settings.timeoutMarker, std::ios::trunc);
    if (out.is_open()) {
        out << "timeout " << formatCurrentTime() << "\n";
    }
    writeLog(settings, "Timeout marker activated.");
}

InterfaceSettings buildSettingsFromConfig(const Config& config) {
    InterfaceSettings s;
    if (auto v = config.getString("LOG_FILE")) s.logFile = *v;
    if (auto v = config.getString("PROMPT_FILE")) s.promptFile = *v;
    if (auto v = config.getString("TIMEOUT_MARKER")) s.timeoutMarker = *v;
    if (auto v = config.getString("RULES_FILE")) s.rulesFile = *v;
    if (auto v = config.getString("PRIORITY_FILE")) s.priorityFile = *v;
    if (auto v = config.getString("TASKS_XML_FILE")) {
        if (fs::exists(*v)) {
            s.tasksXmlFile = *v;
        }
    }
    if (auto v = config.getInt("POLL_INTERVAL_SEC")) s.pollIntervalSec = (*v > 0) ? *v : 60;
    if (auto v = config.getInt("TIMEOUT_DURATION_SEC")) s.timeoutDurationSec = (*v > 0) ? *v : 7200;
    return s;
}

bool runScheduledCycle(const Config& config,
                       const InterfaceSettings& settings,
                       const std::string& taskIdFilter) {
    writeLog(settings, "Starting scheduled PrismQuanta execution cycle.");

    const auto priorities = loadPriorityTable(settings.priorityFile);
    writeLog(settings, "Loaded " + std::to_string(priorities.size()) + " task priorities from " + settings.priorityFile);

    RuleEngine ruleCheck(config);
    if (ruleCheck.rules().empty()) {
        ruleCheck.loadRulesFile(settings.rulesFile);
    }
    writeLog(settings, "Loaded " + std::to_string(ruleCheck.rules().size()) + " governance rules from " + settings.rulesFile);

    Scheduler scheduler(config);
    scheduler.setTasksFile(settings.tasksXmlFile);
    scheduler.setRulesFile(settings.rulesFile);
    scheduler.setMaxRetries(settings.maxRetries);
    if (!taskIdFilter.empty()) {
        scheduler.setTaskIdFilter(taskIdFilter);
    }

    const SchedulerSummary summary = scheduler.execute();
    writeLog(settings,
             "Cycle complete: processed=" + std::to_string(summary.tasksProcessed) +
                 " succeeded=" + std::to_string(summary.tasksSucceeded) +
                 " failed=" + std::to_string(summary.tasksFailed) +
                 " retries=" + std::to_string(summary.reflectionRetries));

    if (summary.tasksFailed > 0) {
        activateTimeout(settings);
        return false;
    }
    return true;
}

void printUsage() {
    std::cout << "Usage: prismquanta_interface [OPTIONS]\n"
              << "  --config FILE      Path to environment.txt (default: environment.txt)\n"
              << "  --run-pql-task F   Run tasks from a specific PQL XML file\n"
              << "  --task-id ID       Run only the specified task ID\n"
              << "  --once             Run one scheduling cycle and exit\n"
              << "  -h, --help         Show help\n";
}

} // namespace

int main(int argc, char** argv) {
    std::string configPath = "environment.txt";
    std::string tasksOverride;
    std::string taskIdFilter;
    bool runOnce = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto needVal = [&](const std::string& flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << flag << std::endl;
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else if (arg == "--config") {
            configPath = needVal(arg);
        } else if (arg == "--run-pql-task") {
            tasksOverride = needVal(arg);
            runOnce = true;
        } else if (arg == "--task-id") {
            taskIdFilter = needVal(arg);
        } else if (arg.rfind("--task-id=", 0) == 0) {
            taskIdFilter = arg.substr(10);
        } else if (arg == "--once") {
            runOnce = true;
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            printUsage();
            return 2;
        }
    }

    Config config;
    if (!config.load(configPath)) {
        std::cerr << "Error: Could not load configuration from " << configPath << std::endl;
        return 1;
    }

    InterfaceSettings settings = buildSettingsFromConfig(config);
    if (!tasksOverride.empty()) {
        settings.tasksXmlFile = tasksOverride;
    }

    std::cout << "PrismQuanta Task Interface Initialized." << std::endl;
    writeLog(settings, "Interface startup initiated.");

    if (runOnce) {
        if (isInTimeout(settings)) {
            std::cout << "System is in timeout; cycle skipped." << std::endl;
            return 0;
        }
        return runScheduledCycle(config, settings, taskIdFilter) ? 0 : 1;
    }

    while (true) {
        writeLog(settings, "Polling loop triggered.");
        if (isInTimeout(settings)) {
            writeLog(settings, "System is in timeout. Awaiting next poll.");
        } else {
            runScheduledCycle(config, settings, taskIdFilter);
        }
        std::this_thread::sleep_for(std::chrono::seconds(settings.pollIntervalSec));
    }
}
