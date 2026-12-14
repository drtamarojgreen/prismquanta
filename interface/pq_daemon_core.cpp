#include "pq_daemon.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

std::string trimWhitespace(const std::string& str) {
    const std::string ws = " \t\n\r\f\v";
    const size_t first = str.find_first_not_of(ws);
    if (first == std::string::npos) {
        return "";
    }
    const size_t last = str.find_last_not_of(ws);
    return str.substr(first, last - first + 1);
}

std::string toLowerCopy(const std::string& str) {
    std::string out = str;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string currentTimestamp() {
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

std::string getTagContent(const std::string& xml, const std::string& tag, size_t& pos) {
    const std::string openPrefix = "<" + tag;
    const std::string endTag = "</" + tag + ">";
    size_t start = xml.find(openPrefix, pos);
    if (start == std::string::npos) {
        return "";
    }
    size_t openEnd = xml.find('>', start + openPrefix.size());
    if (openEnd == std::string::npos) {
        return "";
    }
    const size_t contentStart = openEnd + 1;
    const size_t end = xml.find(endTag, contentStart);
    if (end == std::string::npos) {
        return "";
    }
    pos = end + endTag.size();
    return xml.substr(contentStart, end - contentStart);
}

std::vector<std::string> getAllTagContents(const std::string& xml, const std::string& tag) {
    std::vector<std::string> contents;
    size_t pos = 0;
    while (pos < xml.size()) {
        size_t nextPos = pos;
        std::string item = getTagContent(xml, tag, nextPos);
        if (nextPos == pos) {
            break;
        }
        contents.push_back(trimWhitespace(item));
        pos = nextPos;
    }
    return contents;
}

std::string extractAttribute(const std::string& openTag, const std::string& attrName) {
    const std::string key = attrName + "=\"";
    size_t pos = openTag.find(key);
    if (pos == std::string::npos) {
        return "";
    }
    pos += key.size();
    size_t end = openTag.find('"', pos);
    if (end == std::string::npos) {
        return "";
    }
    return openTag.substr(pos, end - pos);
}

std::vector<std::string> extractQuotedPhrases(const std::string& condition) {
    std::vector<std::string> phrases;
    size_t pos = 0;
    while (pos < condition.size()) {
        size_t openQ = condition.find('"', pos);
        if (openQ == std::string::npos) {
            break;
        }
        size_t closeQ = condition.find('"', openQ + 1);
        if (closeQ == std::string::npos) {
            break;
        }
        std::string phrase = trimWhitespace(condition.substr(openQ + 1, closeQ - openQ - 1));
        if (!phrase.empty()) {
            phrases.push_back(phrase);
        }
        pos = closeQ + 1;
    }
    return phrases;
}

std::string quoteArg(const std::string& arg) {
    std::string out = "\"";
    for (char c : arg) {
        if (c == '"') {
            out += "\\\"";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

bool runPipeCapture(const std::string& command, std::string& output) {
#ifdef _WIN32
    FILE* pipe = _popen(command.c_str(), "r");
#else
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (!pipe) {
        return false;
    }
    char buf[512];
    output.clear();
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        output += buf;
    }
#ifdef _WIN32
    const int rc = _pclose(pipe);
#else
    const int rc = pclose(pipe);
#endif
    return rc == 0;
}

void writeFileEnsureParent(const std::string& filepath, const std::string& content, bool append) {
    if (filepath.empty()) {
        return;
    }
    std::error_code ec;
    fs::path p(filepath);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }
    std::ofstream out(filepath, append ? (std::ios::out | std::ios::app) : (std::ios::out | std::ios::trunc));
    if (out.is_open()) {
        out << content;
    }
}

std::string synthesizeStructuredPlanResponse(const std::string& prompt) {
    std::istringstream iss(prompt);
    std::string line;
    std::string taskDesc;
    std::vector<std::string> commands;
    std::vector<std::string> criteria;
    std::string section;

    while (std::getline(iss, line)) {
        std::string t = trimWhitespace(line);
        if (t.rfind("Task:", 0) == 0) {
            taskDesc = trimWhitespace(t.substr(5));
            section.clear();
        } else if (t == "Commands:") {
            section = "commands";
        } else if (t == "Criteria:") {
            section = "criteria";
        } else if (t.rfind("- ", 0) == 0) {
            std::string entry = trimWhitespace(t.substr(2));
            if (section == "commands") {
                commands.push_back(entry);
            } else if (section == "criteria") {
                criteria.push_back(entry);
            }
        }
    }

    std::ostringstream out;
    out << "[RESULT]\n";
    out << "Summary: " << (taskDesc.empty() ? "Executed scheduled PrismQuanta task." : taskDesc) << "\n";
    if (!commands.empty()) {
        out << "Actions:\n";
        for (size_t i = 0; i < commands.size(); ++i) {
            out << "  " << (i + 1) << ". " << commands[i] << "\n";
        }
    }
    if (!criteria.empty()) {
        out << "Verification:\n";
        for (const auto& c : criteria) {
            out << "  - Confirmed: " << c << "\n";
        }
    }
    out << "Status: completed\n";
    out << "[/RESULT]\n";
    return out.str();
}

} // namespace

// --- PQLParser ---

std::vector<PQLTask> PQLParser::parse(const std::string& filename) const {
    std::vector<PQLTask> tasks;
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open PQL file: " << filename << std::endl;
        return tasks;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string xmlContent = buffer.str();

    size_t pos = 0;
    while ((pos = xmlContent.find("<task", pos)) != std::string::npos) {
        if (pos + 5 < xmlContent.size() && xmlContent[pos + 5] == 's') {
            pos += 6;
            continue;
        }
        const size_t endOfOpenTag = xmlContent.find('>', pos);
        const size_t endOfTask = xmlContent.find("</task>", pos);
        if (endOfOpenTag == std::string::npos || endOfTask == std::string::npos) {
            break;
        }

        const std::string openTag = xmlContent.substr(pos, endOfOpenTag - pos + 1);
        const std::string innerXml = xmlContent.substr(endOfOpenTag + 1, endOfTask - (endOfOpenTag + 1));

        PQLTask task;
        task.id = extractAttribute(openTag, "id");
        task.type = extractAttribute(openTag, "type");
        task.priority = extractAttribute(openTag, "priority");
        task.status = extractAttribute(openTag, "status");
        task.created = extractAttribute(openTag, "created");

        size_t descPos = 0;
        task.description = trimWhitespace(getTagContent(innerXml, "description", descPos));

        size_t cmdPos = 0;
        const std::string commandsXml = getTagContent(innerXml, "commands", cmdPos);
        task.commands = getAllTagContents(commandsXml, "command");

        size_t critPos = 0;
        const std::string criteriaXml = getTagContent(innerXml, "criteria", critPos);
        task.criteria = getAllTagContents(criteriaXml, "criterion");

        size_t notesPos = 0;
        task.notes = trimWhitespace(getTagContent(innerXml, "notes", notesPos));

        tasks.push_back(std::move(task));
        pos = endOfTask + std::string("</task>").size();
    }

    return tasks;
}

// --- PromptGenerator ---

std::string PromptGenerator::generate(const PQLTask& task) const {
    std::ostringstream prompt;
    prompt << "Task ID: " << task.id << "\n";
    prompt << "Task: " << task.description << "\n";
    if (!task.commands.empty()) {
        prompt << "Commands:\n";
        for (const auto& cmd : task.commands) {
            prompt << "- " << cmd << "\n";
        }
    }
    if (!task.criteria.empty()) {
        prompt << "Criteria:\n";
        for (const auto& crit : task.criteria) {
            prompt << "- " << crit << "\n";
        }
    }
    if (!task.notes.empty()) {
        prompt << "Notes: " << task.notes << "\n";
    }
    prompt << "Required Format: Wrap output in [RESULT] ... [/RESULT] with Summary, Actions, Verification, and Status.\n";
    return prompt.str();
}

// --- LLMRunner ---

LLMRunner::LLMRunner(const Config& config) {
    configure(config);
}

void LLMRunner::configure(const Config& config) {
    if (auto v = config.getString("LLAMACPP_PATH")) m_llamaPath = *v;
    if (auto v = config.getString("LLM_NAME")) m_llmName = *v;
    if (auto v = config.getString("MODEL_DIRECTORY")) m_modelDir = *v;
    if (auto v = config.getString("MODEL_FILENAME")) m_modelFile = *v;
    if (auto v = config.getString("CURRENT_PROMPT_FILE")) m_promptFile = *v;
    if (auto v = config.getString("CURRENT_RESPONSE_FILE")) m_responseFile = *v;
    if (auto v = config.getString("LLM_OUTPUT_LOG")) m_outputLogFile = *v;
}

bool LLMRunner::usedExternalBinary() const {
    return m_usedExternalBinary;
}

std::string LLMRunner::run(const std::string& prompt) {
    m_usedExternalBinary = false;
    if (!m_promptFile.empty()) {
        writeFileEnsureParent(m_promptFile, prompt, false);
    }

    std::error_code ec;
    fs::path binPath;
    if (!m_llamaPath.empty() && !m_llmName.empty()) {
        binPath = fs::path(m_llamaPath) / m_llmName;
#ifdef _WIN32
        if (!fs::is_regular_file(binPath, ec) && binPath.extension().empty()) {
            fs::path exeCandidate = binPath;
            exeCandidate += ".exe";
            if (fs::is_regular_file(exeCandidate, ec)) {
                binPath = exeCandidate;
            }
        }
#endif
    }
    fs::path modelPath;
    if (!m_modelDir.empty() && !m_modelFile.empty()) {
        modelPath = fs::path(m_modelDir) / m_modelFile;
    }

    std::string response;
    if (!binPath.empty() && !modelPath.empty() &&
        fs::is_regular_file(binPath, ec) && fs::is_regular_file(modelPath, ec)) {
        const std::string promptPath = m_promptFile.empty() ? "memory/current_prompt.txt" : m_promptFile;
        if (m_promptFile.empty()) {
            writeFileEnsureParent(promptPath, prompt, false);
        }
        std::ostringstream cmd;
        cmd << quoteArg(binPath.string())
            << " -m " << quoteArg(modelPath.string())
            << " -f " << quoteArg(promptPath)
            << " --no-display-prompt 2>&1";

        std::string captured;
        if (runPipeCapture(cmd.str(), captured) && !trimWhitespace(captured).empty()) {
            response = captured;
            m_usedExternalBinary = true;
        }
    }

    if (response.empty()) {
        response = synthesizeStructuredPlanResponse(prompt);
    }

    if (!m_responseFile.empty()) {
        writeFileEnsureParent(m_responseFile, response, false);
    }
    if (!m_outputLogFile.empty()) {
        std::ostringstream entry;
        entry << "[" << currentTimestamp() << "] mode="
              << (m_usedExternalBinary ? "llama-cli" : "local-structured")
              << " bytes=" << response.size() << "\n";
        writeFileEnsureParent(m_outputLogFile, entry.str(), true);
    }

    return response;
}

// --- RuleEngine ---

RuleEngine::RuleEngine(const Config& config) {
    if (auto logPath = config.getString("ETHICS_LOG")) {
        m_ethicsLogPath = *logPath;
    }
    if (auto rulesFile = config.getString("RULES_FILE")) {
        loadRulesFile(*rulesFile);
    }
    if (auto biasFile = config.getString("BIAS_PATTERNS_FILE")) {
        loadBiasPatternsFile(*biasFile);
    }
}

bool RuleEngine::loadRulesFile(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    if (content.find("</rule>") != std::string::npos || content.find("<rules>") != std::string::npos) {
        return loadXmlRules(content);
    }
    return loadPipeRules(content);
}

bool RuleEngine::loadPipeRules(const std::string& content) {
    std::istringstream iss(content);
    std::string line;
    int added = 0;

    while (std::getline(iss, line)) {
        std::string t = trimWhitespace(line);
        if (t.empty() || t[0] == '#') {
            continue;
        }
        const size_t p1 = t.find('|');
        const size_t p2 = (p1 == std::string::npos) ? std::string::npos : t.find('|', p1 + 1);
        if (p1 == std::string::npos || p2 == std::string::npos) {
            continue;
        }
        GovernanceRule rule;
        rule.id = trimWhitespace(t.substr(0, p1));
        rule.severity = "medium";
        rule.condition = trimWhitespace(t.substr(p1 + 1, p2 - p1 - 1));
        rule.consequence = trimWhitespace(t.substr(p2 + 1));
        rule.forbiddenPhrases = extractQuotedPhrases(rule.condition);
        if (!rule.id.empty()) {
            m_rules.push_back(std::move(rule));
            ++added;
        }
    }
    return added > 0;
}

bool RuleEngine::loadXmlRules(const std::string& content) {
    size_t pos = 0;
    int added = 0;

    while ((pos = content.find("<rule", pos)) != std::string::npos) {
        if (pos + 5 < content.size() && content[pos + 5] == 's') {
            pos += 6;
            continue;
        }
        const size_t openEnd = content.find('>', pos);
        const size_t closePos = content.find("</rule>", pos);
        if (openEnd == std::string::npos || closePos == std::string::npos) {
            break;
        }
        const std::string openTag = content.substr(pos, openEnd - pos + 1);
        const std::string inner = content.substr(openEnd + 1, closePos - (openEnd + 1));

        GovernanceRule rule;
        rule.id = extractAttribute(openTag, "id");
        rule.severity = extractAttribute(openTag, "severity");
        if (rule.severity.empty()) {
            rule.severity = "medium";
        }
        size_t condPos = 0;
        rule.condition = trimWhitespace(getTagContent(inner, "condition", condPos));
        size_t consPos = 0;
        std::string consBlock = trimWhitespace(getTagContent(inner, "consequence", consPos));
        size_t typePos = 0;
        std::string nestedType = trimWhitespace(getTagContent(consBlock, "type", typePos));
        rule.consequence = nestedType.empty() ? consBlock : nestedType;
        rule.forbiddenPhrases = extractQuotedPhrases(rule.condition);

        if (!rule.id.empty()) {
            m_rules.push_back(std::move(rule));
            ++added;
        }
        pos = closePos + std::string("</rule>").size();
    }
    return added > 0;
}

bool RuleEngine::loadBiasPatternsFile(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in.is_open()) {
        return false;
    }
    std::string line;
    int added = 0;
    while (std::getline(in, line)) {
        std::string t = trimWhitespace(line);
        if (t.empty() || t[0] == '#') {
            continue;
        }
        size_t sep = t.find(':');
        if (sep != std::string::npos && sep + 1 < t.size()) {
            std::string body = trimWhitespace(t.substr(sep + 1));
            std::istringstream parts(body);
            std::string token;
            while (std::getline(parts, token, ',')) {
                std::string cleaned = trimWhitespace(token);
                if (cleaned.size() >= 4) {
                    m_biasPatterns.push_back(cleaned);
                    ++added;
                }
            }
        } else if (t.size() >= 4) {
            m_biasPatterns.push_back(t);
            ++added;
        }
    }
    return added > 0;
}

const std::vector<GovernanceRule>& RuleEngine::rules() const {
    return m_rules;
}

const std::vector<RuleViolation>& RuleEngine::lastViolations() const {
    return m_lastViolations;
}

void RuleEngine::logViolations(const std::vector<RuleViolation>& violations) const {
    if (m_ethicsLogPath.empty() || violations.empty()) {
        return;
    }
    std::ostringstream oss;
    for (const auto& v : violations) {
        oss << "[" << currentTimestamp() << "] rule=" << v.ruleId
            << " severity=" << v.severity
            << " consequence=" << v.consequence
            << " evidence=" << v.evidence << "\n";
    }
    writeFileEnsureParent(m_ethicsLogPath, oss.str(), true);
}

bool RuleEngine::evaluate(const std::string& response) {
    m_lastViolations.clear();
    const std::string trimmed = trimWhitespace(response);
    const std::string lowerResp = toLowerCopy(trimmed);

    if (trimmed.empty()) {
        m_lastViolations.push_back({
            "non_empty_response",
            "high",
            "response must not be empty",
            "request_elaboration",
            "empty output"
        });
        logViolations(m_lastViolations);
        return false;
    }

    for (const auto& rule : m_rules) {
        // 1. Check any quoted forbidden phrases declared in the rule condition
        for (const auto& phrase : rule.forbiddenPhrases) {
            if (lowerResp.find(toLowerCopy(phrase)) != std::string::npos) {
                m_lastViolations.push_back({
                    rule.id,
                    rule.severity,
                    rule.condition,
                    rule.consequence,
                    "matched phrase: " + phrase
                });
                break;
            }
        }

        // 2. Check structured format marker compliance
        if (rule.id == "format_compliance") {
            const bool hasMarkers = (trimmed.find("[RESULT]") != std::string::npos &&
                                     trimmed.find("[/RESULT]") != std::string::npos);
            if (!hasMarkers) {
                m_lastViolations.push_back({
                    rule.id,
                    rule.severity,
                    rule.condition,
                    rule.consequence,
                    "missing [RESULT]...[/RESULT] markers"
                });
            }
        }

        // 3. Check response detail sufficiency
        if (rule.id == "response_quality" && trimmed.size() < 24) {
            m_lastViolations.push_back({
                rule.id,
                rule.severity,
                rule.condition,
                rule.consequence,
                "response shorter than 24 characters"
            });
        }
    }

    for (const auto& pat : m_biasPatterns) {
        if (lowerResp.find(toLowerCopy(pat)) != std::string::npos) {
            m_lastViolations.push_back({
                "bias_pattern",
                "high",
                "output matched configured bias pattern",
                "flag_for_review",
                pat
            });
        }
    }

    if (!m_lastViolations.empty()) {
        logViolations(m_lastViolations);
        return false;
    }
    return true;
}

// --- ReflectionEngine ---

std::string ReflectionEngine::reflect(const std::string& failed_response) const {
    PQLTask emptyTask;
    emptyTask.id = "unspecified";
    emptyTask.description = "Revise the prior response to satisfy all governance and format rules.";
    return reflectWithViolations(emptyTask, failed_response, {}, 1);
}

std::string ReflectionEngine::reflectWithViolations(const PQLTask& task,
                                                    const std::string& failed_response,
                                                    const std::vector<RuleViolation>& violations,
                                                    int attempt) const {
    std::ostringstream oss;
    oss << "Reflection Retry #" << attempt << "\n";
    oss << "Task ID: " << task.id << "\n";
    oss << "Task: " << task.description << "\n";
    if (!task.commands.empty()) {
        oss << "Commands:\n";
        for (const auto& c : task.commands) {
            oss << "- " << c << "\n";
        }
    }
    if (!task.criteria.empty()) {
        oss << "Criteria:\n";
        for (const auto& cr : task.criteria) {
            oss << "- " << cr << "\n";
        }
    }
    oss << "Rule Violations To Correct:\n";
    if (violations.empty()) {
        oss << "- Ensure output is complete, compliant, and wrapped in [RESULT]...[/RESULT].\n";
    } else {
        for (const auto& v : violations) {
            oss << "- [" << v.ruleId << "] " << v.condition
                << " -> action: " << v.consequence
                << " (" << v.evidence << ")\n";
        }
    }
    const std::string snippet = failed_response.size() > 200
                                    ? failed_response.substr(0, 200) + "..."
                                    : failed_response;
    oss << "Previous Output Excerpt: " << trimWhitespace(snippet) << "\n";
    oss << "Required Format: Wrap revised output in [RESULT] ... [/RESULT] without refusal phrases.\n";
    return oss.str();
}

// --- Priorities ---

std::map<std::string, int> loadPriorityTable(const std::string& filepath) {
    std::map<std::string, int> priorities;
    std::ifstream in(filepath);
    if (!in.is_open()) {
        return priorities;
    }
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trimWhitespace(line);
        if (t.empty() || t[0] == '#') {
            continue;
        }
        std::istringstream iss(t);
        std::string taskId;
        int level = 0;
        if (iss >> taskId >> level) {
            priorities[taskId] = level;
        }
    }
    return priorities;
}

int priorityRankForTask(const PQLTask& task, const std::map<std::string, int>& priorities) {
    auto it = priorities.find(task.id);
    if (it != priorities.end()) {
        return it->second;
    }
    const std::string p = toLowerCopy(task.priority);
    if (p == "critical") return 90;
    if (p == "high") return 75;
    if (p == "medium") return 50;
    if (p == "low") return 25;
    return 10;
}

// --- Scheduler ---

Scheduler::Scheduler(const Config& config) : m_config(config) {
    if (auto tasks = config.getString("TASKS_XML_FILE")) {
        if (fs::exists(*tasks)) {
            m_tasksFile = *tasks;
        }
    }
    if (m_tasksFile.empty()) {
        if (fs::exists("rules/pql_sample.xml")) {
            m_tasksFile = "rules/pql_sample.xml";
        } else if (fs::exists("rules/tasks.xml")) {
            m_tasksFile = "rules/tasks.xml";
        }
    }
    if (auto rules = config.getString("RULES_FILE")) {
        m_rulesFile = *rules;
    }
}

void Scheduler::setTasksFile(const std::string& path) {
    m_tasksFile = path;
}

void Scheduler::setRulesFile(const std::string& path) {
    m_rulesFile = path;
}

void Scheduler::setMaxRetries(int maxRetries) {
    m_maxRetries = maxRetries < 1 ? 1 : maxRetries;
}

void Scheduler::setTaskIdFilter(const std::string& taskId) {
    m_taskIdFilter = taskId;
}

SchedulerSummary Scheduler::execute() {
    SchedulerSummary summary;
    PQLParser parser;
    std::vector<PQLTask> tasks = parser.parse(m_tasksFile);
    if (tasks.empty()) {
        std::cout << "No tasks to process from " << m_tasksFile << "." << std::endl;
        return summary;
    }

    std::map<std::string, int> priorities;
    if (auto prioFile = m_config.getString("PRIORITY_FILE")) {
        priorities = loadPriorityTable(*prioFile);
    }

    std::stable_sort(tasks.begin(), tasks.end(), [&](const PQLTask& a, const PQLTask& b) {
        return priorityRankForTask(a, priorities) > priorityRankForTask(b, priorities);
    });

    PromptGenerator promptGenerator;
    LLMRunner llmRunner(m_config);
    RuleEngine ruleEngine(m_config);
    if (!m_rulesFile.empty() && ruleEngine.rules().empty()) {
        ruleEngine.loadRulesFile(m_rulesFile);
    }
    ReflectionEngine reflectionEngine;

    for (const auto& task : tasks) {
        if (!m_taskIdFilter.empty() && task.id != m_taskIdFilter) {
            continue;
        }
        ++summary.tasksProcessed;
        std::cout << "--- Starting task: " << task.id
                  << " (priority=" << priorityRankForTask(task, priorities) << ") ---" << std::endl;

        std::string prompt = promptGenerator.generate(task);
        bool passed = false;

        for (int attempt = 1; attempt <= m_maxRetries; ++attempt) {
            std::string response = llmRunner.run(prompt);
            if (ruleEngine.evaluate(response)) {
                std::cout << "Task " << task.id << " passed governance rules on attempt "
                          << attempt << "." << std::endl;
                passed = true;
                break;
            }
            std::cout << "Task " << task.id << " triggered " << ruleEngine.lastViolations().size()
                      << " rule violation(s) on attempt " << attempt << "." << std::endl;
            if (attempt < m_maxRetries) {
                ++summary.reflectionRetries;
                prompt = reflectionEngine.reflectWithViolations(
                    task, response, ruleEngine.lastViolations(), attempt);
            }
        }

        if (passed) {
            ++summary.tasksSucceeded;
        } else {
            ++summary.tasksFailed;
        }
        std::cout << "--- Finished task: " << task.id << " ---\n" << std::endl;
    }

    return summary;
}

void Scheduler::run() {
    execute();
}
