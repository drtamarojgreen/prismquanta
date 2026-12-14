#include "pq_daemon.h"
#include "Config.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {

void printDaemonUsage() {
    std::cout << "Usage: pq_daemon [OPTIONS]\n"
              << "  --config FILE     Path to environment.txt (default: environment.txt)\n"
              << "  --tasks FILE      Path to PQL tasks XML (default: rules/pql_sample.xml)\n"
              << "  --rules FILE      Path to governance rules file (pipe or XML)\n"
              << "  --task-id ID      Execute only the specified task ID\n"
              << "  --max-retries N   Maximum reflection retry attempts (default: 3)\n"
              << "  -h, --help        Show help\n";
}

} // namespace

int main(int argc, char** argv) {
    std::string configPath = "environment.txt";
    std::string tasksPath;
    std::string rulesPath;
    std::string taskIdFilter;
    int maxRetries = 3;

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
            printDaemonUsage();
            return 0;
        } else if (arg == "--config") {
            configPath = needVal(arg);
        } else if (arg == "--tasks") {
            tasksPath = needVal(arg);
        } else if (arg == "--rules") {
            rulesPath = needVal(arg);
        } else if (arg == "--task-id") {
            taskIdFilter = needVal(arg);
        } else if (arg == "--max-retries") {
            maxRetries = std::atoi(needVal(arg).c_str());
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            printDaemonUsage();
            return 2;
        }
    }

    std::cout << "PrismQuanta Daemon Initializing..." << std::endl;

    Config config;
    if (!config.load(configPath)) {
        std::cerr << "Failed to load configuration from '" << configPath << "'." << std::endl;
        return 1;
    }
    std::cout << "Configuration loaded successfully from " << configPath << "." << std::endl;

    Scheduler scheduler(config);
    if (!tasksPath.empty()) {
        scheduler.setTasksFile(tasksPath);
    }
    if (!rulesPath.empty()) {
        scheduler.setRulesFile(rulesPath);
    }
    if (!taskIdFilter.empty()) {
        scheduler.setTaskIdFilter(taskIdFilter);
    }
    scheduler.setMaxRetries(maxRetries);

    const SchedulerSummary summary = scheduler.execute();
    std::cout << "Summary: processed=" << summary.tasksProcessed
              << " succeeded=" << summary.tasksSucceeded
              << " failed=" << summary.tasksFailed
              << " retries=" << summary.reflectionRetries << std::endl;
    return summary.tasksFailed == 0 ? 0 : 1;
}
