#!/usr/bin/env python3
"""
PrismQuanta Monitored Development Engine (Python 3 stdlib only).

Integrates:
  - quanta_tissu (TissDB): stores knowledge base, tasks, snapshots, and improvement deltas
  - quanta_retina: generates live workflow/metrics dashboard JSON for the Retina frontend
  - quanta_lista: manages pending/in_progress/completed/failed task queue synced to TissDB
  - quanta_glia: collects structural governance metrics (restrictions, verify-structure, waste-scan, score)
  - quanta_alarma: runs static artifact risk audits
  - quanta_pulsa: logs development cycle telemetry and runs coherence/latency alert analysis
"""

import argparse
import csv
import datetime
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request


def utc_now_iso() -> str:
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def utc_stamp_id() -> str:
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%d_%H%M%S")


def exe_name(base: str) -> str:
    if os.name == "nt" and not base.lower().endswith(".exe"):
        return base + ".exe"
    return base


def locate_tool(name: str, bin_dir: pathlib.Path) -> str:
    cand = bin_dir / exe_name(name)
    if cand.is_file():
        return str(cand)
    found = shutil.which(name)
    if found:
        return found
    return ""


def run_capture(cmd, cwd=None, env=None, timeout_sec=60):
    t0 = time.monotonic()
    try:
        proc = subprocess.run(
            cmd,
            cwd=cwd,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=timeout_sec,
            check=False,
        )
        return proc.returncode, proc.stdout, round(time.monotonic() - t0, 3)
    except (OSError, subprocess.SubprocessError) as exc:
        return -1, str(exc), round(time.monotonic() - t0, 3)


class TissDbClient:
    def __init__(self, base_url: str, db_name: str, token: str):
        self.base_url = base_url.rstrip("/")
        self.db_name = db_name
        self.token = token

    def _request(self, method: str, path: str, payload=None, auth: bool = True, timeout: float = 5.0):
        url = f"{self.base_url}{path}"
        data = None
        headers = {}
        if auth and self.token:
            headers["Authorization"] = f"Bearer {self.token}"
        if payload is not None:
            data = json.dumps(payload).encode("utf-8")
            headers["Content-Type"] = "application/json"
        req = urllib.request.Request(url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                body = resp.read().decode("utf-8", errors="replace")
                return resp.status, body
        except urllib.error.HTTPError as err:
            body = err.read().decode("utf-8", errors="replace") if err.fp else str(err)
            return err.code, body
        except (urllib.error.URLError, OSError) as exc:
            return 0, str(exc)

    def health(self) -> bool:
        code, _ = self._request("GET", "/_health", auth=False, timeout=2.0)
        return code == 200

    def ensure_schema(self):
        if not self.health():
            return False, "TissDB is unreachable at " + self.base_url
        self._request("PUT", f"/{self.db_name}")
        collections = ["projects", "tasks", "progress_snapshots", "improvements", "guidance"]
        for col in collections:
            self._request("PUT", f"/{self.db_name}/{col}")
        return True, f"Initialized TissDB database '{self.db_name}' with {len(collections)} collections."

    def put_document(self, collection: str, doc_id: str, doc: dict):
        payload = dict(doc)
        payload["id"] = doc_id
        code, body = self._request("PUT", f"/{self.db_name}/{collection}/{doc_id}", payload=payload)
        return code in (200, 201), code, body

    def query_collection(self, collection: str, sql: str):
        code, body = self._request("POST", f"/{self.db_name}/{collection}/_query", payload={"query": sql})
        if code != 200:
            return False, []
        try:
            parsed = json.loads(body)
            if isinstance(parsed, list):
                return True, parsed
            if isinstance(parsed, dict) and isinstance(parsed.get("results"), list):
                return True, parsed["results"]
            return True, [parsed]
        except json.JSONDecodeError:
            return False, []


def collect_git_stats(project_dir: pathlib.Path) -> dict:
    rc_sha, out_sha, _ = run_capture(["git", "rev-parse", "--short", "HEAD"], cwd=str(project_dir))
    rc_br, out_br, _ = run_capture(["git", "rev-parse", "--abbrev-ref", "HEAD"], cwd=str(project_dir))
    rc_cnt, out_cnt, _ = run_capture(["git", "rev-list", "--count", "HEAD"], cwd=str(project_dir))
    rc_msg, out_msg, _ = run_capture(["git", "log", "-1", "--pretty=%s"], cwd=str(project_dir))
    source_exts = {".cpp", ".h", ".hpp", ".c", ".py", ".sh", ".ps1", ".js", ".ts"}
    file_count = 0
    for root, dirs, files in os.walk(project_dir):
        dirs[:] = [d for d in dirs if d not in {".git", "build", "node_modules", "__pycache__"}]
        for fname in files:
            if pathlib.Path(fname).suffix.lower() in source_exts:
                file_count += 1
    commit_count = 0
    if rc_cnt == 0:
        try:
            commit_count = int(out_cnt.strip())
        except ValueError:
            commit_count = 0
    return {
        "commit": out_sha.strip() if rc_sha == 0 else "unknown",
        "branch": out_br.strip() if rc_br == 0 else "unknown",
        "commit_count": commit_count,
        "last_commit_subject": out_msg.strip() if rc_msg == 0 else "",
        "source_files": file_count,
    }


def collect_glia_metrics(project_dir: pathlib.Path, bin_dir: pathlib.Path, glia_home: pathlib.Path) -> dict:
    glia_bin = locate_tool("glia", bin_dir)
    if not glia_bin:
        return {"available": False, "restrictions": -1, "verify_structure": -1, "waste_scan": -1, "health_index": -1.0}

    env = os.environ.copy()
    env["GLIA_HOME"] = str(glia_home)

    rc_r, out_r, dur_r = run_capture([glia_bin, "restrictions"], cwd=str(project_dir), env=env)
    rc_v, out_v, dur_v = run_capture([glia_bin, "verify-structure"], cwd=str(project_dir), env=env)
    rc_w, out_w, dur_w = run_capture([glia_bin, "waste-scan"], cwd=str(project_dir), env=env)
    rc_s, out_s, dur_s = run_capture([glia_bin, "score"], cwd=str(project_dir), env=env)

    def extract_int(text: str, pattern: str, default_val: int) -> int:
        m = re.search(pattern, text)
        return int(m.group(1)) if m else default_val

    def extract_float(text: str, pattern: str, default_val: float) -> float:
        m = re.search(pattern, text)
        return float(m.group(1)) if m else default_val

    restrictions_count = extract_int(out_r, r"total_restrictions_violations\s*=\s*(\d+)", 0 if rc_r == 0 else -1)
    verify_rows = extract_int(out_v, r"Row Count:\s*(\d+)", 0)
    waste_rows = extract_int(out_w, r"Row Count:\s*(\d+)", 0)
    health_idx = extract_float(out_s, r"glia_health_index\s*=\s*([0-9.]+)", 0.0)
    score_val = extract_float(out_s, r"glia_final_score\s*=\s*([0-9.]+)", 0.0)

    return {
        "available": True,
        "restrictions": restrictions_count,
        "verify_structure": verify_rows,
        "waste_scan": waste_rows,
        "total_clean_violations": max(0, restrictions_count) + verify_rows + waste_rows,
        "health_index": health_idx,
        "final_score": score_val,
        "duration_sec": round(dur_r + dur_v + dur_w + dur_s, 3),
    }


def collect_alarma_metrics(project_dir: pathlib.Path, bin_dir: pathlib.Path, quanta_home: pathlib.Path, workspace_root: pathlib.Path) -> dict:
    audit_bin = locate_tool("quanta_alarma_audit", bin_dir)
    if not audit_bin:
        return {"available": False, "exit_code": -1, "findings": 0, "mean_risk": 0.0}

    rules_candidates = [
        quanta_home / "share" / "quanta_alarma" / "data",
        workspace_root / "quanta_alarma" / "data",
    ]
    rules_dir = next((p for p in rules_candidates if p.is_dir()), None)
    cmd = [audit_bin, "check", str(project_dir), "--format", "json"]
    if rules_dir is not None:
        cmd.extend(["--rules-dir", str(rules_dir)])

    rc, out, dur = run_capture(cmd, cwd=str(project_dir))
    findings = 0
    mean_risk = 0.0
    try:
        parsed = json.loads(out)
        if isinstance(parsed, dict):
            findings = int(parsed.get("total_violations", parsed.get("violation_count", 0)))
            mean_risk = float(parsed.get("mean_risk", parsed.get("risk_score", 0.0)))
    except (json.JSONDecodeError, ValueError, TypeError):
        m = re.search(r'"total_violations"\s*:\s*(\d+)', out)
        if m:
            findings = int(m.group(1))

    return {
        "available": True,
        "exit_code": rc,
        "findings": findings,
        "mean_risk": mean_risk,
        "duration_sec": dur,
    }


def collect_pulsa_metrics(dev_home: pathlib.Path, bin_dir: pathlib.Path, cycle_latency: float, tokens_est: int, summary_note: str) -> dict:
    pulsa_dir = dev_home / "pulsa"
    pulsa_dir.mkdir(parents=True, exist_ok=True)
    log_csv = pulsa_dir / "logs.csv"
    write_header = not log_csv.is_file() or log_csv.stat().st_size == 0

    clean_note = summary_note.replace('"', "'").replace("\n", " ")[:120]
    with log_csv.open("a", encoding="utf-8", newline="") as handle:
        writer = csv.writer(handle)
        if write_header:
            writer.writerow(["timestamp", "responseId", "latency", "tokensUsed", "response"])
        writer.writerow([utc_now_iso(), f"cycle-{utc_stamp_id()}", f"{cycle_latency:.3f}", str(tokens_est), clean_note])

    pulsa_bin = locate_tool("QuantaPulsa", bin_dir)
    if not pulsa_bin:
        return {"available": False, "average_latency": cycle_latency, "total_tokens": tokens_est, "coherence_score": 0.95, "alerts": "QuantaPulsa binary not installed"}

    rc, out, _ = run_capture([pulsa_bin], cwd=str(pulsa_dir))
    avg_lat = cycle_latency
    total_tok = tokens_est
    coherence = 0.95
    m_lat = re.search(r"Average Latency:\s*([0-9.]+)s", out)
    if m_lat:
        avg_lat = float(m_lat.group(1))
    m_tok = re.search(r"Total Tokens Used:\s*(\d+)", out)
    if m_tok:
        total_tok = int(m_tok.group(1))
    m_coh = re.search(r"Coherence Score:\s*([0-9.]+)", out)
    if m_coh:
        coherence = float(m_coh.group(1))
    has_alert = "ALERT:" in out

    return {
        "available": True,
        "exit_code": rc,
        "average_latency": avg_lat,
        "total_tokens": total_tok,
        "coherence_score": coherence,
        "alert_triggered": has_alert,
    }


def collect_lista_queue(dev_home: pathlib.Path) -> dict:
    queue_root = dev_home / "queue"
    buckets = ["pending", "in_progress", "completed", "failed"]
    counts = {}
    items = []
    for bucket in buckets:
        bdir = queue_root / bucket
        bdir.mkdir(parents=True, exist_ok=True)
        files = sorted(bdir.glob("*.json"))
        counts[bucket] = len(files)
        for fpath in files:
            try:
                data = json.loads(fpath.read_text(encoding="utf-8"))
                data["bucket"] = bucket
                items.append(data)
            except (OSError, json.JSONDecodeError):
                continue
    return {"counts": counts, "tasks": items}


def load_history(dev_home: pathlib.Path) -> list:
    hist_path = dev_home / "reports" / "history.jsonl"
    if not hist_path.is_file():
        return []
    entries = []
    for line in hist_path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            entries.append(json.loads(line))
        except json.JSONDecodeError:
            continue
    return entries


def build_retina_dashboard_json(project_name: str, project_dir: pathlib.Path, snapshot: dict, queue_info: dict, history: list, tissdb_url: str, retina_url: str) -> dict:
    today = datetime.date.today().isoformat()
    end_date = (datetime.date.today() + datetime.timedelta(days=30)).isoformat()

    glia = snapshot.get("glia", {})
    alarma = snapshot.get("alarma", {})
    pulsa = snapshot.get("pulsa", {})
    git_info = snapshot.get("git", {})
    q_counts = queue_info.get("counts", {})
    delta = snapshot.get("delta", {})

    glia_viol = glia.get("total_clean_violations", -1)
    nodes = [
        {
            "id": "title",
            "type": "text_box",
            "title": f"{project_name} Monitored Development | commit {git_info.get('commit', '?')} | {len(history)} snapshot(s) in TissDB",
            "left": "40px",
            "top": "10px",
        },
        {
            "id": "tissdb_kb",
            "type": "quanta_tissu",
            "title": f"TissDB Knowledge Base ({tissdb_url}) - {len(history)} snapshots recorded",
            "left": "40px",
            "top": "80px",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
        },
        {
            "id": "quanta_lista",
            "type": "quanta_lista",
            "title": f"QuantaLista Tasks: {q_counts.get('pending', 0)} pending, {q_counts.get('completed', 0)} completed",
            "left": "320px",
            "top": "80px",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
        },
        {
            "id": "quanta_glia",
            "type": "quanta_glia",
            "title": f"QuantaGlia Governance: {glia_viol if glia_viol >= 0 else 'N/A'} violations (delta {delta.get('glia_violations_delta', 0):+d})",
            "left": "600px",
            "top": "80px",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
        },
        {
            "id": "quanta_alarma",
            "type": "quanta_alarma",
            "title": f"QuantaAlarma Audit: {alarma.get('findings', 0)} findings, risk={alarma.get('mean_risk', 0.0):.1f}",
            "left": "40px",
            "top": "240px",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
        },
        {
            "id": "quanta_pulsa",
            "type": "quanta_pulsa",
            "title": f"QuantaPulsa Telemetry: avg={pulsa.get('average_latency', 0.0):.2f}s, coherence={pulsa.get('coherence_score', 0.0):.2f}",
            "left": "320px",
            "top": "240px",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
        },
        {
            "id": "quanta_retina",
            "type": "quanta_retina",
            "title": f"QuantaRetina Scratchpad ({retina_url})",
            "left": "600px",
            "top": "240px",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
        },
    ]

    connections = [
        {"from": "quanta_lista", "to": "quanta_glia", "type": "data_flow", "dependency": "CONCURRENT"},
        {"from": "quanta_glia", "to": "quanta_alarma", "type": "review", "dependency": "CONCURRENT"},
        {"from": "quanta_alarma", "to": "quanta_pulsa", "type": "orange_flow", "dependency": "CONCURRENT"},
        {"from": "quanta_pulsa", "to": "tissdb_kb", "type": "blue_flow", "dependency": "CONCURRENT"},
        {"from": "quanta_lista", "to": "tissdb_kb", "type": "data_flow", "dependency": "CONCURRENT"},
        {"from": "quanta_retina", "to": "tissdb_kb", "type": "purple_dashed", "dependency": "CONCURRENT"},
    ]

    # Add up to 8 recent tasks as visible Retina nodes
    y_pos = 400
    for idx, task in enumerate(queue_info.get("tasks", [])[:8]):
        col = idx % 3
        row = idx // 3
        tid = task.get("task_id", f"task_{idx}")
        nodes.append({
            "id": tid,
            "type": "text_box",
            "title": f"[{task.get('bucket', 'pending').upper()}] {tid}: {task.get('description', '')[:60]}",
            "left": f"{40 + col * 280}px",
            "top": f"{y_pos + row * 110}px",
        })
        connections.append({"from": "quanta_lista", "to": tid, "type": "green_flow", "dependency": "CONCURRENT"})

    return {
        "project": {
            "name": f"{project_name} - Monitored Development",
            "currency": "USD",
            "plannedStartOn": today,
            "plannedEndOn": end_date,
            "description": f"Live monitored development state for {project_dir} (Retina {retina_url}, TissDB {tissdb_url}).",
        },
        "nodes": nodes,
        "connections": connections,
        "latest_snapshot": snapshot,
        "history_count": len(history),
    }


def write_retina_exports(dev_home: pathlib.Path, workspace_root: pathlib.Path, project_name: str, payload: dict) -> list:
    written = []
    safe_name = re.sub(r"[^A-Za-z0-9_.-]+", "_", project_name)
    local_dir = dev_home / "retina"
    local_dir.mkdir(parents=True, exist_ok=True)
    local_file = local_dir / f"{safe_name}_monitored.json"
    local_file.write_text(json.dumps(payload, indent=2), encoding="utf-8")
    written.append(str(local_file))

    retina_public_examples = workspace_root / "quanta_retina" / "app" / "frontend" / "public" / "examples"
    if retina_public_examples.is_dir():
        mirrored = retina_public_examples / f"{safe_name}_monitored.json"
        mirrored.write_text(json.dumps(payload, indent=2), encoding="utf-8")
        written.append(str(mirrored))
    return written


def cmd_init_kb(args):
    client = TissDbClient(args.tissdb_url, args.tissdb_db, args.tissdb_token)
    ok, msg = client.ensure_schema()
    print(msg)
    if not ok:
        return 1

    project_dir = pathlib.Path(args.project_dir).resolve()
    project_name = args.project_name or project_dir.name
    project_doc = {
        "name": project_name,
        "path": str(project_dir),
        "initialized_at": utc_now_iso(),
        "retina_url": args.retina_url,
        "tissdb_url": args.tissdb_url,
    }
    saved, code, body = client.put_document("projects", project_name, project_doc)
    if saved:
        print(f"Registered project '{project_name}' in TissDB ({args.tissdb_db}/projects).")
        return 0
    print(f"Warning: could not register project in TissDB (HTTP {code}): {body}", file=sys.stderr)
    return 1


def cmd_snapshot(args):
    t0 = time.monotonic()
    project_dir = pathlib.Path(args.project_dir).resolve()
    project_name = args.project_name or project_dir.name
    dev_home = pathlib.Path(args.dev_home).resolve()
    bin_dir = pathlib.Path(args.bin_dir).resolve()
    quanta_home = pathlib.Path(args.quanta_home).resolve()
    glia_home = pathlib.Path(args.glia_home).resolve()
    workspace_root = pathlib.Path(args.workspace_root).resolve()

    reports_dir = dev_home / "reports"
    reports_dir.mkdir(parents=True, exist_ok=True)
    history = load_history(dev_home)
    prev = history[-1] if history else None

    git_stats = collect_git_stats(project_dir)
    glia_stats = collect_glia_metrics(project_dir, bin_dir, glia_home)
    alarma_stats = collect_alarma_metrics(project_dir, bin_dir, quanta_home, workspace_root)
    queue_info = collect_lista_queue(dev_home)

    elapsed = round(time.monotonic() - t0, 3)
    note = args.note or f"snapshot {git_stats['commit']} ({git_stats['branch']})"
    pulsa_stats = collect_pulsa_metrics(dev_home, bin_dir, elapsed, max(50, git_stats["source_files"] * 10), note)

    delta = {
        "commits_delta": 0,
        "glia_violations_delta": 0,
        "alarma_findings_delta": 0,
        "completed_tasks_delta": 0,
    }
    if prev:
        delta["commits_delta"] = git_stats["commit_count"] - prev.get("git", {}).get("commit_count", 0)
        if glia_stats.get("available") and prev.get("glia", {}).get("available"):
            delta["glia_violations_delta"] = glia_stats["total_clean_violations"] - prev["glia"].get("total_clean_violations", 0)
        if alarma_stats.get("available") and prev.get("alarma", {}).get("available"):
            delta["alarma_findings_delta"] = alarma_stats["findings"] - prev["alarma"].get("findings", 0)
        delta["completed_tasks_delta"] = queue_info["counts"].get("completed", 0) - prev.get("lista", {}).get("completed", 0)

    snap_id = f"snap_{utc_stamp_id()}"
    snapshot = {
        "id": snap_id,
        "timestamp": utc_now_iso(),
        "project": project_name,
        "note": note,
        "git": git_stats,
        "glia": glia_stats,
        "alarma": alarma_stats,
        "pulsa": pulsa_stats,
        "lista": queue_info["counts"],
        "delta": delta,
    }

    history.append(snapshot)
    (reports_dir / "latest_snapshot.json").write_text(json.dumps(snapshot, indent=2), encoding="utf-8")
    with (reports_dir / "history.jsonl").open("a", encoding="utf-8") as hf:
        hf.write(json.dumps(snapshot) + "\n")

    # Persist to TissDB knowledge base
    client = TissDbClient(args.tissdb_url, args.tissdb_db, args.tissdb_token)
    tissdb_saved = False
    if client.health():
        client.ensure_schema()
        tissdb_saved, _, _ = client.put_document("progress_snapshots", snap_id, snapshot)
        if args.lesson:
            imp_id = f"imp_{utc_stamp_id()}"
            client.put_document("improvements", imp_id, {
                "timestamp": utc_now_iso(),
                "project": project_name,
                "title": note,
                "lesson": args.lesson,
                "commit": git_stats["commit"],
                "delta": delta,
            })

    # Export updated Retina dashboard JSON
    retina_doc = build_retina_dashboard_json(
        project_name, project_dir, snapshot, queue_info, history, args.tissdb_url, args.retina_url
    )
    exported = write_retina_exports(dev_home, workspace_root, project_name, retina_doc)

    print(f"Snapshot {snap_id} recorded for '{project_name}' (commit {git_stats['commit']}):")
    print(f"  Glia violations:  {glia_stats.get('total_clean_violations', 'N/A')} (delta {delta['glia_violations_delta']:+d})")
    print(f"  Alarma findings:  {alarma_stats.get('findings', 'N/A')} (risk={alarma_stats.get('mean_risk', 0.0):.1f})")
    print(f"  Pulsa telemetry:  avg_latency={pulsa_stats.get('average_latency', 0.0):.3f}s, coherence={pulsa_stats.get('coherence_score', 0.0):.2f}")
    print(f"  Lista queue:      pending={queue_info['counts']['pending']} in_progress={queue_info['counts']['in_progress']} completed={queue_info['counts']['completed']}")
    print(f"  TissDB stored:    {'YES' if tissdb_saved else 'LOCAL ONLY (TissDB offline)'}")
    for path_str in exported:
        print(f"  Retina JSON:      {path_str}")
    return 0


def cmd_task(args):
    dev_home = pathlib.Path(args.dev_home).resolve()
    project_name = args.project_name
    client = TissDbClient(args.tissdb_url, args.tissdb_db, args.tissdb_token)

    for b in ("pending", "in_progress", "completed", "failed"):
        (dev_home / "queue" / b).mkdir(parents=True, exist_ok=True)

    if args.action == "add":
        task_id = f"task-{utc_stamp_id()}"
        doc = {
            "task_id": task_id,
            "project": project_name,
            "description": args.description,
            "priority": args.priority,
            "status": "pending",
            "created_at": utc_now_iso(),
        }
        (dev_home / "queue" / "pending" / f"{task_id}.json").write_text(json.dumps(doc, indent=2), encoding="utf-8")
        if client.health():
            client.ensure_schema()
            client.put_document("tasks", task_id, doc)
        print(f"Added task {task_id} [{args.priority}]: {args.description}")
        return 0

    if args.action == "list":
        q = collect_lista_queue(dev_home)
        if not q["tasks"]:
            print("No tasks in queue.")
            return 0
        for t in q["tasks"]:
            print(f"  [{t.get('bucket', '?'):11s}] [{t.get('priority', 'medium'):6s}] {t.get('task_id')}: {t.get('description')}")
        return 0

    if args.action == "complete":
        src = None
        for b in ("pending", "in_progress"):
            cand = dev_home / "queue" / b / f"{args.task_id}.json"
            if cand.is_file():
                src = cand
                break
        if src is None:
            print(f"Task '{args.task_id}' not found in pending/in_progress.", file=sys.stderr)
            return 1
        doc = json.loads(src.read_text(encoding="utf-8"))
        doc["status"] = "completed"
        doc["completed_at"] = utc_now_iso()
        if args.summary:
            doc["summary"] = args.summary
        dst = dev_home / "queue" / "completed" / src.name
        dst.write_text(json.dumps(doc, indent=2), encoding="utf-8")
        src.unlink()
        if client.health():
            client.ensure_schema()
            client.put_document("tasks", args.task_id, doc)
        print(f"Completed task {args.task_id}.")
        return 0

    return 1


def cmd_kb(args):
    dev_home = pathlib.Path(args.dev_home).resolve()
    client = TissDbClient(args.tissdb_url, args.tissdb_db, args.tissdb_token)
    kb_log = dev_home / "reports" / "improvements.jsonl"
    kb_log.parent.mkdir(parents=True, exist_ok=True)

    if args.action == "add":
        imp_id = f"kb_{utc_stamp_id()}"
        doc = {
            "id": imp_id,
            "timestamp": utc_now_iso(),
            "project": args.project_name,
            "kind": args.kind,
            "title": args.title,
            "summary": args.summary,
            "lesson": args.lesson or "",
        }
        with kb_log.open("a", encoding="utf-8") as handle:
            handle.write(json.dumps(doc) + "\n")
        stored = False
        if client.health():
            client.ensure_schema()
            col = "guidance" if args.kind == "guidance" else "improvements"
            stored, _, _ = client.put_document(col, imp_id, doc)
        print(f"Recorded KB entry {imp_id} ({args.kind}): {args.title} [TissDB: {'YES' if stored else 'LOCAL ONLY'}]")
        return 0

    if args.action == "history":
        history = load_history(dev_home)
        print(f"=== Progress Snapshots ({len(history)}) ===")
        for h in history[-15:]:
            g = h.get("glia", {})
            d = h.get("delta", {})
            print(
                f"  {h.get('timestamp')} | {h.get('git', {}).get('commit', '?')} | "
                f"glia={g.get('total_clean_violations', 'N/A')} ({d.get('glia_violations_delta', 0):+d}) | "
                f"alarma={h.get('alarma', {}).get('findings', 'N/A')} | "
                f"tasks_done={h.get('lista', {}).get('completed', 0)} | {h.get('note', '')}"
            )
        if kb_log.is_file():
            entries = [json.loads(l) for l in kb_log.read_text(encoding="utf-8").splitlines() if l.strip()]
            print(f"\n=== Knowledge Base Improvements ({len(entries)}) ===")
            for e in entries[-15:]:
                print(f"  {e.get('timestamp')} [{e.get('kind')}] {e.get('title')}: {e.get('summary')}")
        return 0

    return 1


def main():
    parser = argparse.ArgumentParser(description="PrismQuanta Monitored Development Engine")
    sub = parser.add_subparsers(dest="cmd", required=True)

    def add_common(p):
        p.add_argument("--project-dir", required=True)
        p.add_argument("--project-name", default="")
        p.add_argument("--dev-home", required=True)
        p.add_argument("--workspace-root", required=True)
        p.add_argument("--quanta-home", required=True)
        p.add_argument("--bin-dir", required=True)
        p.add_argument("--glia-home", required=True)
        p.add_argument("--tissdb-url", default="http://127.0.0.1:9876")
        p.add_argument("--tissdb-db", default="knowledge_base")
        p.add_argument("--tissdb-token", default="static_test_token")
        p.add_argument("--retina-url", default="http://127.0.0.1:4173")

    p_init = sub.add_parser("init-kb")
    add_common(p_init)

    p_snap = sub.add_parser("snapshot")
    add_common(p_snap)
    p_snap.add_argument("--note", default="")
    p_snap.add_argument("--lesson", default="")

    p_task = sub.add_parser("task")
    add_common(p_task)
    p_task.add_argument("action", choices=["add", "list", "complete"])
    p_task.add_argument("--description", default="")
    p_task.add_argument("--priority", default="medium", choices=["high", "medium", "low"])
    p_task.add_argument("--task-id", default="")
    p_task.add_argument("--summary", default="")

    p_kb = sub.add_parser("kb")
    add_common(p_kb)
    p_kb.add_argument("action", choices=["add", "history"])
    p_kb.add_argument("--kind", default="improvement", choices=["improvement", "guidance", "decision"])
    p_kb.add_argument("--title", default="")
    p_kb.add_argument("--summary", default="")
    p_kb.add_argument("--lesson", default="")

    args = parser.parse_args()
    if args.cmd == "init-kb":
        return cmd_init_kb(args)
    if args.cmd == "snapshot":
        return cmd_snapshot(args)
    if args.cmd == "task":
        return cmd_task(args)
    if args.cmd == "kb":
        return cmd_kb(args)
    return 1


if __name__ == "__main__":
    sys.exit(main())
