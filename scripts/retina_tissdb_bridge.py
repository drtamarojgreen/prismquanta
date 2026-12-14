#!/usr/bin/env python3
"""
Local Retina-to-TissDB Scratchpad Server (Dual-Stack IPv4 + IPv6).

Serves the Quanta Retina frontend on both 127.0.0.1 and ::1 (localhost)
with automatic local session authentication and a full GraphQL + chat API
persisted directly into TissDB's knowledge_base.
"""

import argparse
import datetime
import json
import os
import pathlib
import re
import socket
import sys
import threading
import urllib.error
import urllib.parse
import urllib.request
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CONTENT_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".svg": "image/svg+xml",
    ".json": "application/json; charset=utf-8",
    ".png": "image/png",
    ".ico": "image/x-icon",
}

TAG_COLORS = ["blue", "green", "purple", "orange", "red", "teal", "amber", "pink"]

DEFAULT_CATALOG = [
    ("quanta_tissu", "Quanta Tissu", "Quanta", "AGENTIC", "PER_USE", "TissDB NoSQL knowledge base and TissLang orchestration."),
    ("quanta_lista", "Quanta Lista", "Quanta", "AGENTIC", "PER_USE", "Task scheduling, prioritization, and multi-agent coordination."),
    ("quanta_glia", "Quanta Glia", "Quanta", "AGENTIC", "PER_USE", "Repository governance, structure verification, and SDD auditing."),
    ("quanta_alarma", "Quanta Alarma", "Quanta", "AGENTIC", "PER_USE", "Proactive security, anomaly detection, and risk scoring."),
    ("quanta_pulsa", "Quanta Pulsa", "Quanta", "AGENTIC", "PER_USE", "Latency, token, and coherence telemetry monitoring."),
    ("quanta_retina", "Quanta Retina", "Quanta", "AGENTIC", "PER_USE", "Interactive workflow planning and visual architecture dashboard."),
    ("quanta_synapse", "Quanta Synapse", "Quanta", "AGENTIC", "PER_USE", "Message bus connecting Quanta modules."),
    ("quanta_ethos", "Quanta Ethos", "Quanta", "AGENTIC", "PER_USE", "Guiding ethics and policy validation framework."),
    ("software_developer", "Software Developer", "Human resources", "HUMAN", "PER_HOUR", "Builds, integrates, and maintains project software."),
    ("project_manager", "Project Manager", "Human resources", "HUMAN", "PER_HOUR", "Plans the schedule and tracks progress."),
    ("designer", "Designer", "Human resources", "HUMAN", "PER_HOUR", "Designs user experiences and architecture diagrams."),
    ("researcher", "Researcher", "Human resources", "HUMAN", "PER_HOUR", "Curates knowledge sources and analyzes findings."),
    ("human_reviewer", "Human Reviewer", "Human resources", "HUMAN", "PER_HOUR", "Reviews and approves architecture and code changes."),
    ("llm_agent", "LLM Agent", "AI services", "AGENTIC", "PER_TOKEN", "General-purpose language model assistant."),
    ("text_box", "Text Box", "Generic", "ANNOTATION", None, "A text label for annotating the canvas."),
]

AUTO_OPEN_SCRIPT = """
<script>
(function () {
  if (window.__pqAutoOpenInstalled) return;
  window.__pqAutoOpenInstalled = true;
  var done = false;
  var tries = 0;
  var timer = window.setInterval(function () {
    tries += 1;
    if (done || tries > 60) { window.clearInterval(timer); return; }
    var select = document.querySelector('#project-list');
    if (!select || select.options.length < 2) return;
    if (select.value) { done = true; window.clearInterval(timer); return; }
    var preferred = Array.prototype.find.call(select.options, function (opt) {
      return opt.value === 'prismquanta-monitored';
    }) || select.options[1];
    if (preferred && preferred.value) {
      select.value = preferred.value;
      var evt = document.createEvent('Event');
      evt.initEvent('change', true, false);
      select.dispatchEvent(evt);
      done = true;
      window.clearInterval(timer);
    }
  }, 150);
})();
</script>
"""

AUTO_CHAT_SCRIPT = """
<script>
(function () {
  try {
    if (!window.localStorage.getItem('pq_user')) {
      window.localStorage.setItem('pq_user', JSON.stringify({
        user_id: 'u-local',
        username: 'PrismQuanta Designer',
        token: 'pq-local-chat-token'
      }));
    }
  } catch (err) {
    if (window.console && window.console.warn) {
      window.console.warn('Local chat session storage unavailable', err);
    }
  }
})();
</script>
"""


def utc_now_iso() -> str:
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def safe_float(value, default=0.0) -> float:
    if value is None or value == "":
        return default
    try:
        return float(str(value).replace("px", "").strip())
    except (ValueError, TypeError):
        return default


def parse_catalog_yml(catalog_path: pathlib.Path) -> list:
    if not catalog_path.is_file():
        return [build_node_type_record(*row) for row in DEFAULT_CATALOG]

    entries = []
    current_key = None
    current_data = {}
    in_translations = False

    for raw in catalog_path.read_text(encoding="utf-8").splitlines():
        if not raw.strip() or raw.lstrip().startswith("#"):
            continue
        indent = len(raw) - len(raw.lstrip(" "))
        line = raw.strip()

        if indent == 0 and line.endswith(":"):
            if current_key:
                entries.append((current_key, current_data))
            current_key = line[:-1].strip()
            current_data = {}
            in_translations = False
            continue

        if current_key is None:
            continue

        if indent == 2 and line == "translations:":
            in_translations = True
            continue

        if indent == 2 and ":" in line:
            in_translations = False
            field, val = line.split(":", 1)
            val = val.strip()
            if len(val) >= 2 and val[0] == '"' and val[-1] == '"':
                val = val[1:-1].replace('\\"', '"')
            current_data[field.strip()] = val
        elif in_translations:
            continue

    if current_key:
        entries.append((current_key, current_data))

    result = []
    for key, data in entries:
        kind = str(data.get("resource_kind", "agentic")).upper()
        if kind not in ("AGENTIC", "HUMAN", "ANNOTATION"):
            kind = "AGENTIC"
        raw_unit = data.get("default_rate_unit")
        default_unit = raw_unit.upper() if raw_unit else ("PER_HOUR" if kind == "HUMAN" else ("PER_USE" if kind == "AGENTIC" else None))
        result.append(
            build_node_type_record(
                key,
                data.get("label", key),
                data.get("palette_group", "Generic"),
                kind,
                default_unit,
                data.get("description", ""),
            )
        )
    return result or [build_node_type_record(*row) for row in DEFAULT_CATALOG]


def build_node_type_record(key: str, label: str, palette_group: str, resource_kind: str, default_rate_unit, description: str) -> dict:
    is_quanta = key.startswith("quanta_")
    if resource_kind == "ANNOTATION":
        allowed = []
        allows_custom = False
    elif resource_kind == "HUMAN":
        allowed = ["PER_HOUR", "PER_PROJECT"]
        allows_custom = True
    else:
        allowed = ["PER_HOUR", "PER_TOKEN", "PER_USE"]
        allows_custom = not is_quanta

    return {
        "key": key,
        "label": label,
        "description": description,
        "resourceKind": resource_kind,
        "paletteGroup": palette_group,
        "isQuanta": is_quanta,
        "allowsCustomRate": allows_custom,
        "defaultRateUnit": default_rate_unit,
        "allowedRateUnits": allowed,
        "currentStandardRate": None,
    }


class TissDbStore:
    def __init__(self, base_url: str, db_name: str, token: str):
        self.base_url = base_url.rstrip("/")
        self.db_name = db_name
        self.token = token

    def _request(self, method: str, path: str, payload=None, timeout: float = 4.0):
        url = f"{self.base_url}{path}"
        data = None
        headers = {"Accept": "application/json"}
        if self.token:
            headers["Authorization"] = f"Bearer {self.token}"
        if payload is not None:
            data = json.dumps(payload).encode("utf-8")
            headers["Content-Type"] = "application/json"
        req = urllib.request.Request(url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                raw = resp.read().decode("utf-8", errors="replace")
                return resp.status, raw
        except urllib.error.HTTPError as exc:
            body = exc.read().decode("utf-8", errors="replace") if exc.fp else str(exc)
            return exc.code, body
        except (urllib.error.URLError, TimeoutError, OSError) as exc:
            return 0, str(exc)

    def health(self) -> bool:
        code, _ = self._request("GET", "/_health", timeout=2.0)
        return code == 200

    def ensure_collections(self, collections: list):
        self._request("PUT", f"/{self.db_name}")
        for col in collections:
            self._request("PUT", f"/{self.db_name}/{col}")

    def put_doc(self, collection: str, doc_id: str, doc: dict) -> bool:
        safe_id = urllib.parse.quote(str(doc_id), safe="")
        code, _ = self._request("PUT", f"/{self.db_name}/{collection}/{safe_id}", payload=doc)
        return code in (200, 201)

    def query_all(self, collection: str) -> list:
        code, body = self._request(
            "POST",
            f"/{self.db_name}/{collection}/_query",
            payload={"query": f"SELECT * FROM {collection}"},
        )
        if code != 200:
            return []
        try:
            parsed = json.loads(body)
        except json.JSONDecodeError:
            return []
        if isinstance(parsed, list):
            return [item for item in parsed if isinstance(item, dict)]
        if isinstance(parsed, dict):
            for key in ("results", "documents", "rows", "data"):
                if isinstance(parsed.get(key), list):
                    return [item for item in parsed[key] if isinstance(item, dict)]
        return []


def compute_node_estimate(node: dict, node_type: dict) -> dict:
    if node_type.get("resourceKind") == "ANNOTATION":
        return {"quantity": None, "quantityUnit": None, "cost": None, "currency": None, "status": "NOT_PRICED"}
    rate = node.get("rate")
    if not rate:
        return {"quantity": node.get("estimatedQuantity"), "quantityUnit": node.get("estimatedQuantityUnit"), "cost": None, "currency": None, "status": "MISSING_RATE"}
    unit = rate.get("unit")
    amount = safe_float(rate.get("amount"), 0.0)
    currency = rate.get("currency") or "USD"
    if unit == "PER_PROJECT":
        return {"quantity": "1", "quantityUnit": "project", "cost": f"{amount:.2f}", "currency": currency, "status": "PRICED"}
    qty = node.get("estimatedQuantity")
    if qty is None or qty == "":
        return {"quantity": None, "quantityUnit": node.get("estimatedQuantityUnit"), "cost": None, "currency": currency, "status": "MISSING_QUANTITY"}
    q_val = safe_float(qty, 0.0)
    effective = q_val / 3600.0 if unit == "PER_HOUR" and (node.get("estimatedQuantityUnit") or "seconds") == "seconds" else q_val
    cost = amount * effective
    return {
        "quantity": str(qty),
        "quantityUnit": node.get("estimatedQuantityUnit"),
        "cost": f"{cost:.2f}",
        "currency": currency,
        "status": "PRICED",
    }


def compute_workflow_estimate(wf: dict, catalog_map: dict) -> dict:
    currency = wf.get("currency") or "USD"
    rates = {r["currency"]: safe_float(r["rate"], 1.0) for r in wf.get("exchangeRates", [])}
    totals = {}
    mat_totals = {}
    priced = 0
    unpriced = 0

    for node in wf.get("nodes", []):
        ntype = catalog_map.get(node.get("typeKey")) or build_node_type_record(
            node.get("typeKey", "text_box"), node.get("typeKey", "Node"), "Generic", "AGENTIC", "PER_USE", ""
        )
        if ntype["resourceKind"] == "ANNOTATION":
            continue
        est = compute_node_estimate(node, ntype)
        node["estimate"] = est
        if est["status"] == "PRICED" and est["cost"] is not None:
            priced += 1
            cur = est["currency"] or currency
            totals[cur] = totals.get(cur, 0.0) + safe_float(est["cost"], 0.0)
        else:
            unpriced += 1
        for mat in node.get("materials", []):
            m_cost = safe_float(mat.get("unitCost"), 0.0) * safe_float(mat.get("quantity"), 1.0)
            mat["cost"] = f"{m_cost:.2f}"
            m_cur = mat.get("currency") or currency
            mat_totals[m_cur] = mat_totals.get(m_cur, 0.0) + m_cost
            totals[m_cur] = totals.get(m_cur, 0.0) + m_cost

    missing = sorted([c for c in totals.keys() if c != currency and c not in rates])
    converted_total = None
    converted_mat = None
    if not missing and totals:
        total_sum = sum(val * (1.0 if c == currency else rates[c]) for c, val in totals.items())
        converted_total = {"currency": currency, "amount": f"{total_sum:.2f}"}
    if not missing and mat_totals:
        mat_sum = sum(val * (1.0 if c == currency else rates[c]) for c, val in mat_totals.items())
        converted_mat = {"currency": currency, "amount": f"{mat_sum:.2f}"}

    return {
        "currency": currency,
        "pricedNodeCount": priced,
        "unpricedNodeCount": unpriced,
        "totals": [{"currency": c, "amount": f"{v:.2f}"} for c, v in sorted(totals.items())],
        "materialTotals": [{"currency": c, "amount": f"{v:.2f}"} for c, v in sorted(mat_totals.items())],
        "convertedTotal": converted_total,
        "convertedMaterialTotal": converted_mat,
        "missingExchangeRates": missing,
    }


def compute_schedule_conflicts(wf: dict) -> list:
    by_id = {n["id"]: n for n in wf.get("nodes", [])}
    conflicts = []
    for conn in wf.get("connections", []):
        conn["scheduleConflict"] = None
        if conn.get("dependency") != "FINISH_TO_START":
            continue
        src = by_id.get(conn.get("fromNodeId"))
        dst = by_id.get(conn.get("toNodeId"))
        if not src or not dst:
            continue
        s_end = src.get("plannedEndOn")
        d_start = dst.get("plannedStartOn")
        if s_end and d_start and d_start < s_end:
            msg = f"Target starts ({d_start}) before source finishes ({s_end})."
            conn["scheduleConflict"] = msg
            conflicts.append({"connectionId": conn["id"], "message": msg})
    return conflicts


def compute_cost_schedule(wf: dict, catalog_map: dict, granularity: str = "MONTH") -> dict:
    unscheduled_count = 0
    unscheduled_totals = {}
    for node in wf.get("nodes", []):
        ntype = catalog_map.get(node.get("typeKey"))
        if not ntype or ntype["resourceKind"] == "ANNOTATION":
            continue
        if not (node.get("plannedStartOn") and node.get("plannedEndOn")):
            unscheduled_count += 1
            est = node.get("estimate") or {}
            if est.get("status") == "PRICED":
                cur = est.get("currency") or wf.get("currency") or "USD"
                unscheduled_totals[cur] = unscheduled_totals.get(cur, 0.0) + safe_float(est.get("cost"), 0.0)
    return {
        "granularity": granularity or "MONTH",
        "unscheduledNodeCount": unscheduled_count,
        "unscheduledTotals": [{"currency": c, "amount": f"{v:.2f}"} for c, v in sorted(unscheduled_totals.items())],
        "unscheduledConvertedTotal": None,
        "periods": [],
    }


class ScratchpadState:
    def __init__(self, store: TissDbStore, catalog_path: pathlib.Path, dev_home: pathlib.Path, project_name: str, retina_dir: pathlib.Path):
        self.lock = threading.RLock()
        self.store = store
        self.dev_home = dev_home
        self.project_name = project_name
        self.retina_dir = retina_dir
        self.user = {
            "id": "u-local",
            "email": "designer@prismquanta.local",
            "name": "PrismQuanta Designer",
            "role": "admin",
        }
        self.csrf_token = "pq-local-scratchpad-csrf"
        self.signed_out = False

        self.catalog = parse_catalog_yml(catalog_path)
        self.catalog_map = {item["key"]: item for item in self.catalog}
        self.standard_rates = {}
        self.teams = {
            "team-prismquanta": {
                "id": "team-prismquanta",
                "name": "PrismQuanta Core",
                "members": [{"user": {"id": self.user["id"], "email": self.user["email"]}, "role": "OWNER"}],
            }
        }
        self.workflows = {}
        self.chat_rooms = [
            {"id": "room-scratchpad", "name": "Design Scratchpad"},
            {"id": "room-lessons", "name": "Lessons Learned"},
            {"id": "room-general", "name": "General"},
        ]
        self.chat_messages = []

        self._bootstrap_from_tissdb()

    def _bootstrap_from_tissdb(self):
        self.store.ensure_collections(
            ["projects", "tasks", "progress_snapshots", "improvements", "guidance", "retina_workflows", "retina_rates", "chat_messages"]
        )
        for rate_doc in self.store.query_all("retina_rates"):
            key = rate_doc.get("nodeTypeKey")
            if key and key in self.catalog_map:
                rate_obj = {
                    "amount": str(rate_doc.get("amount", "0")),
                    "unit": rate_doc.get("unit", "PER_USE"),
                    "currency": rate_doc.get("currency", "USD"),
                    "version": int(rate_doc.get("version", 1)),
                    "effectiveAt": rate_doc.get("effectiveAt", utc_now_iso()),
                }
                self.standard_rates[key] = rate_obj
                self.catalog_map[key]["currentStandardRate"] = rate_obj

        for wf_doc in self.store.query_all("retina_workflows"):
            wf_id = wf_doc.get("id")
            if wf_id and isinstance(wf_doc.get("nodes"), list):
                self.workflows[wf_id] = self._normalize_workflow(wf_doc)

        for msg_doc in self.store.query_all("chat_messages"):
            if msg_doc.get("id") and msg_doc.get("room_id"):
                self.chat_messages.append(msg_doc)
        self.chat_messages.sort(key=lambda m: m.get("created_at", ""))

        default_id = f"{re.sub(r'[^A-Za-z0-9_-]+', '-', self.project_name.lower())}-monitored"
        if default_id not in self.workflows:
            seeded = self._seed_from_monitored_json(default_id)
            if seeded:
                self.workflows[default_id] = seeded
                self._persist_workflow(seeded)

        if not self.chat_messages:
            welcome = {
                "id": "msg-welcome",
                "room_id": "room-lessons",
                "user_id": self.user["id"],
                "username": self.user["name"],
                "message": "Retina local scratchpad connected to TissDB knowledge_base. Notes posted here are recorded as lessons.",
                "created_at": utc_now_iso(),
            }
            self.chat_messages.append(welcome)
            self.store.put_doc("chat_messages", welcome["id"], welcome)

    def _normalize_workflow(self, wf: dict) -> dict:
        wf.setdefault("description", "")
        wf.setdefault("currency", "USD")
        wf.setdefault("plannedStartOn", None)
        wf.setdefault("plannedEndOn", None)
        wf.setdefault("lockVersion", 1)
        wf.setdefault("revision", 1)
        wf.setdefault("teamId", None)
        wf.setdefault("tags", [])
        wf.setdefault("exchangeRates", [])
        wf.setdefault("recentActivities", [])
        wf.setdefault("nodes", [])
        wf.setdefault("connections", [])
        for node in wf["nodes"]:
            node.setdefault("materials", [])
            node.setdefault("tags", [])
            node.setdefault("taskStatus", "NOT_STARTED")
            node.setdefault("taskPriority", "NORMAL")
            node.setdefault("notes", None)
            node.setdefault("assignee", None)
            node.setdefault("rate", None)
        return wf

    def _map_legacy_type(self, raw_type: str) -> str:
        mapping = {
            "data_engineer": "quanta_tissu",
            "software_engineer": "quanta_glia",
            "security_engineer": "quanta_alarma",
            "devops_engineer": "quanta_pulsa",
            "project_manager": "quanta_lista",
        }
        if raw_type in self.catalog_map:
            return raw_type
        return mapping.get(raw_type, "text_box")

    def _seed_from_monitored_json(self, wf_id: str) -> dict:
        safe_name = re.sub(r"[^A-Za-z0-9_.-]+", "_", self.project_name)
        candidates = [
            self.dev_home / "retina" / f"{safe_name}_monitored.json",
            self.retina_dir / "public" / "examples" / f"{safe_name}_monitored.json",
        ]
        payload = None
        for path in candidates:
            if path.is_file():
                try:
                    payload = json.loads(path.read_text(encoding="utf-8"))
                    break
                except (OSError, json.JSONDecodeError):
                    continue

        today = datetime.date.today().isoformat()
        end_date = (datetime.date.today() + datetime.timedelta(days=30)).isoformat()
        if not payload:
            payload = {
                "project": {
                    "name": f"{self.project_name} - Monitored Development",
                    "description": f"Interactive design scratchpad for {self.project_name} synced with TissDB.",
                    "currency": "USD",
                    "plannedStartOn": today,
                    "plannedEndOn": end_date,
                },
                "nodes": [
                    {"id": "title", "type": "text_box", "title": f"{self.project_name} Design Scratchpad", "left": "40px", "top": "10px"},
                    {"id": "quanta_retina", "type": "quanta_retina", "title": "Retina Scratchpad", "left": "40px", "top": "90px", "plannedStartOn": today, "plannedEndOn": end_date},
                    {"id": "quanta_tissu", "type": "quanta_tissu", "title": "TissDB Knowledge Base", "left": "320px", "top": "90px", "plannedStartOn": today, "plannedEndOn": end_date},
                ],
                "connections": [{"from": "quanta_retina", "to": "quanta_tissu", "type": "data_flow", "dependency": "CONCURRENT"}],
            }

        proj = payload.get("project", {})
        wf = self._normalize_workflow({
            "id": wf_id,
            "name": proj.get("name") or f"{self.project_name} - Monitored Development",
            "description": proj.get("description") or "",
            "currency": proj.get("currency") or "USD",
            "plannedStartOn": proj.get("plannedStartOn") or today,
            "plannedEndOn": proj.get("plannedEndOn") or end_date,
            "lockVersion": 1,
            "revision": 1,
            "teamId": "team-prismquanta",
            "nodes": [],
            "connections": [],
        })

        key_to_id = {}
        for idx, raw_node in enumerate(payload.get("nodes", [])):
            ck = str(raw_node.get("id") or f"node-{idx}")
            nid = f"n-{wf_id}-{idx + 1}"
            key_to_id[ck] = nid
            tkey = self._map_legacy_type(str(raw_node.get("type") or "text_box"))
            node = {
                "id": nid,
                "clientKey": ck,
                "typeKey": tkey,
                "title": raw_node.get("title") or ck,
                "positionX": str(int(safe_float(raw_node.get("left"), 40 + idx * 40))),
                "positionY": str(int(safe_float(raw_node.get("top"), 80))),
                "width": str(int(safe_float(raw_node.get("width")))) if raw_node.get("width") else None,
                "height": str(int(safe_float(raw_node.get("height")))) if raw_node.get("height") else None,
                "estimatedQuantity": raw_node.get("estimatedQuantity"),
                "estimatedQuantityUnit": raw_node.get("estimatedQuantityUnit"),
                "plannedStartOn": raw_node.get("plannedStartOn"),
                "plannedEndOn": raw_node.get("plannedEndOn"),
                "rate": None,
                "materials": [],
                "taskStatus": raw_node.get("taskStatus") or "IN_PROGRESS",
                "taskPriority": raw_node.get("taskPriority") or "NORMAL",
                "notes": raw_node.get("notes") or None,
                "assignee": {"id": self.user["id"], "email": self.user["email"]} if tkey != "text_box" else None,
                "tags": [],
            }
            wf["nodes"].append(node)

        raw_links = payload.get("connections") or payload.get("edges") or []
        for idx, link in enumerate(raw_links):
            src = key_to_id.get(str(link.get("from") or ""))
            dst = key_to_id.get(str(link.get("to") or ""))
            if not src or not dst or src == dst:
                continue
            ctype = link.get("type") if link.get("type") in (
                "data_flow", "blue_flow", "purple_dashed", "green_flow", "orange_flow", "red_flow", "resource_sharing", "review"
            ) else "data_flow"
            dep = link.get("dependency") if link.get("dependency") in ("FINISH_TO_START", "CONCURRENT") else "CONCURRENT"
            wf["connections"].append({
                "id": f"c-{wf_id}-{idx + 1}",
                "fromNodeId": src,
                "toNodeId": dst,
                "type": ctype,
                "dependency": dep,
                "scheduleConflict": None,
            })

        return wf

    def _persist_workflow(self, wf: dict):
        wf["updatedAt"] = utc_now_iso()
        self.store.put_doc("retina_workflows", wf["id"], wf)
        self._mirror_monitored_export(wf)

    def _mirror_monitored_export(self, wf: dict):
        if not wf["id"].endswith("-monitored"):
            return
        by_id = {n["id"]: n for n in wf["nodes"]}
        export_doc = {
            "project": {
                "name": wf["name"],
                "description": wf.get("description"),
                "currency": wf.get("currency", "USD"),
                "plannedStartOn": wf.get("plannedStartOn"),
                "plannedEndOn": wf.get("plannedEndOn"),
            },
            "nodes": [
                {
                    "id": n["clientKey"],
                    "type": n["typeKey"],
                    "title": n.get("title"),
                    "left": f"{int(safe_float(n.get('positionX'), 0))}px",
                    "top": f"{int(safe_float(n.get('positionY'), 0))}px",
                    "plannedStartOn": n.get("plannedStartOn"),
                    "plannedEndOn": n.get("plannedEndOn"),
                    "notes": n.get("notes"),
                }
                for n in wf["nodes"]
            ],
            "connections": [
                {
                    "from": by_id[c["fromNodeId"]]["clientKey"],
                    "to": by_id[c["toNodeId"]]["clientKey"],
                    "type": c.get("type", "data_flow"),
                    "dependency": c.get("dependency", "CONCURRENT"),
                }
                for c in wf["connections"]
                if c["fromNodeId"] in by_id and c["toNodeId"] in by_id
            ],
        }
        safe_name = re.sub(r"[^A-Za-z0-9_.-]+", "_", self.project_name)
        out_dir = self.dev_home / "retina"
        out_dir.mkdir(parents=True, exist_ok=True)
        try:
            (out_dir / f"{safe_name}_monitored.json").write_text(json.dumps(export_doc, indent=2), encoding="utf-8")
        except OSError:
            pass

    def _record_lesson_from_node(self, wf: dict, node: dict):
        text = (node.get("notes") or "").strip()
        if not text and node.get("typeKey") == "text_box":
            text = (node.get("title") or "").strip()
        if not text:
            return
        doc_id = f"retina_note_{re.sub(r'[^A-Za-z0-9_-]+', '_', node['id'])}"
        doc = {
            "id": doc_id,
            "timestamp": utc_now_iso(),
            "project": self.project_name,
            "workflow_id": wf["id"],
            "workflow_name": wf["name"],
            "node_id": node["id"],
            "title": node.get("title") or node.get("clientKey"),
            "category": "retina_scratchpad",
            "guidance": text,
        }
        self.store.put_doc("guidance", doc_id, doc)

    def _record_activity(self, wf: dict, action: str, subject_type: str, subject_id: str, subject_label: str):
        wf["revision"] = int(wf.get("revision", 0)) + 1
        entry = {
            "id": f"act-{uuid.uuid4().hex[:10]}",
            "revision": wf["revision"],
            "action": action,
            "subjectType": subject_type,
            "subjectId": subject_id,
            "subjectLabel": subject_label or "",
            "actor": {"id": self.user["id"], "email": self.user["email"]},
            "createdAt": utc_now_iso(),
        }
        wf["recentActivities"] = [entry] + wf.get("recentActivities", [])[:15]

    def _team_view(self, team: dict) -> dict:
        count = sum(1 for wf in self.workflows.values() if wf.get("teamId") == team["id"])
        return {
            "id": team["id"],
            "name": team["name"],
            "myRole": "OWNER",
            "projectCount": count,
            "members": team["members"],
        }

    def _node_type_summary(self, type_key: str) -> dict:
        nt = self.catalog_map.get(type_key) or build_node_type_record(type_key, type_key, "Generic", "AGENTIC", "PER_USE", "")
        return {
            "key": nt["key"],
            "label": nt["label"],
            "resourceKind": nt["resourceKind"],
            "isQuanta": nt["isQuanta"],
            "allowsCustomRate": nt["allowsCustomRate"],
            "defaultRateUnit": nt["defaultRateUnit"],
        }

    def _node_view(self, node: dict, wf: dict, with_type_object: bool = True) -> dict:
        nt = self._node_type_summary(node["typeKey"])
        est = compute_node_estimate(node, nt)
        node["estimate"] = est
        out = {
            "id": node["id"],
            "clientKey": node["clientKey"],
            "title": node.get("title"),
            "positionX": str(node.get("positionX", "0")),
            "positionY": str(node.get("positionY", "0")),
            "width": node.get("width"),
            "height": node.get("height"),
            "estimatedQuantity": node.get("estimatedQuantity"),
            "estimatedQuantityUnit": node.get("estimatedQuantityUnit"),
            "plannedStartOn": node.get("plannedStartOn"),
            "plannedEndOn": node.get("plannedEndOn"),
            "rate": node.get("rate"),
            "estimate": est,
            "materials": node.get("materials", []),
            "taskStatus": node.get("taskStatus", "NOT_STARTED"),
            "taskPriority": node.get("taskPriority", "NORMAL"),
            "notes": node.get("notes"),
            "assignee": node.get("assignee"),
            "tags": node.get("tags", []),
        }
        if with_type_object:
            out["type"] = nt
        else:
            out["typeKey"] = node["typeKey"]
        return out

    def _workflow_totals_view(self, wf: dict, granularity=None) -> dict:
        est = compute_workflow_estimate(wf, self.catalog_map)
        conflicts = compute_schedule_conflicts(wf)
        out = {
            "estimate": est,
            "exchangeRates": wf.get("exchangeRates", []),
            "resourceUsageTotals": [],
            "scheduleConflicts": conflicts,
        }
        if granularity:
            out["costSchedule"] = compute_cost_schedule(wf, self.catalog_map, granularity)
        return out

    def _workflow_full_view(self, wf: dict, granularity=None) -> dict:
        totals = self._workflow_totals_view(wf, granularity)
        team = self.teams.get(wf.get("teamId"))
        used_keys = {n["typeKey"] for n in wf["nodes"]}
        node_types = [self._node_type_summary(k) for k in sorted(used_keys)]
        members = team["members"] if team else [{"user": {"id": self.user["id"], "email": self.user["email"]}, "role": "OWNER"}]
        out = {
            "id": wf["id"],
            "name": wf["name"],
            "description": wf.get("description"),
            "currency": wf.get("currency", "USD"),
            "plannedStartOn": wf.get("plannedStartOn"),
            "plannedEndOn": wf.get("plannedEndOn"),
            "lockVersion": int(wf.get("lockVersion", 1)),
            "revision": int(wf.get("revision", 1)),
            "myRole": "OWNER",
            "ownedByMe": True,
            "team": {"id": team["id"], "name": team["name"]} if team else None,
            "members": members,
            "tags": wf.get("tags", []),
            "exchangeRates": wf.get("exchangeRates", []),
            "recentActivities": wf.get("recentActivities", [])[:8],
            "estimate": totals["estimate"],
            "resourceUsageTotals": [],
            "nodeTypes": node_types,
            "nodes": [self._node_view(n, wf, with_type_object=False) for n in wf["nodes"]],
            "connections": wf.get("connections", []),
        }
        if granularity:
            out["costSchedule"] = totals["costSchedule"]
        return out

    def execute_graphql(self, query: str, variables: dict) -> dict:
        with self.lock:
            q = (query or "").strip()
            v = variables or {}

            if "nodeTypes" in q and "workflows" in q and "teams" in q:
                wf_list = []
                for wf in self.workflows.values():
                    team = self.teams.get(wf.get("teamId"))
                    wf_list.append({
                        "id": wf["id"],
                        "name": wf["name"],
                        "myRole": "OWNER",
                        "team": {"id": team["id"], "name": team["name"]} if team else None,
                    })
                return {
                    "data": {
                        "nodeTypes": self.catalog,
                        "workflows": wf_list,
                        "teams": [self._team_view(t) for t in self.teams.values()],
                    }
                }

            if "changesSince(" in q:
                wf = self.workflows.get(v.get("id"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                return {
                    "data": {
                        "workflow": {
                            "changesSince": {
                                "revision": int(wf.get("revision", 1)),
                                "reload": False,
                                "projectChanged": False,
                                "removedNodeIds": [],
                                "removedConnectionIds": [],
                                "activities": [],
                                "nodes": [],
                                "connections": [],
                            }
                        }
                    }
                }

            if "workflow(id:" in q:
                wf = self.workflows.get(v.get("id"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                gran = v.get("granularity") if "costSchedule" in q else None
                if "scheduleConflicts" in q and "nodes {" not in q:
                    return {"data": {"workflow": self._workflow_totals_view(wf, gran)}}
                return {"data": {"workflow": self._workflow_full_view(wf, gran)}}

            if "saveWorkflow(" in q:
                wf_id = v.get("id")
                if wf_id and wf_id in self.workflows:
                    wf = self.workflows[wf_id]
                    for field in ("name", "description", "currency", "plannedStartOn", "plannedEndOn"):
                        if field in v and v[field] is not None:
                            wf[field] = v[field]
                    if "teamId" in v:
                        wf["teamId"] = v["teamId"]
                    wf["lockVersion"] = int(wf.get("lockVersion", 1)) + 1
                    self._record_activity(wf, "updated", "project", wf["id"], wf["name"])
                else:
                    new_id = f"wf-{uuid.uuid4().hex[:8]}"
                    wf = self._normalize_workflow({
                        "id": new_id,
                        "name": v.get("name") or "Untitled Project",
                        "description": v.get("description") or "",
                        "currency": v.get("currency") or "USD",
                        "plannedStartOn": v.get("plannedStartOn"),
                        "plannedEndOn": v.get("plannedEndOn"),
                        "teamId": v.get("teamId") or "team-prismquanta",
                        "lockVersion": 1,
                        "revision": 1,
                    })
                    self.workflows[new_id] = wf
                    self._record_activity(wf, "created", "project", wf["id"], wf["name"])
                self._persist_workflow(wf)
                return {
                    "data": {
                        "saveWorkflow": {
                            "id": wf["id"],
                            "name": wf["name"],
                            "description": wf.get("description"),
                            "currency": wf.get("currency", "USD"),
                            "plannedStartOn": wf.get("plannedStartOn"),
                            "plannedEndOn": wf.get("plannedEndOn"),
                            "lockVersion": wf["lockVersion"],
                        }
                    }
                }

            if "upsertWorkflowNode(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                node_id = v.get("nodeId")
                client_key = v.get("clientKey") or f"node-{uuid.uuid4().hex[:8]}"
                node = next((n for n in wf["nodes"] if (node_id and n["id"] == node_id) or n["clientKey"] == client_key), None)
                if node is None:
                    tkey = v.get("typeKey") or "text_box"
                    nt = self.catalog_map.get(tkey)
                    std_rate = self.standard_rates.get(tkey)
                    rate_obj = None
                    if nt and nt["isQuanta"] and std_rate:
                        rate_obj = {
                            "amount": std_rate["amount"],
                            "unit": std_rate["unit"],
                            "currency": std_rate["currency"],
                            "source": "standard",
                            "version": std_rate["version"],
                        }
                    node = {
                        "id": f"n-{uuid.uuid4().hex[:10]}",
                        "clientKey": client_key,
                        "typeKey": tkey,
                        "title": v.get("title") or (nt["label"] if nt else tkey),
                        "positionX": str(v.get("positionX", "0")),
                        "positionY": str(v.get("positionY", "0")),
                        "width": v.get("width"),
                        "height": v.get("height"),
                        "estimatedQuantity": v.get("estimatedQuantity"),
                        "estimatedQuantityUnit": v.get("estimatedQuantityUnit"),
                        "plannedStartOn": v.get("plannedStartOn"),
                        "plannedEndOn": v.get("plannedEndOn"),
                        "rate": rate_obj,
                        "materials": [],
                        "taskStatus": v.get("taskStatus") or "NOT_STARTED",
                        "taskPriority": v.get("taskPriority") or "NORMAL",
                        "notes": v.get("notes"),
                        "assignee": None,
                        "tags": [],
                    }
                    wf["nodes"].append(node)
                    self._record_activity(wf, "added", "node", node["id"], node.get("title") or node["clientKey"])
                else:
                    for field in (
                        "typeKey", "title", "positionX", "positionY", "width", "height",
                        "estimatedQuantity", "estimatedQuantityUnit", "plannedStartOn", "plannedEndOn",
                        "taskStatus", "taskPriority", "notes",
                    ):
                        if field in v:
                            node[field] = v[field]
                    if "assigneeId" in v:
                        aid = v["assigneeId"]
                        node["assignee"] = {"id": self.user["id"], "email": self.user["email"]} if aid else None
                    self._record_activity(wf, "updated", "node", node["id"], node.get("title") or node["clientKey"])

                totals = self._workflow_totals_view(wf)
                self._persist_workflow(wf)
                self._record_lesson_from_node(wf, node)
                reply = self._node_view(node, wf, with_type_object=True)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                reply["connectionTimings"] = [
                    {"connectionId": c["id"], "scheduleConflict": c.get("scheduleConflict")}
                    for c in wf["connections"]
                    if c["fromNodeId"] == node["id"] or c["toNodeId"] == node["id"]
                ]
                return {"data": {"upsertWorkflowNode": reply}}

            if "removeWorkflowNode(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                nid = v.get("nodeId")
                wf["nodes"] = [n for n in wf["nodes"] if n["id"] != nid]
                wf["connections"] = [c for c in wf["connections"] if c["fromNodeId"] != nid and c["toNodeId"] != nid]
                self._record_activity(wf, "removed", "node", str(nid), str(nid))
                self._persist_workflow(wf)
                return {"data": {"removeWorkflowNode": True}}

            if "createWorkflowConnection(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                conn = {
                    "id": f"c-{uuid.uuid4().hex[:10]}",
                    "fromNodeId": v.get("fromNodeId"),
                    "toNodeId": v.get("toNodeId"),
                    "type": v.get("type") or "data_flow",
                    "dependency": v.get("dependency") or "CONCURRENT",
                    "scheduleConflict": None,
                }
                wf["connections"].append(conn)
                totals = self._workflow_totals_view(wf)
                self._record_activity(wf, "connected", "connection", conn["id"], conn["type"])
                self._persist_workflow(wf)
                reply = dict(conn)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                return {"data": {"createWorkflowConnection": reply}}

            if "updateWorkflowConnection(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                conn = next((c for c in wf["connections"] if c["id"] == v.get("connectionId")), None)
                if not conn:
                    return {"errors": [{"message": "Connection not found"}]}
                if v.get("type"):
                    conn["type"] = v["type"]
                if v.get("dependency"):
                    conn["dependency"] = v["dependency"]
                totals = self._workflow_totals_view(wf)
                self._persist_workflow(wf)
                reply = dict(conn)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                return {"data": {"updateWorkflowConnection": reply}}

            if "removeWorkflowConnection(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                cid = v.get("connectionId")
                wf["connections"] = [c for c in wf["connections"] if c["id"] != cid]
                self._persist_workflow(wf)
                return {"data": {"removeWorkflowConnection": True}}

            if "setWorkflowNodeCustomRate(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                node = next((n for n in wf["nodes"] if n["id"] == v.get("nodeId")), None) if wf else None
                if not node:
                    return {"errors": [{"message": "Node not found"}]}
                node["rate"] = {
                    "amount": str(v.get("amount", "0")),
                    "unit": v.get("unit") or "PER_HOUR",
                    "currency": (v.get("currency") or "USD").upper(),
                    "source": "custom",
                    "version": 1,
                }
                totals = self._workflow_totals_view(wf)
                self._persist_workflow(wf)
                reply = self._node_view(node, wf, with_type_object=True)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                return {"data": {"setWorkflowNodeCustomRate": reply}}

            if "refreshStandardRate(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                node = next((n for n in wf["nodes"] if n["id"] == v.get("nodeId")), None) if wf else None
                if not node:
                    return {"errors": [{"message": "Node not found"}]}
                std = self.standard_rates.get(node["typeKey"])
                node["rate"] = (
                    {"amount": std["amount"], "unit": std["unit"], "currency": std["currency"], "source": "standard", "version": std["version"]}
                    if std else None
                )
                totals = self._workflow_totals_view(wf)
                self._persist_workflow(wf)
                reply = self._node_view(node, wf, with_type_object=True)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                return {"data": {"refreshStandardRate": reply}}

            if "publishStandardRate(" in q:
                tkey = v.get("nodeTypeKey")
                if tkey not in self.catalog_map:
                    return {"errors": [{"message": f"Unknown component {tkey}"}]}
                prev = self.standard_rates.get(tkey)
                ver = (prev["version"] + 1) if prev else 1
                rate_obj = {
                    "amount": str(v.get("amount", "0")),
                    "unit": v.get("unit") or "PER_USE",
                    "currency": (v.get("currency") or "USD").upper(),
                    "version": ver,
                    "effectiveAt": v.get("effectiveAt") or utc_now_iso(),
                }
                self.standard_rates[tkey] = rate_obj
                self.catalog_map[tkey]["currentStandardRate"] = rate_obj
                self.store.put_doc("retina_rates", tkey, {"nodeTypeKey": tkey, **rate_obj})
                return {"data": {"publishStandardRate": rate_obj}}

            if "addWorkflowNodeMaterial(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                node = next((n for n in wf["nodes"] if n["id"] == v.get("nodeId")), None) if wf else None
                if not node:
                    return {"errors": [{"message": "Node not found"}]}
                qty = safe_float(v.get("quantity"), 1.0)
                ucost = safe_float(v.get("unitCost"), 0.0)
                mat = {
                    "id": f"m-{uuid.uuid4().hex[:10]}",
                    "title": v.get("title") or "Material",
                    "description": v.get("description"),
                    "unitCost": f"{ucost:.2f}",
                    "currency": (v.get("currency") or wf.get("currency") or "USD").upper(),
                    "quantity": str(qty),
                    "cost": f"{ucost * qty:.2f}",
                    "position": len(node.get("materials", [])),
                }
                node.setdefault("materials", []).append(mat)
                totals = self._workflow_totals_view(wf)
                self._persist_workflow(wf)
                reply = dict(mat)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                return {"data": {"addWorkflowNodeMaterial": reply}}

            if "updateWorkflowNodeMaterial(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                mid = v.get("materialId")
                target = None
                if wf:
                    for n in wf["nodes"]:
                        for m in n.get("materials", []):
                            if m["id"] == mid:
                                target = m
                                break
                if not target:
                    return {"errors": [{"message": "Material not found"}]}
                for field in ("title", "description", "unitCost", "currency", "quantity"):
                    if field in v and v[field] is not None:
                        target[field] = str(v[field])
                target["cost"] = f"{safe_float(target.get('unitCost'), 0.0) * safe_float(target.get('quantity'), 1.0):.2f}"
                totals = self._workflow_totals_view(wf)
                self._persist_workflow(wf)
                reply = dict(target)
                reply["workflow"] = {
                    "estimate": totals["estimate"],
                    "exchangeRates": totals["exchangeRates"],
                    "resourceUsageTotals": totals["resourceUsageTotals"],
                }
                return {"data": {"updateWorkflowNodeMaterial": reply}}

            if "removeWorkflowNodeMaterial(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                mid = v.get("materialId")
                if wf:
                    for n in wf["nodes"]:
                        n["materials"] = [m for m in n.get("materials", []) if m["id"] != mid]
                    self._persist_workflow(wf)
                return {"data": {"removeWorkflowNodeMaterial": True}}

            if "setElementTags(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                node = next((n for n in wf["nodes"] if n["id"] == v.get("nodeId")), None) if wf else None
                if not node:
                    return {"errors": [{"message": "Node not found"}]}
                existing_by_name = {t["name"].lower(): t for t in wf.get("tags", [])}
                assigned = []
                for raw_name in v.get("names", []):
                    clean_name = str(raw_name).strip()
                    if not clean_name:
                        continue
                    tag = existing_by_name.get(clean_name.lower())
                    if not tag:
                        tag = {
                            "id": f"tag-{uuid.uuid4().hex[:8]}",
                            "name": clean_name,
                            "color": TAG_COLORS[len(wf["tags"]) % len(TAG_COLORS)],
                        }
                        wf["tags"].append(tag)
                        existing_by_name[clean_name.lower()] = tag
                    assigned.append(tag)
                node["tags"] = assigned
                self._persist_workflow(wf)
                return {"data": {"setElementTags": self._node_view(node, wf, with_type_object=True)}}

            if "updateTag(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                tag = next((t for t in wf.get("tags", []) if t["id"] == v.get("tagId")), None) if wf else None
                if not tag:
                    return {"errors": [{"message": "Tag not found"}]}
                if v.get("name"):
                    tag["name"] = v["name"]
                if v.get("color"):
                    tag["color"] = v["color"]
                for n in wf["nodes"]:
                    n["tags"] = [tag if t["id"] == tag["id"] else t for t in n.get("tags", [])]
                self._persist_workflow(wf)
                return {"data": {"updateTag": tag}}

            if "setExchangeRate(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                cur = (v.get("currency") or "").upper()
                rate_str = str(v.get("rate", "1"))
                rates = [r for r in wf.get("exchangeRates", []) if r["currency"] != cur]
                rates.append({"currency": cur, "rate": rate_str})
                wf["exchangeRates"] = sorted(rates, key=lambda r: r["currency"])
                self._persist_workflow(wf)
                return {"data": {"setExchangeRate": wf["exchangeRates"]}}

            if "removeExchangeRate(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                cur = (v.get("currency") or "").upper()
                wf["exchangeRates"] = [r for r in wf.get("exchangeRates", []) if r["currency"] != cur]
                self._persist_workflow(wf)
                return {"data": {"removeExchangeRate": wf["exchangeRates"]}}

            if "importWorkflow(" in q:
                wf_id = v.get("workflowId")
                proj_in = v.get("project") or {}
                if wf_id and wf_id in self.workflows:
                    wf = self.workflows[wf_id]
                else:
                    wf_id = f"wf-{uuid.uuid4().hex[:8]}"
                    wf = self._normalize_workflow({
                        "id": wf_id,
                        "name": proj_in.get("name") or "Imported Project",
                        "description": proj_in.get("description") or "",
                        "currency": proj_in.get("currency") or "USD",
                        "plannedStartOn": proj_in.get("plannedStartOn"),
                        "plannedEndOn": proj_in.get("plannedEndOn"),
                        "exchangeRates": proj_in.get("exchangeRates") or [],
                        "teamId": "team-prismquanta",
                    })
                    self.workflows[wf_id] = wf

                key_to_id = {n["clientKey"]: n["id"] for n in wf["nodes"]}
                for item in v.get("nodes", []):
                    ck = item.get("clientKey") or f"node-{uuid.uuid4().hex[:8]}"
                    nid = key_to_id.get(ck) or f"n-{uuid.uuid4().hex[:10]}"
                    key_to_id[ck] = nid
                    tkey = self._map_legacy_type(item.get("typeKey") or "text_box")
                    custom = item.get("customRate")
                    rate_obj = None
                    if custom and custom.get("amount"):
                        rate_obj = {
                            "amount": str(custom["amount"]),
                            "unit": custom.get("unit") or "PER_HOUR",
                            "currency": (custom.get("currency") or wf["currency"]).upper(),
                            "source": "custom",
                            "version": 1,
                        }
                    mats = []
                    for midx, m in enumerate(item.get("materials") or []):
                        uc = safe_float(m.get("unitCost"), 0.0)
                        qt = safe_float(m.get("quantity"), 1.0)
                        mats.append({
                            "id": f"m-{uuid.uuid4().hex[:10]}",
                            "title": m.get("title") or "Material",
                            "description": m.get("description"),
                            "unitCost": f"{uc:.2f}",
                            "currency": (m.get("currency") or wf["currency"]).upper(),
                            "quantity": str(qt),
                            "cost": f"{uc * qt:.2f}",
                            "position": midx,
                        })
                    node = {
                        "id": nid,
                        "clientKey": ck,
                        "typeKey": tkey,
                        "title": item.get("title") or ck,
                        "positionX": str(item.get("positionX", "0")),
                        "positionY": str(item.get("positionY", "0")),
                        "width": item.get("width"),
                        "height": item.get("height"),
                        "estimatedQuantity": item.get("estimatedQuantity"),
                        "estimatedQuantityUnit": item.get("estimatedQuantityUnit"),
                        "plannedStartOn": item.get("plannedStartOn"),
                        "plannedEndOn": item.get("plannedEndOn"),
                        "rate": rate_obj,
                        "materials": mats,
                        "taskStatus": "NOT_STARTED",
                        "taskPriority": "NORMAL",
                        "notes": None,
                        "assignee": None,
                        "tags": [],
                    }
                    wf["nodes"] = [n for n in wf["nodes"] if n["id"] != nid] + [node]

                for link in v.get("connections", []):
                    src = key_to_id.get(link.get("from"))
                    dst = key_to_id.get(link.get("to"))
                    if not src or not dst or src == dst:
                        continue
                    wf["connections"].append({
                        "id": f"c-{uuid.uuid4().hex[:10]}",
                        "fromNodeId": src,
                        "toNodeId": dst,
                        "type": link.get("type") or "data_flow",
                        "dependency": link.get("dependency") or "CONCURRENT",
                        "scheduleConflict": None,
                    })

                self._persist_workflow(wf)
                return {
                    "data": {
                        "importWorkflow": {
                            "id": wf["id"],
                            "name": wf["name"],
                            "nodes": [{"id": n["id"]} for n in wf["nodes"]],
                            "connections": [{"id": c["id"]} for c in wf["connections"]],
                        }
                    }
                }

            if "tasks(" in q:
                items = []
                search = (v.get("search") or "").lower()
                statuses = set(v.get("statuses") or [])
                tag_names = {t.lower() for t in (v.get("tagNames") or [])}
                wf_filter = v.get("workflowId")
                mine_only = bool(v.get("assignedToMe"))
                for wf in self.workflows.values():
                    if wf_filter and wf["id"] != wf_filter:
                        continue
                    for n in wf["nodes"]:
                        nt = self._node_type_summary(n["typeKey"])
                        if nt["resourceKind"] == "ANNOTATION":
                            continue
                        if statuses and n.get("taskStatus") not in statuses:
                            continue
                        if mine_only and (not n.get("assignee") or n["assignee"]["id"] != self.user["id"]):
                            continue
                        if tag_names and not ({t["name"].lower() for t in n.get("tags", [])} & tag_names):
                            continue
                        if search and search not in (n.get("title") or "").lower() and search not in (n.get("notes") or "").lower():
                            continue
                        items.append({
                            "id": n["id"],
                            "title": n.get("title"),
                            "plannedStartOn": n.get("plannedStartOn"),
                            "plannedEndOn": n.get("plannedEndOn"),
                            "taskStatus": n.get("taskStatus", "NOT_STARTED"),
                            "taskPriority": n.get("taskPriority", "NORMAL"),
                            "type": {"key": nt["key"], "label": nt["label"], "resourceKind": nt["resourceKind"]},
                            "assignee": n.get("assignee"),
                            "tags": n.get("tags", []),
                            "workflow": {"id": wf["id"], "name": wf["name"]},
                        })
                offset = int(v.get("offset") or 0)
                limit = int(v.get("limit") or 50)
                return {"data": {"tasks": {"totalCount": len(items), "tasks": items[offset:offset + limit]}}}

            if "createTeam(" in q:
                tid = f"team-{uuid.uuid4().hex[:8]}"
                team = {
                    "id": tid,
                    "name": v.get("name") or "New Team",
                    "members": [{"user": {"id": self.user["id"], "email": self.user["email"]}, "role": "OWNER"}],
                }
                self.teams[tid] = team
                return {"data": {"createTeam": self._team_view(team)}}

            if "renameTeam(" in q:
                team = self.teams.get(v.get("teamId"))
                if not team:
                    return {"errors": [{"message": "Team not found"}]}
                team["name"] = v.get("name") or team["name"]
                return {"data": {"renameTeam": self._team_view(team)}}

            if "addTeamMember(" in q:
                team = self.teams.get(v.get("teamId"))
                if not team:
                    return {"errors": [{"message": "Team not found"}]}
                email = v.get("email") or "member@prismquanta.local"
                role = v.get("role") or "EDITOR"
                uid = f"u-{uuid.uuid4().hex[:8]}"
                team["members"].append({"user": {"id": uid, "email": email}, "role": role})
                return {"data": {"addTeamMember": self._team_view(team)}}

            if "setTeamMemberRole(" in q:
                team = self.teams.get(v.get("teamId"))
                if not team:
                    return {"errors": [{"message": "Team not found"}]}
                for m in team["members"]:
                    if m["user"]["id"] == v.get("userId"):
                        m["role"] = v.get("role") or m["role"]
                return {"data": {"setTeamMemberRole": self._team_view(team)}}

            if "removeTeamMember(" in q:
                team = self.teams.get(v.get("teamId"))
                if not team:
                    return {"errors": [{"message": "Team not found"}]}
                team["members"] = [m for m in team["members"] if m["user"]["id"] != v.get("userId")]
                return {"data": {"removeTeamMember": self._team_view(team)}}

            if "setWorkflowTeam(" in q:
                wf = self.workflows.get(v.get("workflowId"))
                if not wf:
                    return {"errors": [{"message": "Workflow not found"}]}
                wf["teamId"] = v.get("teamId")
                self._persist_workflow(wf)
                return {"data": {"setWorkflowTeam": {"id": wf["id"]}}}

            return {"errors": [{"message": "Unsupported GraphQL operation"}]}


def make_handler(state: ScratchpadState, frontend_dir: pathlib.Path):
    public_root = (frontend_dir / "public").resolve()
    src_root = (frontend_dir / "src").resolve()

    class RetinaBridgeHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *args):
            sys.stdout.write(f"[retina-bridge] {self.address_string()} - {fmt % args}\n")
            sys.stdout.flush()

        def _cors_headers(self):
            origin = self.headers.get("Origin")
            if origin and (origin.startswith("http://localhost:") or origin.startswith("http://127.0.0.1:") or origin.startswith("http://[::1]:")):
                self.send_header("Access-Control-Allow-Origin", origin)
                self.send_header("Access-Control-Allow-Credentials", "true")
                self.send_header("Access-Control-Allow-Headers", "Content-Type, Accept, Accept-Language, Authorization, X-CSRF-Token")
                self.send_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
                self.send_header("Vary", "Origin")

        def _send_json(self, status: int, payload, extra_headers=None):
            raw = json.dumps(payload).encode("utf-8")
            self.send_response(status)
            self._cors_headers()
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(raw)))
            for key, val in (extra_headers or []):
                self.send_header(key, val)
            self.end_headers()
            self.wfile.write(raw)

        def _send_bytes(self, status: int, body: bytes, content_type: str):
            self.send_response(status)
            self._cors_headers()
            self.send_header("Content-Type", content_type)
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def _read_json(self) -> dict:
            length = int(self.headers.get("Content-Length") or "0")
            if length <= 0:
                return {}
            raw = self.rfile.read(length).decode("utf-8", errors="replace")
            try:
                parsed = json.loads(raw)
                return parsed if isinstance(parsed, dict) else {}
            except json.JSONDecodeError:
                return {}

        def _session_payload(self) -> dict:
            return {
                "id": state.user["id"],
                "email": state.user["email"],
                "name": state.user["name"],
                "role": state.user["role"],
                "csrfToken": state.csrf_token,
            }

        def do_OPTIONS(self):
            self.send_response(204)
            self._cors_headers()
            self.send_header("Content-Length", "0")
            self.end_headers()

        def do_GET(self):
            parsed = urllib.parse.urlsplit(self.path)
            pathname = urllib.parse.unquote(parsed.path)
            query_params = urllib.parse.parse_qs(parsed.query)

            if pathname == "/_health":
                self._send_json(200, {
                    "status": "ok",
                    "tissdb_ok": state.store.health(),
                    "workflows": len(state.workflows),
                })
                return

            if pathname == "/session":
                with state.lock:
                    if state.signed_out:
                        self.send_response(204)
                        self._cors_headers()
                        self.send_header("Cache-Control", "no-store")
                        self.send_header("Content-Length", "0")
                        self.end_headers()
                        return
                    payload = self._session_payload()
                self._send_json(200, payload, [("Set-Cookie", "pq_session=local; Path=/; SameSite=Lax")])
                return

            if pathname == "/api/rooms":
                self._send_json(200, state.chat_rooms)
                return

            if pathname == "/api/messages":
                room_id = (query_params.get("room_id") or [""])[0]
                term = (query_params.get("search") or [""])[0].strip().lower()
                with state.lock:
                    msgs = [m for m in state.chat_messages if (not room_id or m.get("room_id") == room_id)]
                    if term:
                        msgs = [m for m in msgs if term in (m.get("message") or "").lower()]
                self._send_json(200, msgs)
                return

            self._serve_static(pathname)

        def do_POST(self):
            parsed = urllib.parse.urlsplit(self.path)
            pathname = urllib.parse.unquote(parsed.path)
            body = self._read_json()

            if pathname in ("/session", "/users"):
                with state.lock:
                    state.signed_out = False
                    if body.get("email"):
                        state.user["email"] = str(body["email"]).strip()
                    payload = self._session_payload()
                self._send_json(200, payload, [("Set-Cookie", "pq_session=local; Path=/; SameSite=Lax")])
                return

            if pathname == "/graphql":
                result = state.execute_graphql(body.get("query", ""), body.get("variables") or {})
                self._send_json(200, result)
                return

            if pathname == "/api/login":
                self._send_json(200, {
                    "user_id": state.user["id"],
                    "username": state.user["name"],
                    "token": "pq-local-chat-token",
                })
                return

            if pathname == "/api/users":
                self._send_json(200, {"user_code": "local-scratchpad"})
                return

            if pathname == "/api/messages":
                room_id = body.get("room_id") or "room-scratchpad"
                text = str(body.get("message") or "").strip()
                if not text:
                    self._send_json(400, {"detail": "Message cannot be empty"})
                    return
                msg = {
                    "id": f"msg-{uuid.uuid4().hex[:10]}",
                    "room_id": room_id,
                    "user_id": state.user["id"],
                    "username": state.user["name"],
                    "message": text,
                    "created_at": utc_now_iso(),
                }
                with state.lock:
                    state.chat_messages.append(msg)
                    state.store.put_doc("chat_messages", msg["id"], msg)
                    if room_id in ("room-lessons", "room-scratchpad"):
                        state.store.put_doc("guidance", f"chat_{msg['id']}", {
                            "id": f"chat_{msg['id']}",
                            "timestamp": msg["created_at"],
                            "project": state.project_name,
                            "category": room_id,
                            "guidance": text,
                        })
                self._send_json(201, msg)
                return

            self._send_json(404, {"error": "Not found"})

        def do_PUT(self):
            parsed = urllib.parse.urlsplit(self.path)
            pathname = urllib.parse.unquote(parsed.path)
            body = self._read_json()

            if pathname.startswith("/api/messages/"):
                msg_id = pathname.split("/api/messages/", 1)[1]
                text = str(body.get("message") or "").strip()
                with state.lock:
                    target = next((m for m in state.chat_messages if m["id"] == msg_id), None)
                    if not target:
                        self._send_json(404, {"detail": "Message not found"})
                        return
                    target["message"] = text
                    target["updated_at"] = utc_now_iso()
                    state.store.put_doc("chat_messages", target["id"], target)
                self._send_json(200, target)
                return

            self._send_json(404, {"error": "Not found"})

        def do_DELETE(self):
            parsed = urllib.parse.urlsplit(self.path)
            pathname = urllib.parse.unquote(parsed.path)

            if pathname == "/session":
                with state.lock:
                    state.signed_out = True
                self.send_response(204)
                self._cors_headers()
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return

            if pathname.startswith("/api/messages/"):
                msg_id = pathname.split("/api/messages/", 1)[1]
                with state.lock:
                    state.chat_messages = [m for m in state.chat_messages if m["id"] != msg_id]
                self.send_response(204)
                self._cors_headers()
                self.send_header("Content-Length", "0")
                self.end_headers()
                return

            self._send_json(404, {"error": "Not found"})

        def _serve_static(self, pathname: str):
            aliases = {"/": "index.html", "/chat": "chat.html"}
            if pathname.startswith("/src/"):
                root = src_root
                target = (src_root / pathname[len("/src/"):]).resolve()
            else:
                root = public_root
                rel = aliases.get(pathname, pathname.lstrip("/"))
                target = (public_root / rel).resolve()

            try:
                target.relative_to(root)
            except ValueError:
                self._send_bytes(403, b"Forbidden", "text/plain; charset=utf-8")
                return

            if not target.is_file():
                self._send_bytes(404, b"Not found", "text/plain; charset=utf-8")
                return

            data = target.read_bytes()
            ctype = CONTENT_TYPES.get(target.suffix.lower(), "application/octet-stream")
            if pathname == "/" and target.name == "index.html":
                html = data.decode("utf-8", errors="replace")
                html = html.replace("</body>", f"{AUTO_OPEN_SCRIPT}</body>")
                data = html.encode("utf-8")
            elif pathname == "/chat" and target.name == "chat.html":
                html = data.decode("utf-8", errors="replace")
                html = html.replace("</head>", f"{AUTO_CHAT_SCRIPT}</head>")
                data = html.encode("utf-8")
            self._send_bytes(200, data, ctype)

    return RetinaBridgeHandler


class IPv6LoopbackServer(ThreadingHTTPServer):
    address_family = socket.AF_INET6
    allow_reuse_address = True

    def server_bind(self):
        self.socket.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 1)
        super().server_bind()


class IPv4LoopbackServer(ThreadingHTTPServer):
    address_family = socket.AF_INET
    allow_reuse_address = True


def main() -> int:
    parser = argparse.ArgumentParser(description="Dual-stack local Retina scratchpad server backed by TissDB.")
    parser.add_argument("--port", type=int, default=4173, help="Local port for Retina UI and GraphQL API")
    parser.add_argument("--frontend-dir", required=True, help="Path to quanta_retina/app/frontend")
    parser.add_argument("--catalog-yml", default="", help="Optional path to quanta_retina/app/backend/db/catalog.yml")
    parser.add_argument("--dev-home", required=True, help="Monitored dev state directory")
    parser.add_argument("--project-name", default="prismquanta", help="Active project name")
    parser.add_argument("--tissdb-url", default="http://127.0.0.1:9876", help="TissDB base URL")
    parser.add_argument("--tissdb-db", default="knowledge_base", help="TissDB database name")
    parser.add_argument("--tissdb-token", default="static_test_token", help="TissDB bearer token")
    args = parser.parse_args()

    frontend_dir = pathlib.Path(args.frontend_dir).resolve()
    if not (frontend_dir / "public" / "index.html").is_file():
        sys.stderr.write(f"ERROR: Retina frontend index.html not found under {frontend_dir}\n")
        return 1

    catalog_path = pathlib.Path(args.catalog_yml).resolve() if args.catalog_yml else (frontend_dir.parent / "backend" / "db" / "catalog.yml")
    dev_home = pathlib.Path(args.dev_home).resolve()
    store = TissDbStore(args.tissdb_url, args.tissdb_db, args.tissdb_token)
    state = ScratchpadState(store, catalog_path, dev_home, args.project_name, frontend_dir)
    handler = make_handler(state, frontend_dir)

    servers = []
    threads = []

    srv_v4 = IPv4LoopbackServer(("127.0.0.1", args.port), handler)
    servers.append(srv_v4)
    t4 = threading.Thread(target=srv_v4.serve_forever, daemon=True)
    t4.start()
    threads.append(t4)

    ipv6_bound = False
    try:
        srv_v6 = IPv6LoopbackServer(("::1", args.port), handler)
        servers.append(srv_v6)
        t6 = threading.Thread(target=srv_v6.serve_forever, daemon=True)
        t6.start()
        threads.append(t6)
        ipv6_bound = True
    except OSError as exc:
        sys.stderr.write(f"[retina-bridge] IPv6 ::1 bind skipped: {exc}\n")

    sys.stdout.write(
        f"Retina TissDB scratchpad listening on http://localhost:{args.port} and http://127.0.0.1:{args.port} "
        f"(IPv4=on, IPv6={'on' if ipv6_bound else 'off'}, TissDB={args.tissdb_url}/{args.tissdb_db})\n"
    )
    sys.stdout.flush()

    try:
        while True:
            for t in threads:
                t.join(timeout=1.0)
    except KeyboardInterrupt:
        pass
    finally:
        for srv in servers:
            srv.shutdown()
            srv.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
