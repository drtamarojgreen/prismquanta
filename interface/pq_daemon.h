#ifndef PQ_DAEMON_H
#define PQ_DAEMON_H

#include "Config.h"

#include <map>
#include <string>
#include <vector>

struct PQLTask {
    std::string id;
    std::string type;
    std::string priority;
    std::string status;
    std::string created;
    std::string description;
    std::vector<std::string> commands;
    std::vector<std::string> criteria;
    std::string notes;
};

struct GovernanceRule {
    std::string id;
    std::string severity;
    std::string condition;
    std::string consequence;
    std::vector<std::string> forbiddenPhrases;
};

struct RuleViolation {
    std::string ruleId;
    std::string severity;
    std::string condition;
    std::string consequence;
    std::string evidence;
};

class PQLParser {
public:
    std::vector<PQLTask> parse(const std::string& filename) const;
};

class PromptGenerator {
public:
    std::string generate(const PQLTask& task) const;
};

class LLMRunner {
public:
    LLMRunner() = default;
    explicit LLMRunner(const Config& config);

    void configure(const Config& config);
    std::string run(const std::string& prompt);
    bool usedExternalBinary() const;

private:
    std::string m_llamaPath;
    std::string m_llmName;
    std::string m_modelDir;
    std::string m_modelFile;
    std::string m_promptFile;
    std::string m_responseFile;
    std::string m_outputLogFile;
    bool m_usedExternalBinary = false;
};

class RuleEngine {
public:
    RuleEngine() = default;
    explicit RuleEngine(const Config& config);

    bool loadRulesFile(const std::string& filepath);
    bool loadBiasPatternsFile(const std::string& filepath);
    bool evaluate(const std::string& response);
    const std::vector<GovernanceRule>& rules() const;
    const std::vector<RuleViolation>& lastViolations() const;

private:
    bool loadPipeRules(const std::string& content);
    bool loadXmlRules(const std::string& content);
    void logViolations(const std::vector<RuleViolation>& violations) const;

    std::vector<GovernanceRule> m_rules;
    std::vector<std::string> m_biasPatterns;
    std::vector<RuleViolation> m_lastViolations;
    std::string m_ethicsLogPath;
};

class ReflectionEngine {
public:
    std::string reflect(const std::string& failed_response) const;
    std::string reflectWithViolations(const PQLTask& task,
                                      const std::string& failed_response,
                                      const std::vector<RuleViolation>& violations,
                                      int attempt) const;
};

struct SchedulerSummary {
    int tasksProcessed = 0;
    int tasksSucceeded = 0;
    int tasksFailed = 0;
    int reflectionRetries = 0;
};

class Scheduler {
public:
    Scheduler() = default;
    explicit Scheduler(const Config& config);

    void setTasksFile(const std::string& path);
    void setRulesFile(const std::string& path);
    void setMaxRetries(int maxRetries);
    void setTaskIdFilter(const std::string& taskId);

    SchedulerSummary execute();
    void run();

private:
    Config m_config;
    std::string m_tasksFile;
    std::string m_rulesFile;
    std::string m_taskIdFilter;
    int m_maxRetries = 3;
};

std::map<std::string, int> loadPriorityTable(const std::string& filepath);
int priorityRankForTask(const PQLTask& task, const std::map<std::string, int>& priorities);

#endif // PQ_DAEMON_H
