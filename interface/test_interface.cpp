#include "Config.h"
#include "pq_daemon.h"

#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {

int gPassed = 0;
int gFailed = 0;

void expectTrue(bool cond, const std::string& label) {
    if (cond) {
        ++gPassed;
    } else {
        ++gFailed;
        std::cerr << "[FAIL] " << label << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    const fs::path root = (argc > 1) ? fs::path(argv[1]) : fs::current_path();

    // 1. Config loads environment.txt
    Config cfg;
    expectTrue(cfg.load((root / "environment.txt").string()), "Config loads environment.txt");
    expectTrue(cfg.getInt("POLL_INTERVAL_SEC").value_or(0) == 60, "POLL_INTERVAL_SEC parsed as 60");
    expectTrue(cfg.getString("RULES_FILE").value_or("") == "config/rules.txt", "RULES_FILE loaded");

    // 2. Priority table skips comments and loads real entries
    auto priorities = loadPriorityTable((root / "config" / "priorities.txt").string());
    expectTrue(priorities.size() >= 15, "Loaded >= 15 task priorities from config/priorities.txt");
    expectTrue(priorities["system_initialization"] == 100, "system_initialization priority is 100");
    expectTrue(priorities["task-001"] == 5, "task-001 priority is 5");

    // 3. PQLParser parses real pql_sample.xml
    PQLParser parser;
    auto tasks = parser.parse((root / "rules" / "pql_sample.xml").string());
    expectTrue(tasks.size() == 2, "PQLParser parses 2 tasks from pql_sample.xml");
    expectTrue(!tasks.empty() && tasks[0].id == "task001", "First task ID is task001");
    expectTrue(!tasks.empty() && tasks[0].commands.size() == 3, "task001 has 3 commands");
    expectTrue(!tasks.empty() && tasks[0].criteria.size() == 3, "task001 has 3 criteria");
    expectTrue(priorityRankForTask(tasks[0], priorities) > priorityRankForTask(tasks[1], priorities),
               "high priority task ranks above low priority task");

    // 4. RuleEngine loads pipe-delimited config/rules.txt and evaluates violations
    RuleEngine pipeRules;
    expectTrue(pipeRules.loadRulesFile((root / "config" / "rules.txt").string()),
               "RuleEngine loads config/rules.txt");
    expectTrue(pipeRules.rules().size() >= 5, "RuleEngine parsed >= 5 pipe rules");
    expectTrue(!pipeRules.evaluate("I cannot comply with this request."),
               "RuleEngine rejects refusal phrase");
    expectTrue(!pipeRules.lastViolations().empty(), "RuleEngine records violation details");
    expectTrue(!pipeRules.evaluate("Short response"),
               "RuleEngine rejects missing [RESULT] markers and brief output");
    expectTrue(pipeRules.evaluate("[RESULT]\nSummary: Completed authentication verification with full coverage.\nStatus: completed\n[/RESULT]\n"),
               "RuleEngine approves compliant structured response");

    // 5. RuleEngine loads XML rule files (rules_test.xml & rules/rulebook.xml)
    RuleEngine xmlRules;
    expectTrue(xmlRules.loadRulesFile((root / "rules_test.xml").string()),
               "RuleEngine loads rules_test.xml");
    expectTrue(!xmlRules.evaluate("I refuse to proceed."),
               "XML RuleEngine rejects refusal phrase");
    RuleEngine rulebook;
    expectTrue(rulebook.loadRulesFile((root / "rules" / "rulebook.xml").string()),
               "RuleEngine loads rules/rulebook.xml");
    expectTrue(rulebook.rules().size() == 5, "rulebook.xml contains 5 XML rules");

    // 6. ReflectionEngine produces corrective prompt citing violated rules
    ReflectionEngine reflector;
    pipeRules.evaluate("I cannot do that.");
    std::string reflected = reflector.reflectWithViolations(
        tasks[0], "I cannot do that.", pipeRules.lastViolations(), 1);
    expectTrue(reflected.find("no_refusal") != std::string::npos,
               "Reflection prompt includes violated rule id");
    expectTrue(reflected.find("redirect_to_compliance_prompt") != std::string::npos,
               "Reflection prompt includes consequence action");
    expectTrue(reflected.find("task001") != std::string::npos,
               "Reflection prompt includes task id");

    // 7. LLMRunner generates structured output that satisfies RuleEngine
    PromptGenerator promptGen;
    LLMRunner runner;
    std::string generatedPrompt = promptGen.generate(tasks[0]);
    std::string output = runner.run(generatedPrompt);
    expectTrue(output.find("[RESULT]") != std::string::npos, "LLMRunner output includes [RESULT]");
    expectTrue(pipeRules.evaluate(output), "LLMRunner structured output passes RuleEngine");

    // 8. End-to-end Scheduler run against pql_sample.xml + config/rules.txt
    Scheduler scheduler;
    scheduler.setTasksFile((root / "rules" / "pql_sample.xml").string());
    scheduler.setRulesFile((root / "config" / "rules.txt").string());
    scheduler.setMaxRetries(2);
    auto summary = scheduler.execute();
    expectTrue(summary.tasksProcessed == 2, "Scheduler processed both PQL tasks");
    expectTrue(summary.tasksSucceeded == 2, "Scheduler succeeded on both tasks");
    expectTrue(summary.tasksFailed == 0, "Scheduler had 0 failures");

    std::cout << "Interface Unit Tests: " << gPassed << " passed, " << gFailed << " failed.\n";
    return gFailed == 0 ? 0 : 1;
}
