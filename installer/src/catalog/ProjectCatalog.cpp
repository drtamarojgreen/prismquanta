#include "catalog/ProjectCatalog.h"

namespace pq::catalog {

namespace {

std::vector<ProjectSpec> buildProjectCatalog() {
    std::vector<ProjectSpec> list;

    // 1. quanta_alarma
    {
        ProjectSpec p;
        p.id = "quanta_alarma";
        p.displayName = "QuantaAlarma";
        p.summary = "XML rule engine, risk scoring, artifact auditing, and terminal TUI";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::SharedObjectsCompile;
        p.cppStd = "17";
        p.sharedIncludeDirs = {"include"};
        p.sharedSources = {
            "src/analysis/XmlParser.cpp",
            "src/analysis/XmlRuleLoader.cpp",
            "src/analysis/XmlRuleBundle.cpp",
            "src/analysis/AnalysisEngine.cpp",
            "src/analysis/ResponseReviser.cpp",
            "src/analysis/ArtifactAuditor.cpp",
            "src/analysis/ArtifactAuditorCompare.cpp",
            "src/analysis/ArtifactAuditorReport.cpp",
            "src/analysis/ArtifactDiff.cpp",
            "src/scoring/RiskScorer.cpp",
            "src/alerting/AlertingSystem.cpp",
            "src/app/LlmService.cpp",
            "src/app/ProcessManager.cpp",
            "src/app/ProcessManagerRules.cpp",
            "src/app/TuiWorkspace.cpp",
            "src/app/TerminalTui.cpp",
            "src/app/TerminalTuiActions.cpp",
            "src/app/TerminalTuiCommands.cpp",
            "src/app/TerminalTuiCompare.cpp",
            "src/app/TerminalTuiDiff.cpp",
            "src/app/TerminalTuiRenderer.cpp",
            "src/app/ConfigManager.cpp",
            "src/app/Reporter.cpp"
        };
        p.targets = {
            {"quanta_alarma", "quanta_alarma", "", {"src/app/main.cpp"}, {"include"}, {}, {}, DependencyId::None, false, false},
            {"quanta_alarma_tui", "quanta_alarma_tui", "", {"src/app/tui_main.cpp"}, {"include"}, {}, {}, DependencyId::None, false, false},
            {"quanta_alarma_audit", "quanta_alarma_audit", "", {"src/app/audit_main.cpp"}, {"include"}, {}, {}, DependencyId::None, false, false}
        };
        p.assets = {{"data", "data", ""}};
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.testCommandLinux = "make test";
        p.testCommandWindows = "mingw32-make test";
        p.estInstalledMb = 5;
        p.estTempBuildMb = 25;
        p.estBuildSeconds = 22;
        p.coreZeroDep = true;
        p.notes = "Compiles 23 shared object files once for all 3 binaries (avoids Makefile's 3x rebuild). Installs data/*.xml.";
        list.push_back(std::move(p));
    }

    // 2. quanta_cerebra
    {
        ProjectSpec p;
        p.id = "quanta_cerebra";
        p.displayName = "QuantaCerebra";
        p.summary = "Brain activity simulation and ASCII/ANSI visualization engine";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::CMakeTargets;
        p.cppStd = "17";
        p.targets = {
            {"QuantaCerebra", "QuantaCerebra", "QuantaCerebra", {}, {}, {}, {}, DependencyId::None, false, false}
        };
        p.assets = {
            {"config.ini", "config.ini", ""},
            {"data", "data", ""}
        };
        p.requiredDeps = {DependencyId::CxxCompiler, DependencyId::CMake};
        p.testCommandLinux = "ctest --output-on-failure";
        p.testCommandWindows = "ctest --output-on-failure";
        p.estInstalledMb = 3;
        p.estTempBuildMb = 35;
        p.estBuildSeconds = 25;
        p.coreZeroDep = true;
        p.notes = "Out-of-tree CMake build targeting QuantaCerebra only (skips POSIX e2e PTY fixture).";
        list.push_back(std::move(p));
    }

    // 3. quanta_cogno
    {
        ProjectSpec p;
        p.id = "quanta_cogno";
        p.displayName = "QuantaCogno";
        p.summary = "Genomic simulation toolkit and ANSI terminal interface";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"quanta_cogno", "quanta_cogno", "",
             {"glob:src/core/*.cpp", "glob:src/api/*.cpp", "glob:src/app/*.cpp", "src/main.cpp"},
             {"src"}, {"-pthread"}, {"-pthread"}, DependencyId::None, false, false}
        };
        p.assets = {
            {"rules", "rules", ""},
            {"schemas", "schemas", ""}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.testCommandLinux = "make verify";
        p.testCommandWindows = "mingw32-make verify";
        p.estInstalledMb = 2;
        p.estTempBuildMb = 12;
        p.estBuildSeconds = 12;
        p.coreZeroDep = true;
        p.notes = "Zero-dependency C++17 direct compile.";
        list.push_back(std::move(p));
    }

    // 4. quanta_dorsa
    {
        ProjectSpec p;
        p.id = "quanta_dorsa";
        p.displayName = "QuantaDorsa";
        p.summary = "Neuroscientific synaptic simulation core (+ optional Python/R analysis)";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"synapse_sim", "synapse_sim", "",
             {"cpp_simulation/synapse_sim.cpp", "cpp_simulation/synapse.cpp"},
             {"cpp_simulation"}, {}, {}, DependencyId::None, false, false}
        };
        p.assets = {{"cpp_simulation/config.json", "config.json", ""}};
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.optionalRuntimes = {
            {DependencyId::Python, "Install Python matplotlib for plot_synapse.py", 120,
             "python3 -m pip install --user matplotlib", "python -m pip install --user matplotlib", false},
            {DependencyId::RLang, "Install R ggplot2 + GGally for stat_plots.R", 450,
             "Rscript -e \"install.packages(c('ggplot2','GGally'), repos='https://cloud.r-project.org')\"",
             "Rscript -e \"install.packages(c('ggplot2','GGally'), repos='https://cloud.r-project.org')\"", false}
        };
        p.estInstalledMb = 1;
        p.estTempBuildMb = 3;
        p.estBuildSeconds = 2;
        p.coreZeroDep = true;
        p.notes = "Standard C++ simulation binary; Python and R plotting scripts are optional.";
        list.push_back(std::move(p));
    }

    // 5. quanta_ethos (sorrel intentionally excluded per user rule)
    {
        ProjectSpec p;
        p.id = "quanta_ethos";
        p.displayName = "QuantaEthos";
        p.summary = "Ethical governance CLI and PrismQuanta core runtime";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::CMakeTargets;
        p.cppStd = "17";
        p.targets = {
            {"quanta_ethos", "quanta_ethos", "src/QuantaEthos/quanta_ethos", {}, {}, {}, {}, DependencyId::None, false, false},
            {"prismquanta", "prismquanta", "src/prismquanta", {}, {}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler, DependencyId::CMake};
        p.testCommandLinux = "ctest --output-on-failure";
        p.testCommandWindows = "ctest --output-on-failure";
        p.estInstalledMb = 3;
        p.estTempBuildMb = 30;
        p.estBuildSeconds = 22;
        p.coreZeroDep = true;
        p.notes = "Installs quanta_ethos and prismquanta (sorrel target excluded; only glia_sorrel & lista_sorrel are installed).";
        list.push_back(std::move(p));
    }

    // 6. quanta_glia (installs glia, glia_sorrel, visionlint)
    {
        ProjectSpec p;
        p.id = "quanta_glia";
        p.displayName = "QuantaGlia";
        p.summary = "Ecosystem knowledge pruner, glia_sorrel SDD CLI, and VisionLint";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::CMakeTargets;
        p.cppStd = "17";
        p.targets = {
            {"glia", "glia", "glia", {}, {}, {}, {}, DependencyId::None, false, false},
            {"glia_sorrel", "sorrel", "sorrel", {}, {}, {}, {}, DependencyId::None, false, false},
            {"visionlint", "visionlint", "visionlint", {}, {}, {}, {}, DependencyId::None, false, false}
        };
        p.assets = {{"data/rules.xml", "rules.xml", ".glia/rules.xml"}};
        p.requiredDeps = {DependencyId::CxxCompiler, DependencyId::CMake};
        p.estInstalledMb = 6;
        p.estTempBuildMb = 45;
        p.estBuildSeconds = 35;
        p.coreZeroDep = true;
        p.notes = "Installs glia, glia_sorrel (from sorrel target), visionlint, and copies data/rules.xml to ~/.glia/rules.xml.";
        list.push_back(std::move(p));
    }

    // 7. quanta_haba (sorrel intentionally excluded per user rule)
    {
        ProjectSpec p;
        p.id = "quanta_haba";
        p.displayName = "QuantaHaba";
        p.summary = "Structured .haba document CLI editor and HTML converter";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::CMakeTargets;
        p.cppStd = "17";
        p.buildSubdir = "src/c";
        p.targets = {
            {"cli_editor", "cli_editor", "cli_editor", {}, {}, {}, {}, DependencyId::None, false, false},
            {"haba-converter", "haba-converter", "haba-converter", {}, {}, {}, {}, DependencyId::None, false, false},
            {"gui_editor", "gui_editor", "gui_editor", {}, {}, {}, {}, DependencyId::OpenSslCurlIcal, false, false}
        };
        p.assets = {{"rules", "rules", ""}};
        p.requiredDeps = {DependencyId::CxxCompiler, DependencyId::CMake};
        p.optionalRuntimes = {
            {DependencyId::Python, "Install Python requirements for haba-editor (numpy, requests, keyring)", 180,
             "python3 -m pip install --user -r src/p/requirements.txt",
             "python -m pip install --user -r src/p/requirements.txt", false}
        };
        p.estInstalledMb = 3;
        p.estTempBuildMb = 20;
        p.estBuildSeconds = 12;
        p.coreZeroDep = true;
        p.notes = "Builds cli_editor and haba-converter with 0 deps (sorrel excluded). gui_editor is optional (needs OpenSSL on Windows).";
        list.push_back(std::move(p));
    }

    // 8. quanta_lista (POSIX/Linux-only; installs quantalista, lista_sorrel, and optional libpq targets)
    {
        ProjectSpec p;
        p.id = "quanta_lista";
        p.displayName = "QuantaLista";
        p.summary = "Task planner daemon, lista_sorrel SDD runner, and PostgreSQL TUI/bridge";
        p.platform = PlatformSupport::PosixOnly;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"quantalista", "quantalista", "",
             {"src/main.cpp", "src/cli/cli.cpp", "src/ui/SchedulerUI.cpp",
              "src/core/core.cpp", "src/core/queue_store.cpp", "src/models/ModelBackend.cpp",
              "src/utils/json_utils.cpp", "src/events/events.cpp"},
             {"src"}, {}, {}, DependencyId::None, false, true},
            {"lista_sorrel", "lista_sorrel", "",
             {"test/sdd/sdd_runner.cpp", "test/sdd/fact_utils.cpp", "test/sdd/cards/SchedulerCards.cpp",
              "src/cli/cli.cpp", "src/ui/SchedulerUI.cpp", "src/core/core.cpp",
              "src/core/queue_store.cpp", "src/models/ModelBackend.cpp",
              "src/utils/json_utils.cpp", "src/events/events.cpp"},
             {"src", "./test", "test/sdd"}, {}, {}, DependencyId::None, false, true},
            {"quantalista-tui", "quantalista-tui", "",
             {"src/planner/planner_types.cpp", "src/planner/planner_service.cpp",
              "src/planner/pg_session.cpp", "src/tui/text.cpp", "src/tui/screen.cpp",
              "src/tui/keys.cpp", "src/tui/forms.cpp", "src/tui/app.cpp",
              "src/tui/commands.cpp", "glob:src/tui/views/*.cpp",
              "src/tui/terminal.cpp", "src/tui/main.cpp"},
             {"src"}, {"-lpq"}, {}, DependencyId::LibPq, false, true},
            {"quantalista-bridge", "quantalista-bridge", "",
             {"src/planner/planner_types.cpp", "src/planner/planner_service.cpp",
              "src/planner/pg_session.cpp", "src/planner/queue_bridge.cpp",
              "src/planner/bridge_main.cpp", "src/utils/json_utils.cpp"},
             {"src"}, {"-lpq"}, {}, DependencyId::LibPq, false, true}
        };
        p.assets = {{"sql/schema.sql", "schema.sql", ""}};
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.testCommandLinux = "make unit_tests";
        p.estInstalledMb = 5;
        p.estTempBuildMb = 25;
        p.estBuildSeconds = 30;
        p.coreZeroDep = true;
        p.notes = "Linux/POSIX-only. Installs quantalista and lista_sorrel with 0 deps; enable libpq toggle for quantalista-tui & bridge.";
        list.push_back(std::move(p));
    }

    // 9. quanta_memora
    {
        ProjectSpec p;
        p.id = "quanta_memora";
        p.displayName = "QuantaMemora";
        p.summary = "C++17 project template generator and standalone CBT utilities";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"template_generator", "template_generator", "",
             {"src/template_generator.cpp", "src/TemplateLoader.cpp"},
             {"src"}, {}, {}, DependencyId::None, false, false},
            {"thought_record_journal", "thought_record_journal", "",
             {"cbt_apps/thought_record_journal.cpp"}, {}, {}, {}, DependencyId::None, false, false},
            {"mood_emotion_tracker", "mood_emotion_tracker", "",
             {"cbt_apps/mood_emotion_tracker.cpp"}, {}, {}, {}, DependencyId::None, false, false},
            {"cognitive_distortion_identifier", "cognitive_distortion_identifier", "",
             {"cbt_apps/cognitive_distortion_identifier.cpp"}, {}, {}, {}, DependencyId::None, false, false}
        };
        p.assets = {{"SQL", "SQL", ""}};
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.estInstalledMb = 4;
        p.estTempBuildMb = 10;
        p.estBuildSeconds = 8;
        p.coreZeroDep = true;
        p.notes = "Compiles src/template_generator.cpp directly (avoids stale path in build_all.cpp) plus 3 CBT apps.";
        list.push_back(std::move(p));
    }

    // 10. quanta_occipita
    {
        ProjectSpec p;
        p.id = "quanta_occipita";
        p.displayName = "QuantaOccipita";
        p.summary = "QuantaSoft module bootstrapper and structural SDD suite generator";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"quanta_occipita", "quanta_occipita", "",
             {"src/main.cpp"}, {"src"}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.testCommandLinux = "make test";
        p.testCommandWindows = "mingw32-make test";
        p.estInstalledMb = 2;
        p.estTempBuildMb = 6;
        p.estBuildSeconds = 6;
        p.coreZeroDep = true;
        p.notes = "Single translation unit C++17 compile with zero external dependencies.";
        list.push_back(std::move(p));
    }

    // 11. quanta_pie (Windows-only)
    {
        ProjectSpec p;
        p.id = "quanta_pie";
        p.displayName = "QuantaPie";
        p.summary = "QuantaVerse CBT text adventure console game (Win32 Console)";
        p.platform = PlatformSupport::WindowsOnly;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"quanta_pie", "quanta_pie", "",
             {"glob:src/*.cpp", "glob:src/objects/*.cpp", "glob:src/players/*.cpp", "glob:src/platform/*.cpp"},
             {"src"}, {}, {}, DependencyId::None, true, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.estInstalledMb = 1;
        p.estTempBuildMb = 5;
        p.estBuildSeconds = 5;
        p.coreZeroDep = true;
        p.notes = "Windows-only: uses unguarded <windows.h> and <conio.h> in WindowsConsole.";
        list.push_back(std::move(p));
    }

    // 12. quanta_porto (POSIX/Linux-only)
    {
        ProjectSpec p;
        p.id = "quanta_porto";
        p.displayName = "QuantaPorto";
        p.summary = "PQL task controller & manager (+ optional heavy Python ML pipeline)";
        p.platform = PlatformSupport::PosixOnly;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"porto_manager", "porto_manager", "",
             {"interface/porto_manager.cpp", "interface/Config.cpp"},
             {"interface"}, {}, {}, DependencyId::None, false, true}
        };
        p.assets = {
            {"rules", "rules", ""},
            {"prompts", "prompts", ""}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.optionalRuntimes = {
            {DependencyId::PythonMlHeavy, "Install heavy ML stack (torch, transformers, spacy, shap) [3-10 GB!]", 4500,
             "python3 -m pip install --user -r scripts/ml/requirements.txt",
             "python -m pip install --user -r scripts/ml/requirements.txt", true}
        };
        p.estInstalledMb = 1;
        p.estTempBuildMb = 4;
        p.estBuildSeconds = 3;
        p.coreZeroDep = true;
        p.notes = "Linux/POSIX-only (<sys/wait.h>). Optional ML stack requires 3-10 GB disk.";
        list.push_back(std::move(p));
    }

    // 13. quanta_pulsa
    {
        ProjectSpec p;
        p.id = "quanta_pulsa";
        p.displayName = "QuantaPulsa";
        p.summary = "LLM agent latency, coherence, and hallucination log monitor";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"QuantaPulsa", "QuantaPulsa", "",
             {"src/QuantaPulsa.cpp", "src/LogParser.cpp"},
             {"include"}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.estInstalledMb = 1;
        p.estTempBuildMb = 3;
        p.estBuildSeconds = 2;
        p.coreZeroDep = true;
        p.notes = "Direct compile bypasses CMake's network FetchContent for GoogleTest so offline builds work.";
        list.push_back(std::move(p));
    }

    // 14. quanta_quilida
    {
        ProjectSpec p;
        p.id = "quanta_quilida";
        p.displayName = "QuantaQuilida";
        p.summary = "Fact-checking, bias analysis, and quality verification CLI";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "11";
        p.targets = {
            {"QuantaQuilida", "QuantaQuilida", "",
             {"src/main.cpp", "src/FactChecker.cpp", "src/BiasAnalyzer.cpp", "src/Reporting.cpp"},
             {"src"}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.estInstalledMb = 1;
        p.estTempBuildMb = 2;
        p.estBuildSeconds = 2;
        p.coreZeroDep = true;
        p.notes = "Minimal C++11 binary with zero external dependencies.";
        list.push_back(std::move(p));
    }

    // 15. quanta_retina
    {
        ProjectSpec p;
        p.id = "quanta_retina";
        p.displayName = "QuantaRetina";
        p.summary = "ASCII network graph renderer (+ optional Node workflow web UI)";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"QuantaGraph", "QuantaGraph", "",
             {"src/main.cpp", "src/graph_logic.cpp"},
             {"src"}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.optionalRuntimes = {
            {DependencyId::NodeJs, "Install Node workflow UI runtime (app/frontend, no dev browsers)", 25,
             "npm --prefix app/frontend install --omit=dev",
             "npm --prefix app/frontend install --omit=dev", false}
        };
        p.estInstalledMb = 1;
        p.estTempBuildMb = 2;
        p.estBuildSeconds = 2;
        p.coreZeroDep = true;
        p.notes = "Pure standard C++ graph binary; Node web UI excludes Cypress/Playwright dev browsers.";
        list.push_back(std::move(p));
    }

    // 16. quanta_sensa (Strictly Linux-only: inotify)
    {
        ProjectSpec p;
        p.id = "quanta_sensa";
        p.displayName = "QuantaSensa";
        p.summary = "Autonomous agent parent controller (Linux inotify + Python agent)";
        p.platform = PlatformSupport::LinuxOnly;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"parent_controller", "parent_controller", "",
             {"src/main.cpp", "src/config.cpp", "src/file_watcher.cpp", "src/logger.cpp"},
             {"include"}, {"-pthread"}, {}, DependencyId::None, false, true}
        };
        p.assets = {
            {"config.yaml", "config.yaml", ""},
            {"src/agent.py", "agent.py", ""}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.optionalRuntimes = {
            {DependencyId::Python, "Install Python psutil for optional resource monitoring", 15,
             "python3 -m pip install --user psutil",
             "python -m pip install --user psutil", false}
        };
        p.estInstalledMb = 1;
        p.estTempBuildMb = 4;
        p.estBuildSeconds = 4;
        p.coreZeroDep = true;
        p.notes = "Strictly Linux-only (<sys/inotify.h>, mkfifo, fork, termios).";
        list.push_back(std::move(p));
    }

    // 17. quanta_serene (C++20 + native DB/crypto/network/ical deps)
    {
        ProjectSpec p;
        p.id = "quanta_serene";
        p.displayName = "QuantaSerene";
        p.summary = "Appointment web server & encrypted staff terminal (C++20, PostgreSQL)";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::MakeTargets;
        p.cppStd = "20";
        p.targets = {
            {"QuantaSerene", "QuantaSerene", "QuantaSerene", {}, {}, {}, {}, DependencyId::None, false, false},
            {"QuantaSereneStaff", "QuantaSereneStaff", "QuantaSereneStaff", {}, {}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {
            DependencyId::Cxx20Compiler,
            DependencyId::Make,
            DependencyId::LibPq,
            DependencyId::OpenSslCurlIcal
        };
        p.testCommandLinux = "make test-unit";
        p.testCommandWindows = "mingw32-make test-unit";
        p.estInstalledMb = 5;
        p.estTempBuildMb = 25;
        p.estBuildSeconds = 45;
        p.coreZeroDep = false;
        p.notes = "Requires C++20 compiler, libpq, OpenSSL (libssl/libcrypto), libcurl, and libical.";
        list.push_back(std::move(p));
    }

    // 18. quanta_synapse (POSIX/Linux-only C++ tools)
    {
        ProjectSpec p;
        p.id = "quanta_synapse";
        p.displayName = "QuantaSynapse";
        p.summary = "TissDB knowledge-base CLI and terminal review TUI";
        p.platform = PlatformSupport::PosixOnly;
        p.buildMethod = BuildMethod::MakeTargets;
        p.cppStd = "17";
        p.buildSubdir = "cpp";
        p.targets = {
            {"kb_cli", "build/kb_cli", "build/kb_cli", {}, {}, {}, {}, DependencyId::None, false, true},
            {"kb_review", "build/kb_review", "build/kb_review", {}, {}, {}, {}, DependencyId::None, false, true}
        };
        p.requiredDeps = {DependencyId::CxxCompiler, DependencyId::Make};
        p.testCommandLinux = "make -C cpp test";
        p.estInstalledMb = 3;
        p.estTempBuildMb = 15;
        p.estBuildSeconds = 15;
        p.coreZeroDep = true;
        p.notes = "Linux/POSIX-only C++ binaries (POSIX sockets + termios). Python library is stdlib-only.";
        list.push_back(std::move(p));
    }

    // 19. quanta_tissu
    {
        ProjectSpec p;
        p.id = "quanta_tissu";
        p.displayName = "QuantaTissu";
        p.summary = "TissDB NoSQL/SQL/RDF server, TissLang CLI tools, and optional Qt5 IDE";
        p.platform = PlatformSupport::CrossPlatform;
        p.buildMethod = BuildMethod::DirectCompile;
        p.cppStd = "17";
        p.targets = {
            {"tissdb", "tissdb", "",
             {
                 "tissdb/main.cpp",
                 "tissdb/api/http_server.cpp",
                 "tissdb/audit/audit_logger.cpp",
                 "tissdb/auth/rbac.cpp",
                 "tissdb/auth/token_manager.cpp",
                 "tissdb/common/binary_stream_buffer.cpp",
                 "tissdb/common/checksum.cpp",
                 "tissdb/common/document.cpp",
                 "tissdb/common/ntriples.cpp",
                 "tissdb/common/rdf.cpp",
                 "tissdb/common/schema_validator.cpp",
                 "tissdb/common/serialization.cpp",
                 "tissdb/crypto/kms.cpp",
                 "tissdb/json/json.cpp",
                 "tissdb/query/executor.cpp",
                 "tissdb/query/executor_common.cpp",
                 "tissdb/query/executor_delete.cpp",
                 "tissdb/query/executor_insert.cpp",
                 "tissdb/query/executor_select.cpp",
                 "tissdb/query/executor_sparql.cpp",
                 "tissdb/query/executor_update.cpp",
                 "tissdb/query/join_algorithms.cpp",
                 "tissdb/query/parser.cpp",
                 "tissdb/query/sparql_parser.cpp",
                 "tissdb/storage/collection.cpp",
                 "tissdb/storage/database_manager.cpp",
                 "tissdb/storage/indexer.cpp",
                 "tissdb/storage/lsm_tree.cpp",
                 "tissdb/storage/memtable.cpp",
                 "tissdb/storage/native_b_tree.cpp",
                 "tissdb/storage/sstable.cpp",
                 "tissdb/storage/transaction_manager.cpp",
                 "tissdb/storage/triple_store.cpp",
                 "tissdb/storage/wal.cpp",
                 "quanta_tissu/tisslm/program/ddl_parser.cpp",
                 "quanta_tissu/tisslm/program/schema_manager.cpp",
                 "quanta_tissu/tisslm/program/tissu_sinew.cpp",
                 "tests/db/http_client.cpp"
             },
             {"tissdb", "quanta_tissu/tisslm/program", "."},
             {"-latomic", "-lpthread"},
             {"-lws2_32", "-lpthread"},
             DependencyId::None, false, false},
            {"tiss-search-replace", "tiss-search-replace", "",
             {"quanta_tissu/tisslm/program/c/cli/search_replace.cpp"},
             {}, {}, {}, DependencyId::None, false, false}
        };
        p.requiredDeps = {DependencyId::CxxCompiler};
        p.optionalRuntimes = {
            {DependencyId::Qt5, "Build optional Qt5 TissLangIDE & tiss-lint (quanta_tissu/tisslm/program/c)", 350,
             "cmake -S quanta_tissu/tisslm/program/c -B build_qt5 && cmake --build build_qt5",
             "cmake -S quanta_tissu/tisslm/program/c -B build_qt5 && cmake --build build_qt5", false},
            {DependencyId::Python, "Install Python requirements (numpy, regex, requests)", 120,
             "python3 -m pip install --user -r requirements.txt",
             "python -m pip install --user -r requirements.txt", false}
        };
        p.estInstalledMb = 6;
        p.estTempBuildMb = 45;
        p.estBuildSeconds = 45;
        p.coreZeroDep = true;
        p.notes = "Builds tissdb cross-platform (-lws2_32 on Windows, -latomic on Linux) + tiss-search-replace. Qt5 IDE is optional.";
        list.push_back(std::move(p));
    }

    for (auto& proj : list) {
        if (proj.repoUrl.empty()) {
            proj.repoUrl = "https://github.com/drtamarojgreen/" + proj.id + ".git";
        }
    }

    return list;
}

std::vector<OptionalDepInfo> buildOptionalDepCatalog() {
    return {
        {DependencyId::LibPq, "libpq", "PostgreSQL client (libpq)",
         "Unlocks quantalista-tui, quantalista-bridge (Linux) & QuantaSerene", 25, false},
        {DependencyId::OpenSslCurlIcal, "net_crypto", "OpenSSL + libcurl + libical",
         "Unlocks QuantaSerene, QuantaSereneStaff & Windows quanta_haba gui_editor", 40, false},
        {DependencyId::Qt5, "qt5", "Qt5 (Core/Gui/Widgets)",
         "Unlocks optional TissLangIDE & tiss-lint in quanta_tissu", 400, false},
        {DependencyId::Python, "python", "Python companion packages",
         "Lightweight pip deps for quanta_haba, quanta_tissu, quanta_dorsa, quanta_sensa", 250, false},
        {DependencyId::PythonMlHeavy, "python_ml", "Heavy ML stack (quanta_porto)",
         "PyTorch, Transformers, SpaCy, SHAP (WARNING: 3-10 GB disk!)", 4500, true},
        {DependencyId::NodeJs, "nodejs", "Node.js UI (quanta_retina)",
         "Installs quanta_retina/app/frontend runtime deps (excludes test browsers)", 25, false},
        {DependencyId::RLang, "r_lang", "R statistical pipeline (quanta_dorsa)",
         "Installs ggplot2 & GGally for quanta_dorsa/r_analysis", 450, false}
    };
}

} // namespace

const std::vector<ProjectSpec>& allProjects() {
    static const std::vector<ProjectSpec> kProjects = buildProjectCatalog();
    return kProjects;
}

const ProjectSpec* findProjectById(const std::string& id) {
    for (const auto& p : allProjects()) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const std::vector<OptionalDepInfo>& optionalDependencyCatalog() {
    static const std::vector<OptionalDepInfo> kDeps = buildOptionalDepCatalog();
    return kDeps;
}

std::string platformBadge(PlatformSupport p) {
    switch (p) {
        case PlatformSupport::CrossPlatform: return "ALL";
        case PlatformSupport::LinuxOnly: return "LINUX";
        case PlatformSupport::PosixOnly: return "POSIX";
        case PlatformSupport::WindowsOnly: return "WIN";
    }
    return "ALL";
}

std::string dependencyName(DependencyId dep) {
    switch (dep) {
        case DependencyId::None: return "none";
        case DependencyId::CxxCompiler: return "C++17 compiler (g++/clang++)";
        case DependencyId::Cxx20Compiler: return "C++20 compiler (g++ 10+/clang++ 12+)";
        case DependencyId::CMake: return "CMake";
        case DependencyId::Make: return "Make";
        case DependencyId::LibPq: return "libpq (PostgreSQL client)";
        case DependencyId::OpenSslCurlIcal: return "OpenSSL + libcurl + libical";
        case DependencyId::Qt5: return "Qt5";
        case DependencyId::Python: return "Python 3";
        case DependencyId::PythonMlHeavy: return "Python ML stack (torch/transformers)";
        case DependencyId::NodeJs: return "Node.js + npm";
        case DependencyId::RLang: return "R (Rscript)";
    }
    return "unknown";
}

bool isProjectSupportedOnHost(const ProjectSpec& proj, pq::platform::HostOs os) {
    switch (proj.platform) {
        case PlatformSupport::CrossPlatform:
            return true;
        case PlatformSupport::LinuxOnly:
            return os == pq::platform::HostOs::Linux;
        case PlatformSupport::PosixOnly:
            return os == pq::platform::HostOs::Linux || os == pq::platform::HostOs::Other;
        case PlatformSupport::WindowsOnly:
            return os == pq::platform::HostOs::Windows;
    }
    return false;
}

bool isTargetSupportedOnHost(const BinaryTarget& target, pq::platform::HostOs os) {
    if (target.windowsOnly && os != pq::platform::HostOs::Windows) return false;
    if (target.linuxOnly && os == pq::platform::HostOs::Windows) return false;
    return true;
}

} // namespace pq::catalog
