# PrismQuanta Local Binary Installer (Zero-Dependency C++17 TUI)

A native **Windows** and **Linux** zero-dependency C++17 terminal installer for building and installing the `quanta_*` binaries from the parent workspace into `~/.quanta/bin`.

## Key Features
- **Zero external dependencies:** Builds with only a C++17 compiler (`g++` or `clang++`) and native OS APIs (Win32 Console + Registry on Windows; POSIX `termios`/`ioctl`/`poll` on Linux).
- **Native OS awareness (no WSL):** Automatically detects the host OS and enables only natively buildable projects (15 on Windows, 18 on Linux).
- **Default prefix & check-first `PATH`:** Installs binaries to `~/.quanta/bin` (`%USERPROFILE%\.quanta\bin` on Windows) and companion data to `~/.quanta/share/<project>`. The `Add to PATH` toggle defaults to checked and always inspects both live and persistent `PATH` first to avoid duplicates.
- **Strict `sorrel` naming:** Installs only `glia_sorrel` (from `quanta_glia`) and `lista_sorrel` (from `quanta_lista`).
- **Probe, gate & install prompt:** Probes installed compilers, native dev libraries (`libpq`, OpenSSL/libcurl/libical, Qt5), and optional runtimes (Python, heavy ML stack, Node.js, R), gates dependent targets, and prompts to run the detected OS package manager (`apt-get`/`dnf`/`pacman`/`zypper` on Linux; `winget`/`choco`/`scoop`/MSYS2 on Windows).
- **RAM & disk safety:** Auto-caps parallel workers by free RAM, defaults to Release (`-O2`), and cleans per-project temporary build directories automatically.

## Quick Install on a Fresh Machine

### Linux (`curl`)
Clones `prismquanta` and the Linux `quanta_*` repositories locally into `~/.quanta/src`, builds `prismquanta_installer`, and launches the TUI (or installs non-interactively):
```sh
curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh

# Non-interactive core install:
curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh -s -- --install-core

# Clone repositories only (no build):
curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh -s -- --clone-only --workspace "$HOME/.quanta/src"
```

### Windows (PowerShell, native — no WSL)
```powershell
irm https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.ps1 | iex
```

### Linux Container (Docker)
Build the entire Linux PrismQuanta ecosystem (18 Linux-compatible `quanta_*` projects + `pq_daemon` + `prismquanta_interface` + `prismquanta_installer`) in a multi-stage Debian container:
```bash
# Full Linux ecosystem
docker build -t prismquanta:latest .

# Core zero-dependency set only
docker build --build-arg QUANTA_PROJECTS=core -t prismquanta:core .

# Selected subset of projects
docker build --build-arg QUANTA_PROJECTS=quanta_glia,quanta_alarma,quanta_tissu -t prismquanta:mini .

# Run interactive shell with ~/.quanta/bin on PATH
docker run --rm -it prismquanta:latest
```

## Building

### Linux (Make or CMake)
```bash
cd installer
make          # builds build/prismquanta_installer
make test     # runs unit tests
make sdd      # runs adversarial SDD harness selftest + all 5 installer SDD suites
```
Or with CMake:
```bash
cmake -S installer -B installer/build -DCMAKE_BUILD_TYPE=Release
cmake --build installer/build
ctest --test-dir installer/build --output-on-failure
```

### Windows (MinGW / PowerShell)
```powershell
cd installer
mingw32-make        # builds build/prismquanta_installer.exe
mingw32-make test   # runs unit tests
mingw32-make sdd    # runs adversarial SDD harness selftest + all 5 installer SDD suites
```
Or with CMake + Ninja / MinGW Makefiles:
```powershell
cmake -S installer -B installer/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build installer/build
ctest --test-dir installer/build --output-on-failure
```

## SDD Test Suites (`tests/sdd/`)

The installer includes a cross-platform, process-isolated Sorrel SDD suite (48 scenarios across 5 `.facts` files) plus a 22-check adversarial harness self-test (`tests/sdd/selftest/run_selftest.{ps1,sh}`):
- `facts/catalog_and_sorrel.facts` — 19-project catalog, zero binary collisions, `glia_sorrel` & `lista_sorrel` exclusivity, companion data assets.
- `facts/windows_installer.facts` — native Windows defaults (`~/.quanta/bin`), check-first `PATH`, no-WSL gating, `quanta_pie`/`quanta_haba`/`quanta_serene`/`tissdb` rules, and `winget`/MSYS2 package prompts.
- `facts/linux_installer.facts` — POSIX shell-profile `PATH` idempotency, Linux-native projects (`quanta_sensa`, `quanta_lista` + `lista_sorrel`, `quanta_synapse`), `tissdb` flags, and `apt`/`dnf`/`pacman` prompts.
- `facts/resources_and_manifest.facts` — RAM-safe parallel worker limits, heavy ML disk guard, and manifest/uninstall lifecycle.
- `facts/installer_structure.facts` — dual Windows/POSIX backend wiring, zero WSL references, header guards, and repository hygiene.

## Running

```bash
# Interactive TUI
./build/prismquanta_installer

# Non-interactive CLI modes
./build/prismquanta_installer --status
./build/prismquanta_installer --list
./build/prismquanta_installer --install-core --dry-run
./build/prismquanta_installer --projects quanta_glia,quanta_alarma
./build/prismquanta_installer --uninstall quanta_alarma
./build/prismquanta_installer --uninstall-all --remove-path
```
