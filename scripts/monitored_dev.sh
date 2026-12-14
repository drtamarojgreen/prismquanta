#!/usr/bin/env bash
# ==============================================================================
# PrismQuanta Monitored Development Environment (Linux / Docker)
#
# Wires the Quanta ecosystem around a target project:
#   - quanta_tissu (TissDB):  Knowledge base & improvement progress database
#   - quanta_retina:          Live web dashboard displaying project state & tasks
#   - quanta_lista:           Task queue management synced to TissDB
#   - quanta_glia:            Governance & structural analysis commands
#   - quanta_alarma:          Static artifact risk auditing
#   - quanta_pulsa:           Development cycle telemetry & latency/coherence alerts
#
# Usage:
#   scripts/monitored_dev.sh init [--project DIR] [--auto-build]
#   scripts/monitored_dev.sh start | stop | status
#   scripts/monitored_dev.sh snapshot [--note "Improved rule engine"] [--lesson "..."]
#   scripts/monitored_dev.sh task add "Implement feature X" [--priority high]
#   scripts/monitored_dev.sh task list
#   scripts/monitored_dev.sh task complete <task-id> [--summary "..."]
#   scripts/monitored_dev.sh kb add --title "..." --summary "..." [--lesson "..."]
#   scripts/monitored_dev.sh kb history
#   scripts/monitored_dev.sh glia <command...>
#   scripts/monitored_dev.sh watch [--interval 30]
# ==============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PRISM_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
WORKSPACE_ROOT="${PRISM_QUANTA_WORKSPACE:-$(cd "${PRISM_ROOT}/.." && pwd)}"
QUANTA_HOME="${QUANTA_HOME:-$HOME/.quanta}"
BIN_DIR="${QUANTA_BIN_DIR:-${QUANTA_HOME}/bin}"
GLIA_HOME="${GLIA_HOME:-$HOME/.glia}"

PROJECT_DIR="${PRISM_ROOT}"
TISSDB_PORT="${TISSDB_PORT:-9876}"
RETINA_PORT="${RETINA_PORT:-4173}"
TISSDB_DB="${TISSDB_DB:-knowledge_base}"
TISSDB_TOKEN="${TISSDB_TOKEN:-static_test_token}"
AUTO_BUILD=0

ENGINE="${SCRIPT_DIR}/monitored_dev_engine.py"
RETINA_BRIDGE="${SCRIPT_DIR}/retina_tissdb_bridge.py"

usage() {
    cat <<EOF
PrismQuanta Monitored Development Controller

Usage:
  scripts/monitored_dev.sh <command> [options]

Commands:
  init       Prepare directories, optionally build missing tools, start TissDB & Retina, seed KB, take baseline snapshot
  start      Start TissDB and Retina dashboard in the background
  stop       Stop background TissDB and Retina dashboard
  status     Show live status of TissDB, Retina dashboard, installed tools, and latest progress
  snapshot   Run glia + alarma + pulsa + lista check, store in TissDB, refresh Retina dashboard JSON
  task       Manage tasks: task add "<desc>" [--priority high|medium|low] | task list | task complete <id> [--summary "..."]
  kb         Record or inspect knowledge base: kb add --title "..." --summary "..." [--lesson "..."] | kb history
  glia       Run any glia command against the monitored project (e.g. monitored_dev.sh glia score)
  watch      Periodically record snapshots whenever git HEAD changes (--interval N, default 30s)

Global options (before or after command):
  --project DIR      Target project repository (default: ${PRISM_ROOT})
  --workspace DIR    Workspace containing quanta_* repositories (default: ${WORKSPACE_ROOT})
  --tissdb-port N    TissDB port (default: ${TISSDB_PORT})
  --retina-port N    Retina dashboard port (default: ${RETINA_PORT})
  --auto-build       Build missing ecosystem binaries via prismquanta_installer during init
  -h, --help         Show this help
EOF
}

if [ $# -lt 1 ]; then
    usage
    exit 0
fi

CMD="$1"
shift

# Extract common flags while keeping subcommand args intact
PASS_ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
        --project) PROJECT_DIR="$(cd "$2" && pwd)"; shift 2 ;;
        --workspace) WORKSPACE_ROOT="$(cd "$2" && pwd)"; shift 2 ;;
        --tissdb-port) TISSDB_PORT="$2"; shift 2 ;;
        --retina-port) RETINA_PORT="$2"; shift 2 ;;
        --auto-build) AUTO_BUILD=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) PASS_ARGS+=("$1"); shift ;;
    esac
done

PROJECT_NAME="$(basename "${PROJECT_DIR}")"
DEV_HOME="${QUANTA_HOME}/monitored/${PROJECT_NAME}"
TISSDB_URL="http://127.0.0.1:${TISSDB_PORT}"
RETINA_URL="http://localhost:${RETINA_PORT}"
RETINA_LOOPBACK_URL="http://127.0.0.1:${RETINA_PORT}"

export PATH="${BIN_DIR}:${PATH}"
export GLIA_HOME

common_engine_args() {
    printf '%s\n' \
        --project-dir "${PROJECT_DIR}" \
        --project-name "${PROJECT_NAME}" \
        --dev-home "${DEV_HOME}" \
        --workspace-root "${WORKSPACE_ROOT}" \
        --quanta-home "${QUANTA_HOME}" \
        --bin-dir "${BIN_DIR}" \
        --glia-home "${GLIA_HOME}" \
        --tissdb-url "${TISSDB_URL}" \
        --tissdb-db "${TISSDB_DB}" \
        --tissdb-token "${TISSDB_TOKEN}" \
        --retina-url "${RETINA_URL}"
}

ensure_dirs() {
    mkdir -p "${DEV_HOME}"/{tissdb_data,queue/pending,queue/in_progress,queue/completed,queue/failed,pulsa,reports,retina,logs,run}
}

write_dev_env() {
    cat > "${DEV_HOME}/dev.env" <<EOF
# Source this file for monitored development: source "${DEV_HOME}/dev.env"
export PRISM_QUANTA_PROJECT="${PROJECT_DIR}"
export PRISM_QUANTA_PROJECT_NAME="${PROJECT_NAME}"
export PRISM_QUANTA_WORKSPACE="${WORKSPACE_ROOT}"
export QUANTA_HOME="${QUANTA_HOME}"
export GLIA_HOME="${GLIA_HOME}"
export TISSDB_URL="${TISSDB_URL}"
export TISSDB_DB="${TISSDB_DB}"
export TISSDB_TOKEN="${TISSDB_TOKEN}"
export RETINA_URL="${RETINA_URL}"
export LISTA_QUEUE_DIR="${DEV_HOME}/queue"
case ":\$PATH:" in
    *:"${BIN_DIR}":*) ;;
    *) export PATH="${BIN_DIR}:\$PATH" ;;
esac
EOF
}

maybe_build_tools() {
    local missing=()
    for pair in "tissdb:quanta_tissu" "glia:quanta_glia" "quanta_alarma_audit:quanta_alarma" "QuantaPulsa:quanta_pulsa" "quantalista:quanta_lista" "QuantaGraph:quanta_retina"; do
        local bin="${pair%%:*}"
        local proj="${pair#*:}"
        if ! command -v "$bin" >/dev/null 2>&1; then
            missing+=("$proj")
        fi
    done

    if [ ${#missing[@]} -eq 0 ]; then
        echo "[ok] All monitored-development binaries are available in PATH."
        return 0
    fi

    local csv
    csv="$(IFS=','; echo "${missing[*]}")"
    if [ "$AUTO_BUILD" -eq 1 ]; then
        local inst="${BIN_DIR}/prismquanta_installer"
        if [ ! -x "$inst" ] && [ -x "${PRISM_ROOT}/installer/build/prismquanta_installer" ]; then
            inst="${PRISM_ROOT}/installer/build/prismquanta_installer"
        fi
        if [ -x "$inst" ]; then
            echo "[info] Building missing monitored-development projects: ${csv}"
            "$inst" --workspace-root "${WORKSPACE_ROOT}" --quanta-home "${QUANTA_HOME}" --bin-dir "${BIN_DIR}" --projects "${csv}"
        else
            echo "[warn] prismquanta_installer not found; run 'sh install.sh --projects ${csv}' to install missing tools."
        fi
    else
        echo "[info] Missing optional/core binaries from: ${csv} (pass --auto-build or run prismquanta_installer)."
    fi
}

start_tissdb() {
    if curl -fsS "${TISSDB_URL}/_health" >/dev/null 2>&1; then
        echo "[ok] TissDB already running at ${TISSDB_URL}"
        return 0
    fi
    local tissdb_bin
    tissdb_bin="$(command -v tissdb || true)"
    if [ -z "$tissdb_bin" ]; then
        echo "[warn] tissdb binary not found in ${BIN_DIR} or PATH; snapshots will be stored locally until tissdb is installed."
        return 0
    fi
    echo "[info] Starting TissDB on ${TISSDB_URL}..."
    nohup "$tissdb_bin" --port "${TISSDB_PORT}" --bind 127.0.0.1 --data-dir "${DEV_HOME}/tissdb_data" \
        >"${DEV_HOME}/logs/tissdb.log" 2>&1 &
    echo $! > "${DEV_HOME}/run/tissdb.pid"

    for _ in $(seq 1 30); do
        if curl -fsS "${TISSDB_URL}/_health" >/dev/null 2>&1; then
            echo "[ok] TissDB ready at ${TISSDB_URL}"
            return 0
        fi
        sleep 0.2
    done
    echo "[warn] TissDB did not answer /_health yet; check ${DEV_HOME}/logs/tissdb.log"
}

start_retina() {
    if curl -fsS "${RETINA_LOOPBACK_URL}/_health" >/dev/null 2>&1; then
        echo "[ok] Retina scratchpad already running at ${RETINA_URL} and ${RETINA_LOOPBACK_URL}"
        return 0
    fi
    local frontend_dir="${WORKSPACE_ROOT}/quanta_retina/app/frontend"
    local catalog_yml="${WORKSPACE_ROOT}/quanta_retina/app/backend/db/catalog.yml"
    if [ ! -f "${frontend_dir}/public/index.html" ]; then
        echo "[warn] quanta_retina frontend not found at ${frontend_dir}"
        return 0
    fi
    echo "[info] Starting dual-stack Retina-to-TissDB scratchpad at ${RETINA_URL} and ${RETINA_LOOPBACK_URL}..."
    local extra=()
    if [ -f "$catalog_yml" ]; then
        extra=(--catalog-yml "$catalog_yml")
    fi
    nohup python3 "${RETINA_BRIDGE}" \
        --port "${RETINA_PORT}" \
        --frontend-dir "${frontend_dir}" \
        --dev-home "${DEV_HOME}" \
        --project-name "${PROJECT_NAME}" \
        --tissdb-url "${TISSDB_URL}" \
        --tissdb-db "${TISSDB_DB}" \
        --tissdb-token "${TISSDB_TOKEN}" \
        "${extra[@]}" \
        >"${DEV_HOME}/logs/retina.log" 2>&1 &
    echo $! > "${DEV_HOME}/run/retina.pid"
    for _ in $(seq 1 25); do
        if curl -fsS "${RETINA_LOOPBACK_URL}/_health" >/dev/null 2>&1; then
            echo "[ok] Retina scratchpad listening at ${RETINA_URL} and ${RETINA_LOOPBACK_URL}"
            return 0
        fi
        sleep 0.2
    done
    echo "[warn] Retina scratchpad starting; check ${DEV_HOME}/logs/retina.log"
}

stop_service() {
    local name="$1"
    local pidfile="${DEV_HOME}/run/${name}.pid"
    if [ -f "$pidfile" ]; then
        local pid
        pid="$(cat "$pidfile")"
        if kill -0 "$pid" 2>/dev/null; then
            kill "$pid" 2>/dev/null || true
            echo "[ok] Stopped ${name} (PID ${pid})"
        fi
        rm -f "$pidfile"
    else
        echo "[info] ${name} not tracked by PID file."
    fi
}

run_engine() {
    local subcmd="$1"
    shift
    mapfile -t base_args < <(common_engine_args)
    python3 "${ENGINE}" "${subcmd}" "${base_args[@]}" "$@"
}

case "$CMD" in
    init)
        ensure_dirs
        write_dev_env
        maybe_build_tools
        start_tissdb
        start_retina
        run_engine init-kb || true
        run_engine snapshot --note "Initial monitored development baseline"
        echo ""
        echo "Monitored development ready for '${PROJECT_NAME}'."
        echo "  Load env:        source ${DEV_HOME}/dev.env"
        echo "  Retina UI:       ${RETINA_URL}"
        echo "  Retina Snapshot: ${RETINA_URL}/examples/${PROJECT_NAME}_monitored.json"
        echo "  TissDB KB:       ${TISSDB_URL}/${TISSDB_DB}"
        ;;
    start)
        ensure_dirs
        write_dev_env
        start_tissdb
        start_retina
        ;;
    stop)
        stop_service "retina"
        stop_service "tissdb"
        ;;
    status)
        echo "=== PrismQuanta Monitored Dev Status (${PROJECT_NAME}) ==="
        echo "Project:   ${PROJECT_DIR}"
        echo "Dev Home:  ${DEV_HOME}"
        if curl -fsS "${TISSDB_URL}/_health" >/dev/null 2>&1; then
            echo "TissDB:    RUNNING (${TISSDB_URL})"
        else
            echo "TissDB:    STOPPED (${TISSDB_URL})"
        fi
        if curl -fsS "${RETINA_LOOPBACK_URL}/_health" >/dev/null 2>&1; then
            echo "Retina:    RUNNING (${RETINA_URL} | ${RETINA_LOOPBACK_URL})"
        else
            echo "Retina:    STOPPED (${RETINA_URL})"
        fi
        for tool in tissdb glia quanta_alarma_audit QuantaPulsa quantalista QuantaGraph; do
            if command -v "$tool" >/dev/null 2>&1; then
                echo "Tool ${tool}: $(command -v "$tool")"
            else
                echo "Tool ${tool}: missing"
            fi
        done
        if [ -f "${DEV_HOME}/reports/latest_snapshot.json" ]; then
            echo "--- Latest Snapshot ---"
            cat "${DEV_HOME}/reports/latest_snapshot.json"
        fi
        ;;
    snapshot|record)
        ensure_dirs
        run_engine snapshot "${PASS_ARGS[@]}"
        ;;
    task)
        ensure_dirs
        if [ ${#PASS_ARGS[@]} -lt 1 ]; then
            echo "Usage: scripts/monitored_dev.sh task <add|list|complete> ..." >&2
            exit 2
        fi
        action="${PASS_ARGS[0]}"
        if [ "$action" = "add" ]; then
            desc="${PASS_ARGS[1]:-}"
            [ -n "$desc" ] || { echo "Provide a task description." >&2; exit 2; }
            prio="medium"
            if [ "${PASS_ARGS[2]:-}" = "--priority" ] && [ -n "${PASS_ARGS[3]:-}" ]; then
                prio="${PASS_ARGS[3]}"
            fi
            run_engine task add --description "$desc" --priority "$prio"
        elif [ "$action" = "list" ]; then
            run_engine task list
        elif [ "$action" = "complete" ]; then
            tid="${PASS_ARGS[1]:-}"
            [ -n "$tid" ] || { echo "Provide a task ID." >&2; exit 2; }
            summ=""
            if [ "${PASS_ARGS[2]:-}" = "--summary" ] && [ -n "${PASS_ARGS[3]:-}" ]; then
                summ="${PASS_ARGS[3]}"
            fi
            run_engine task complete --task-id "$tid" --summary "$summ"
            run_engine snapshot --note "Completed ${tid}: ${summ}"
        else
            echo "Unknown task action: $action" >&2
            exit 2
        fi
        ;;
    kb)
        ensure_dirs
        run_engine kb "${PASS_ARGS[@]}"
        ;;
    glia)
        if ! command -v glia >/dev/null 2>&1; then
            echo "[error] glia binary not found on PATH." >&2
            exit 1
        fi
        (cd "${PROJECT_DIR}" && glia "${PASS_ARGS[@]}")
        ;;
    watch)
        ensure_dirs
        interval=30
        if [ "${PASS_ARGS[0]:-}" = "--interval" ] && [ -n "${PASS_ARGS[1]:-}" ]; then
            interval="${PASS_ARGS[1]}"
        fi
        echo "[info] Watching ${PROJECT_DIR} every ${interval}s (Ctrl+C to stop)..."
        last_sig=""
        while true; do
            cur_sig="$(git -C "${PROJECT_DIR}" rev-parse HEAD 2>/dev/null || echo none):$(git -C "${PROJECT_DIR}" status --porcelain 2>/dev/null | wc -l)"
            if [ "$cur_sig" != "$last_sig" ]; then
                run_engine snapshot --note "Auto watch snapshot (${cur_sig})"
                last_sig="$cur_sig"
            fi
            sleep "$interval"
        done
        ;;
    *)
        echo "Unknown command: $CMD" >&2
        usage
        exit 2
        ;;
esac
