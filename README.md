# PrismQuanta

**PrismQuanta** is the local-first orchestration hub, native C++17 installer, and monitored development suite for the `quanta_*` AI ecosystem—uniting **Retina**, **TissDB**, **Lista**, **Glia**, **Alarma**, and **Pulsa** for transparent, auditable, offline-capable software and AI development.

> *"We didn't just build a system. We raised a mind."*

---

## Monitored Development Dashboard (Retina + TissDB)

PrismQuanta connects the `quanta_*` toolkits into a live local workspace where **Retina** serves as an interactive architecture and planning scratchpad backed directly by **TissDB** (`knowledge_base`):

| Component | Role in Monitored Development |
| :--- | :--- |
| **Quanta Retina** (`quanta_retina`) | Interactive visual project designer, timeline, task board, and scratchpad UI (`http://localhost:4173` & `http://127.0.0.1:4173`) |
| **Quanta Tissu / TissDB** (`quanta_tissu`) | Local NoSQL knowledge base storing project metadata, snapshots, improvements, lessons learned, and live Retina workflows (`http://127.0.0.1:9876/knowledge_base`) |
| **Quanta Lista** (`quanta_lista`) | Task queue and prioritization (`pending`, `in_progress`, `completed`, `failed`) synchronized with TissDB |
| **Quanta Glia** (`quanta_glia`) | Repository governance, structural verification, restriction checks, and Sorrel SDD auditing |
| **Quanta Alarma** (`quanta_alarma`) | Static artifact risk auditing and anomaly detection |
| **Quanta Pulsa** (`quanta_pulsa`) | Latency, token, and coherence telemetry monitoring |

### Interactive Workflow Canvas
The dual-stack Retina-to-TissDB bridge (`scripts/retina_tissdb_bridge.py`) binds both IPv4 (`127.0.0.1`) and IPv6 (`::1` / `localhost`), auto-authenticates the local scratchpad session, and loads the monitored project workspace immediately:

![Retina Monitored Development Graph Canvas](docs/screenshots/retina-dashboard-graph.png)

### Node Properties & Live TissDB Notes
Selecting any component opens its inspector for status, scheduling, tags, and notes. Edits persist directly to TissDB (`retina_workflows`) and mirror scratchpad notes and annotations into `knowledge_base/guidance`:

![Retina Node Properties and TissDB Notes Inspector](docs/screenshots/retina-node-inspector.png)

### Project Timeline
The Timeline tab tracks scheduled Quanta and human work items across the active project window:

![Retina Timeline View](docs/screenshots/retina-timeline.png)

### Cross-Project Task Management
The Tasks view aggregates and filters work items by status, tags, assignee, and text search across saved workspaces:

![Retina Tasks View](docs/screenshots/retina-tasks.png)

### Scratchpad & Lessons Learned Chat (`/chat`)
Team Chat at `/chat` provides local `# Design Scratchpad`, `# Lessons Learned`, and `# General` channels backed by TissDB, automatically capturing lessons into the knowledge base:

![Retina Lessons Learned Chat](docs/screenshots/retina-chat-lessons.png)

---

## Quick Start: Installing the Quanta Ecosystem

PrismQuanta includes a zero-dependency C++17 TUI and CLI installer (`installer/`) supporting native **Linux** and native **Windows** (no WSL required). By default, binaries install to `~/.quanta/bin` with check-first `PATH` integration and RAM-safe parallel builds.

### Linux (one-line curl install)
```sh
curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh
```

Or install specific projects non-interactively:
```sh
curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh -s -- --projects quanta_tissu,quanta_glia,quanta_alarma,quanta_pulsa,quanta_lista,quanta_retina
```

### Windows (Native PowerShell, no WSL)
```powershell
.\install.ps1
```

Or build the interactive TUI installer directly with CMake/MinGW:
```powershell
cmake -S installer -B installer/build -G Ninja
cmake --build installer/build
.\installer\build\prismquanta_installer.exe
```

### Docker (Full Linux Ecosystem Container)
```sh
docker build -t prismquanta-ecosystem .
docker run --rm -it prismquanta-ecosystem
```

---

## Running the Monitored Development Environment

### Native Windows (PowerShell)
```powershell
# Initialize TissDB knowledge base, start Retina scratchpad, and capture baseline snapshot
.\scripts\monitored_dev.ps1 init -AutoBuild

# Record a progress snapshot and store a lesson in TissDB
.\scripts\monitored_dev.ps1 snapshot -Note "Updated Retina dashboard" -Lesson "Keep project descriptions free of local paths"

# Manage Lista tasks synced to TissDB
.\scripts\monitored_dev.ps1 task add -Description "Design next milestone" -Priority high
.\scripts\monitored_dev.ps1 task list
.\scripts\monitored_dev.ps1 task complete -TaskId task_001 -Summary "Completed milestone design"

# Inspect knowledge base history or service status
.\scripts\monitored_dev.ps1 kb history
.\scripts\monitored_dev.ps1 status

# Stop background services
.\scripts\monitored_dev.ps1 stop
```

### Linux / Docker (Bash)
```bash
./scripts/monitored_dev.sh init --auto-build
./scripts/monitored_dev.sh snapshot --note "Baseline verification" --lesson "Verify Glia stays at 0 violations"
./scripts/monitored_dev.sh task add "Add SDD scenario" --priority high
./scripts/monitored_dev.sh status
./scripts/monitored_dev.sh stop
```

Once started, open **`http://localhost:4173`** (or **`http://127.0.0.1:4173`**) in your browser.

---

## Building, Testing, and Cleaning

```sh
# Build installer + legacy C++ interface
make all

# Run installer unit tests, SDD adversarial selftests, and interface unit tests
make test

# Remove all build directories and transient artifacts
make clean-artifacts
```

---

## Project Structure

```plaintext
prismquanta/
├── Dockerfile                        # Multi-stage Debian Linux ecosystem container
├── Makefile                          # Root build, test, and clean-artifacts targets
├── install.sh / install.ps1          # One-line Linux curl & native Windows installers
├── setup_environment.sh              # Local ecosystem bootstrapper
├── installer/                        # Zero-dependency C++17 TUI & CLI installer + SDD tests
│   ├── include/                      # Catalog, planner, prober, runner, TUI headers
│   ├── src/                          # Cross-platform Win32 & POSIX implementation
│   └── tests/                        # Unit tests & Sorrel SDD verification suites
├── interface/                        # C++ PrismQuanta daemon, CLI interface, and tests
├── scripts/
│   ├── monitored_dev.ps1             # Native Windows monitored development controller
│   ├── monitored_dev.sh              # Linux / Docker monitored development controller
│   ├── monitored_dev_engine.py       # TissDB client + Glia/Alarma/Pulsa/Lista collectors
│   ├── retina_tissdb_bridge.py       # Dual-stack auto-auth Retina-to-TissDB server
│   └── ...                           # PQL, planning, rule enforcement, and ethics scripts
├── docs/
│   ├── screenshots/                  # Retina monitored development screenshots
│   └── ETHICS_ENHANCEMENT_README.md  # AI ethics and bias detection documentation
├── config/                           # Rules and priority configurations
├── rules/                            # PQL XML schemas and rule definitions
└── tests/                            # Integration and BDD test suites
```

---

## Core Concepts: PQL, Rules, and AI Ethics

PrismQuanta builds on the QuantaPorto cognitive governance model:

- **PQL (QuantaPorto Language):** An XML-defined intermediate language (`rules/pql.xsd`) for expressing tasks, constraints, and reflection criteria without syntax clutter.
- **Rule System & Soft Consequences:** Rules encode behavioral expectations and guide agents toward structured reflection rather than brittle hard stops (`scripts/rule_enforcer.sh`, `scripts/pql_test_and_consequence.sh`).
- **AI Ethics & Bias Detection:** Multi-method bias detection and severity-based mitigation integrated into the task pipeline (`scripts/ethics_bias_checker.sh`, `scripts/enhanced_task_manager.sh`). See [docs/ETHICS_ENHANCEMENT_README.md](docs/ETHICS_ENHANCEMENT_README.md) for full details.
- **Local Autonomy:** Every core workflow—installer, database (`TissDB`), visual scratchpad (`Retina`), governance (`Glia`), auditing (`Alarma`), and telemetry (`Pulsa`)—runs fully offline on your local machine.

---

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE) file for details.
