#!/bin/sh
# ==============================================================================
# PrismQuanta Ecosystem Bootstrap & Installer (Linux / POSIX)
#
# Can be run directly on a fresh machine with curl:
#   curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh
#
# Or non-interactively with options:
#   curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | \
#     sh -s -- --install-core --bin-dir "$HOME/.quanta/bin"
#
# Or clone all Linux repositories locally without launching the TUI:
#   curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | \
#     sh -s -- --clone-only --workspace "$HOME/.quanta/src"
# ==============================================================================

set -eu

DEFAULT_ORG_URL="https://github.com/drtamarojgreen"
ORG_URL="${PRISMQUANTA_ORG_URL:-$DEFAULT_ORG_URL}"
PRISM_REF="${PRISMQUANTA_REF:-main}"
QUANTA_HOME="${QUANTA_HOME:-$HOME/.quanta}"
BIN_DIR="${QUANTA_HOME}/bin"
WORKSPACE_DIR=""
CLONE_REPOS=1
CLONE_ONLY=0
UPDATE_EXISTING=0
INCLUDE_WIN_REPOS=0
NON_INTERACTIVE=0
INSTALL_MODE="tui"
SELECTED_PROJECTS=""
ENABLE_DEPS=""
ADD_TO_PATH=1
JOBS=""
DRY_RUN=0

LINUX_QUANTA_REPOS="
quanta_alarma
quanta_cerebra
quanta_cogno
quanta_dorsa
quanta_ethos
quanta_glia
quanta_haba
quanta_lista
quanta_memora
quanta_occipita
quanta_porto
quanta_pulsa
quanta_quilida
quanta_retina
quanta_sensa
quanta_serene
quanta_synapse
quanta_tissu
"

WINDOWS_ONLY_REPOS="quanta_pie"

init_colors() {
    if [ -t 1 ] && [ -z "${NO_COLOR:-}" ]; then
        C_RED=$(printf '\033[0;31m')
        C_GREEN=$(printf '\033[0;32m')
        C_YELLOW=$(printf '\033[0;33m')
        C_BLUE=$(printf '\033[0;34m')
        C_NC=$(printf '\033[0m')
    else
        C_RED=""
        C_GREEN=""
        C_YELLOW=""
        C_BLUE=""
        C_NC=""
    fi
}

info() { printf '%s[info]%s %s\n' "$C_BLUE" "$C_NC" "$1"; }
ok()   { printf '%s[ok]%s %s\n' "$C_GREEN" "$C_NC" "$1"; }
warn() { printf '%s[warn]%s %s\n' "$C_YELLOW" "$C_NC" "$1" >&2; }
die()  { printf '%s[error]%s %s\n' "$C_RED" "$C_NC" "$1" >&2; exit 1; }

usage() {
    cat <<EOF
PrismQuanta Ecosystem Bootstrapper (curl-compatible)

Usage:
  curl -fsSL https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.sh | sh
  sh install.sh [OPTIONS]

Options:
  --workspace DIR          Directory where prismquanta and quanta_* repos are cloned
                           (default: existing parent checkout or \$HOME/.quanta/src)
  --bin-dir DIR            Directory for installed binaries (default: \$HOME/.quanta/bin)
  --quanta-home DIR        PrismQuanta data home (default: \$HOME/.quanta)
  --org-url URL            Base GitHub org URL (default: ${DEFAULT_ORG_URL})
  --ref REF                Git branch/tag for prismquanta (default: main)
  --projects a,b,c         Clone/install only comma-separated quanta_* repositories
  --clone-only             Clone repositories locally and exit without building
  --no-clone               Skip cloning quanta_* repos (only ensure prismquanta exists)
  --update                 Run 'git pull --ff-only' on already-cloned repositories
  --include-windows-repos  Also clone Windows-only repos (quanta_pie)
  --install-core           Build and install core zero-dep projects non-interactively
  --all-linux              Build and install all 18 Linux-compatible projects non-interactively
  --enable-dep KEY         Enable optional dep (repeatable: libpq, net_crypto, qt5, python, nodejs, r_lang)
  --no-path                Do not modify shell profile PATH
  --non-interactive        Do not launch interactive TUI (runs --install-core if no mode set)
  --jobs N                 Parallel build workers (default: RAM-safe auto)
  --dry-run                Print planned actions without writing binaries or modifying PATH
  -h, --help               Show this help message
EOF
}

parse_args() {
    while [ $# -gt 0 ]; do
        case "$1" in
            --workspace)
                [ $# -ge 2 ] || die "Missing value for --workspace"
                WORKSPACE_DIR="$2"; shift 2 ;;
            --bin-dir)
                [ $# -ge 2 ] || die "Missing value for --bin-dir"
                BIN_DIR="$2"; shift 2 ;;
            --quanta-home)
                [ $# -ge 2 ] || die "Missing value for --quanta-home"
                QUANTA_HOME="$2"; shift 2 ;;
            --org-url)
                [ $# -ge 2 ] || die "Missing value for --org-url"
                ORG_URL="$2"; shift 2 ;;
            --ref)
                [ $# -ge 2 ] || die "Missing value for --ref"
                PRISM_REF="$2"; shift 2 ;;
            --projects)
                [ $# -ge 2 ] || die "Missing value for --projects"
                SELECTED_PROJECTS="$2"; shift 2 ;;
            --clone-only)
                CLONE_ONLY=1; shift ;;
            --no-clone)
                CLONE_REPOS=0; shift ;;
            --update)
                UPDATE_EXISTING=1; shift ;;
            --include-windows-repos)
                INCLUDE_WIN_REPOS=1; shift ;;
            --install-core)
                INSTALL_MODE="install-core"; NON_INTERACTIVE=1; shift ;;
            --all-linux)
                INSTALL_MODE="all-linux"; NON_INTERACTIVE=1; shift ;;
            --enable-dep)
                [ $# -ge 2 ] || die "Missing value for --enable-dep"
                if [ -z "$ENABLE_DEPS" ]; then ENABLE_DEPS="$2"; else ENABLE_DEPS="$ENABLE_DEPS,$2"; fi
                shift 2 ;;
            --no-path)
                ADD_TO_PATH=0; shift ;;
            --non-interactive)
                NON_INTERACTIVE=1; shift ;;
            --jobs)
                [ $# -ge 2 ] || die "Missing value for --jobs"
                JOBS="$2"; shift 2 ;;
            --dry-run)
                DRY_RUN=1; shift ;;
            -h|--help)
                usage; exit 0 ;;
            *)
                die "Unknown option: $1 (use --help)" ;;
        esac
    done
}

detect_workspace() {
    if [ -n "$WORKSPACE_DIR" ]; then
        return
    fi

    # If invoked from a local checkout of prismquanta, reuse its parent workspace.
    if [ -f "$0" ]; then
        SCRIPT_DIR=$(cd "$(dirname "$0")" 2>/dev/null && pwd || printf '')
        if [ -n "$SCRIPT_DIR" ] && [ -f "${SCRIPT_DIR}/installer/CMakeLists.txt" ]; then
            WORKSPACE_DIR=$(cd "${SCRIPT_DIR}/.." 2>/dev/null && pwd || printf '')
            if [ -n "$WORKSPACE_DIR" ]; then
                return
            fi
        fi
    fi

    if [ -f "./installer/CMakeLists.txt" ] && [ -f "./environment.txt" ]; then
        WORKSPACE_DIR=$(cd ".." 2>/dev/null && pwd || printf '')
        if [ -n "$WORKSPACE_DIR" ]; then
            return
        fi
    fi

    WORKSPACE_DIR="${QUANTA_HOME}/src"
}

check_prereqs() {
    command -v git >/dev/null 2>&1 || die "git is required. Install git and re-run."
    if [ "$CLONE_ONLY" -eq 1 ]; then
        return
    fi
    if ! command -v g++ >/dev/null 2>&1 && ! command -v clang++ >/dev/null 2>&1; then
        warn "No C++17 compiler (g++/clang++) found."
        if command -v apt-get >/dev/null 2>&1; then
            warn "Install with: sudo apt-get update && sudo apt-get install -y g++ cmake make git"
        elif command -v dnf >/dev/null 2>&1; then
            warn "Install with: sudo dnf install -y gcc-c++ cmake make git"
        elif command -v pacman >/dev/null 2>&1; then
            warn "Install with: sudo pacman -S --needed gcc cmake make git"
        fi
        die "C++17 compiler is required to build PrismQuanta."
    fi
    if ! command -v make >/dev/null 2>&1 && ! command -v cmake >/dev/null 2>&1; then
        die "Either make or cmake is required to build prismquanta_installer."
    fi
}

clone_or_update_repo() {
    repo_name="$1"
    repo_ref="${2:-}"
    target_dir="${WORKSPACE_DIR}/${repo_name}"
    repo_url="${ORG_URL}/${repo_name}.git"

    if [ -d "${target_dir}/.git" ]; then
        if [ "$UPDATE_EXISTING" -eq 1 ]; then
            info "Updating ${repo_name}..."
            git -C "$target_dir" pull --ff-only || warn "Could not fast-forward ${repo_name}; keeping local state."
        else
            ok "${repo_name} already present at ${target_dir}"
        fi
        return 0
    fi

    info "Cloning ${repo_name} -> ${target_dir}..."
    if [ -n "$repo_ref" ]; then
        git clone --depth 1 --branch "$repo_ref" "$repo_url" "$target_dir" || \
            git clone --depth 1 "$repo_url" "$target_dir"
    else
        git clone --depth 1 "$repo_url" "$target_dir"
    fi
    ok "Cloned ${repo_name}"
}

resolve_repo_list() {
    if [ -n "$SELECTED_PROJECTS" ]; then
        printf '%s' "$SELECTED_PROJECTS" | tr ',' ' '
        return
    fi
    if [ "$INCLUDE_WIN_REPOS" -eq 1 ]; then
        printf '%s %s' "$LINUX_QUANTA_REPOS" "$WINDOWS_ONLY_REPOS"
    else
        printf '%s' "$LINUX_QUANTA_REPOS"
    fi
}

build_installer_binary() {
    prism_dir="${WORKSPACE_DIR}/prismquanta"
    inst_dir="${prism_dir}/installer"
    [ -d "$inst_dir" ] || die "Missing installer directory at ${inst_dir}"

    info "Building prismquanta_installer..."
    if command -v cmake >/dev/null 2>&1; then
        cmake -S "$inst_dir" -B "${inst_dir}/build" -DCMAKE_BUILD_TYPE=Release
        cmake --build "${inst_dir}/build" --target prismquanta_installer
    else
        make -C "$inst_dir" all
    fi

    BUILT_INSTALLER="${inst_dir}/build/prismquanta_installer"
    [ -x "$BUILT_INSTALLER" ] || die "Failed to locate built binary at ${BUILT_INSTALLER}"

    if [ "$DRY_RUN" -eq 0 ]; then
        mkdir -p "$BIN_DIR"
        cp "$BUILT_INSTALLER" "${BIN_DIR}/prismquanta_installer"
        chmod 755 "${BIN_DIR}/prismquanta_installer"
        ok "Installed prismquanta_installer -> ${BIN_DIR}/prismquanta_installer"
    fi
}

run_installer() {
    prism_dir="${WORKSPACE_DIR}/prismquanta"
    inst_bin="${prism_dir}/installer/build/prismquanta_installer"

    set -- --workspace-root "$WORKSPACE_DIR" --quanta-home "$QUANTA_HOME" --bin-dir "$BIN_DIR"
    if [ "$ADD_TO_PATH" -eq 0 ]; then
        set -- "$@" --no-path
    fi
    if [ -n "$JOBS" ]; then
        set -- "$@" --jobs "$JOBS"
    fi
    if [ "$DRY_RUN" -eq 1 ]; then
        set -- "$@" --dry-run
    fi
    if [ -n "$ENABLE_DEPS" ]; then
        OLD_IFS="$IFS"
        IFS=','
        for dep in $ENABLE_DEPS; do
            [ -n "$dep" ] && set -- "$@" --enable-dep "$dep"
        done
        IFS="$OLD_IFS"
    fi

    if [ "$INSTALL_MODE" = "all-linux" ]; then
        all_csv=$(printf '%s\n' $LINUX_QUANTA_REPOS | paste -sd ',' -)
        set -- "$@" --projects "$all_csv"
        "$inst_bin" "$@"
        return
    fi

    if [ -n "$SELECTED_PROJECTS" ] && [ "$NON_INTERACTIVE" -eq 1 ]; then
        set -- "$@" --projects "$SELECTED_PROJECTS"
        "$inst_bin" "$@"
        return
    fi

    if [ "$INSTALL_MODE" = "install-core" ] || [ "$NON_INTERACTIVE" -eq 1 ]; then
        set -- "$@" --install-core
        "$inst_bin" "$@"
        return
    fi

    # Interactive TUI mode: reattach /dev/tty when piped through `curl ... | sh`
    if [ -t 0 ] && [ -t 1 ]; then
        "$inst_bin" "$@"
    elif [ -r /dev/tty ] && [ -w /dev/tty ]; then
        "$inst_bin" "$@" </dev/tty >/dev/tty
    else
        warn "No interactive TTY available; running --install-core automatically."
        "$inst_bin" "$@" --install-core
    fi
}

main() {
    init_colors
    parse_args "$@"
    detect_workspace
    check_prereqs

    info "Workspace root: ${WORKSPACE_DIR}"
    info "Install bin dir: ${BIN_DIR}"
    mkdir -p "$WORKSPACE_DIR"

    clone_or_update_repo "prismquanta" "$PRISM_REF"

    if [ "$CLONE_REPOS" -eq 1 ]; then
        repo_list=$(resolve_repo_list)
        for repo in $repo_list; do
            clone_or_update_repo "$repo"
        done
    fi

    if [ "$CLONE_ONLY" -eq 1 ]; then
        ok "All requested repositories cloned into ${WORKSPACE_DIR}."
        exit 0
    fi

    build_installer_binary
    run_installer
}

main "$@"
