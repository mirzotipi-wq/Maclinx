# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline diagnostics for logs captured from original compatibility probes.

``analyze_events(text)`` returns a JSON-serializable report. Recognition confidence
describes the diagnostic format, never the cause of a crash or API compatibility.
Unrecognized lines are not successes. No process is started or instrumented.

Known text formats are based on this tree's dyld, Objective-C runtime and stub
messages. Synthetic probes may additionally write one JSON object per line after
the exact prefix ``MACLINX_EVENT ``. Version 1 accepts these records:

* framework_init: framework (string), duration_ns (nonnegative integer).
* framework_init_begin/end: framework, span_id (string), timestamp_ns (integer).
  Matching uses framework, span_id, process_id and thread_id. Both timestamps
  must come from the same monotonic clock; incomplete spans prove no failure.
* thread_start/exit: thread_id (nonnegative integer or string), optional name.
* objc_class: name (string), registered (boolean).
* objc_selector: class and selector (strings), available (boolean).
* timeout: scope (string), optional timeout_ns (nonnegative integer).

All records require integer ``version: 1`` and a string ``event``. process_id and
thread_id are optional on other records; they are opaque identifiers, not proof
of process/thread liveness. Invalid records become parser warnings. Durations
and introspection results are reported by the input, not independently measured.

``compare_events(before, after)`` compares semantic fingerprints and occurrence
counts. Its ``resolved`` list means absent from the later log, not proven fixed.
Identifiers, addresses, line numbers and elapsed times do not affect fingerprints.
Imported reports are checked against the event schema and their fingerprints
are recomputed; stale fingerprints are errors, not trusted grouping keys.

Public references (contracts only; no external implementation copied):
https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/DynamicLibraries/100-Articles/LoggingDynamicLoaderEvents.html
https://man7.org/linux/man-pages/man7/signal.7.html
"""

from __future__ import annotations

from collections import Counter
import hashlib
import json
import re
from typing import Any


SCHEMA_VERSION = 1
EVENT_PREFIX = "MACLINX_EVENT "
_MAX_RECORD_LENGTH = 65536
_DYLD_PREFIX = r"(?:dyld(?:\[\d+\])?:\s*)?"
_LOAD_ERROR = re.compile(
    r"^" + _DYLD_PREFIX
    + r"(?:lazy symbol binding failed:\s*)?(Library not loaded|Symbol not found):\s*(\S.*)$"
)
_LOAD_CONTEXT = re.compile(r"^\s+(Referenced from|Expected in|Reason):\s*(.*)$")
_SELECTOR = re.compile(
    r"(?P<dispatch>[+-])\[(?P<class>[^\s\[\]]+) (?P<selector>[^\s\[\]]+)\]: "
    r"unrecognized selector sent to (?:instance|class)\b"
)
_MISSING_CLASS = re.compile(r"^objc\[\d+\]:\s*class [`']([^`']+)' not linked into application\b")
_DUPLICATE_CLASS = re.compile(r"^objc\[\d+\]:\s*Class (\S+) is implemented in both (.+)$")
_C_STUB = re.compile(
    r"^(?:(?P<framework>CoreAudio|AudioToolbox) )?STUB:\s*"
    r"(?P<symbol>[A-Za-z_][A-Za-z_0-9]*) called(?:\s*$|\s*\(.*\)$)"
)
_OBJC_STUB = re.compile(r"(?:^|\s)Stub called:\s*(\S+) in ([A-Za-z_][A-Za-z_0-9.]*)\s*$")
_IPC_ERROR = re.compile(
    r"(?:^|[ :])(?P<operation>mach_msg(?:_overwrite|_trap|2_trap)?)"
    r"(?:\(\))?\s+(?:failed(?: with)?|error)\s*[:=]?\s*(?P<result>\S.*)$",
    re.IGNORECASE,
)
_THREAD_ERROR = re.compile(
    r"(?:^|[ :])(?P<operation>pthread_(?:create|join|detach))"
    r"(?:\(\))?\s+(?:failed(?: with)?|error)\s*[:=]?\s*(?P<result>\S.*)$",
    re.IGNORECASE,
)
_TIMEOUT = re.compile(
    r"^(?:timeout|watchdog):\s*(?:timed out(?: after .+)?|"
    r"command .+ timed out(?: after .+)?|sending signal \S+ to command .+)$",
    re.IGNORECASE,
)
_SIGNAL = re.compile(r"^(?:Process |process )?(?:terminated|killed) by signal (SIG[A-Z0-9]+|\d+)(?:\s.*)?$")
_EXCEPTION = re.compile(r"^Exception Type:\s*(EXC_[A-Z_]+)(?:\s+\((SIG[A-Z0-9]+)\))?\s*$")
_SHELL_CRASH = re.compile(
    r"^(?:[^\n]*:\s*line \d+:\s*\d+\s+)?"
    r"(Segmentation fault|Aborted|Bus error|Illegal instruction|Floating point exception)"
    r"(?:\s+\(core dumped\))?(?:\s{2,}.*)?$"
)
_SIGNAL_NAMES = {
    "Segmentation fault": "SIGSEGV", "Aborted": "SIGABRT", "Bus error": "SIGBUS",
    "Illegal instruction": "SIGILL", "Floating point exception": "SIGFPE",
}
_INIT_LOG = re.compile(r"^dyld(?:\[\d+\])?:\s*calling initializer function (?:0x)?[0-9a-fA-F]+ in (.+)$")
_VOLATILE_KEYS = {"duration_ns", "timestamp_ns", "process_id", "thread_id", "span_id"}
_IDS = {"process_id", "thread_id"}
_LOAD_FIELDS = {"referenced_from", "expected_in", "reason"}
# Required fields followed by optional fields. Version 1 event details are flat:
# reject arbitrary nested data and fields whose meaning has not been defined.
_DETAIL_FIELDS = {
    "loader.missing_library": ({"library"}, _LOAD_FIELDS),
    "loader.missing_symbol": ({"symbol"}, _LOAD_FIELDS | {"objc_class"}),
    "objc.unrecognized_selector": ({"dispatch", "class", "selector"}, set()),
    "objc.class_unavailable": ({"class"}, set()),
    "objc.duplicate_class": ({"class"}, set()),
    "objc.class_registration": ({"class", "registered"}, _IDS),
    "objc.selector_availability": ({"class", "selector", "available"}, _IDS),
    "stub.invocation": (set(), {"symbol", "framework", "class", "selector"}),
    "mach.ipc_error": ({"operation", "result"}, set()),
    "thread.operation_error": ({"operation", "result"}, set()),
    "thread.lifecycle": ({"action", "thread_id"}, {"name", "process_id"}),
    "execution.timeout": ({"interpretation", "deadlock_proven"}, _IDS | {"scope", "timeout_ns"}),
    "crash.signal": (set(), {"signal", "signal_number"}),
    "crash.exception": ({"exception"}, {"signal"}),
    "framework.initializer_called": ({"image"}, set()),
    "framework.initialization": ({"framework", "duration_ns", "timing_source"}, _IDS | {"span_id", "timestamp_ns"}),
    "framework.initialization_end": ({"framework", "span_id", "timestamp_ns", "matching_begin_observed"}, _IDS),
    "framework.initialization_incomplete": ({"framework", "span_id", "timestamp_ns", "completion_observed"}, _IDS),
    "parser.invalid_record": ({"reason"}, set()),
}


def _identity(details: dict[str, Any]) -> dict[str, Any]:
    """Exclude known volatile fields; hexadecimal return codes remain semantic.

    Text recognizers extract class/selector/image names without pointer fields.
    Do not strip arbitrary hexadecimal strings: they may be Mach error codes or
    parts of actual filenames/symbols, rather than process-specific addresses.
    """
    return {key: value for key, value in details.items() if key not in _VOLATILE_KEYS}


def _fingerprint(category: str, details: dict[str, Any]) -> str:
    identity = json.dumps([category, _identity(details)], sort_keys=True, separators=(",", ":"))
    return "event-v1-" + hashlib.sha256(identity.encode("utf-8")).hexdigest()[:24]


def _event(category: str, severity: str, details: dict[str, Any], evidence: list[dict[str, Any]],
           confidence: str = "high") -> dict[str, Any]:
    return {
        "category": category,
        "severity": severity,
        "confidence": confidence,
        "validation_confidence": "not_assessed",
        "details": details,
        "evidence": evidence,
        "fingerprint": _fingerprint(category, details),
    }


def _nonnegative(record: dict[str, Any], key: str) -> int:
    value = record.get(key)
    if type(value) is not int or value < 0:
        raise ValueError(f"{key} must be a nonnegative integer")
    return value


def _text(record: dict[str, Any], key: str) -> str:
    value = record.get(key)
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"{key} must be a nonempty string")
    return value


def _boolean(record: dict[str, Any], key: str) -> bool:
    value = record.get(key)
    if type(value) is not bool:
        raise ValueError(f"{key} must be a boolean")
    return value


def _identifier(record: dict[str, Any], key: str, required: bool = False) -> Any:
    if key not in record and not required:
        return None
    value = record.get(key)
    if (type(value) is int and value >= 0) or (isinstance(value, str) and value.strip()):
        return value
    raise ValueError(f"{key} must be a nonnegative integer or nonempty string")


def _unique_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate JSON field")
        result[key] = value
    return result


def _invalid_constant(value: str) -> None:
    raise ValueError("non-finite JSON number")


def _structured(payload: str, evidence: list[dict[str, Any]],
                pending: dict[tuple[Any, ...], tuple[dict[str, Any], list[dict[str, Any]]]]) -> list[dict[str, Any]]:
    """Validate before changing pending state, so bad input cannot corrupt spans."""
    if len(payload) > _MAX_RECORD_LENGTH:
        raise ValueError("record exceeds 65536 characters")
    record = json.loads(payload, object_pairs_hook=_unique_object, parse_constant=_invalid_constant)
    if not isinstance(record, dict):
        raise ValueError("record must be a JSON object")
    if type(record.get("version")) is not int or record["version"] != SCHEMA_VERSION:
        raise ValueError("unsupported or missing record version")
    kind = _text(record, "event")
    ids = {key: _identifier(record, key) for key in ("process_id", "thread_id") if key in record}
    if kind in ("framework_init", "framework_init_begin", "framework_init_end"):
        details = {"framework": _text(record, "framework"), **ids}
        if kind == "framework_init":
            details["duration_ns"] = _nonnegative(record, "duration_ns")
            details["timing_source"] = "probe_reported"
            return [_event("framework.initialization", "info", details, evidence)]
        details["span_id"] = _text(record, "span_id")
        details["timestamp_ns"] = _nonnegative(record, "timestamp_ns")
        key = (details["framework"], details["span_id"], ids.get("process_id"), ids.get("thread_id"))
        if kind == "framework_init_begin":
            if key in pending:
                raise ValueError("duplicate initialization begin for active span")
            pending[key] = (details, evidence)
            return []
        if key not in pending:
            details["matching_begin_observed"] = False
            return [_event("framework.initialization_end", "info", details, evidence)]
        start, start_evidence = pending[key]
        if details["timestamp_ns"] < start["timestamp_ns"]:
            raise ValueError("initialization timestamp precedes matching begin")
        del pending[key]
        details["duration_ns"] = details["timestamp_ns"] - start["timestamp_ns"]
        details["timing_source"] = "probe_monotonic_timestamps"
        return [_event("framework.initialization", "info", details, start_evidence + evidence)]
    if kind in ("thread_start", "thread_exit"):
        details = {**ids, "thread_id": _identifier(record, "thread_id", required=True),
                   "action": kind.removeprefix("thread_")}
        if "name" in record:
            details["name"] = _text(record, "name")
        return [_event("thread.lifecycle", "info", details, evidence)]
    if kind == "objc_class":
        registered = _boolean(record, "registered")
        details = {"class": _text(record, "name"), "registered": registered, **ids}
        return [_event("objc.class_registration", "info" if registered else "error", details, evidence)]
    if kind == "objc_selector":
        available = _boolean(record, "available")
        details = {"class": _text(record, "class"), "selector": _text(record, "selector"),
                   "available": available, **ids}
        return [_event("objc.selector_availability", "info" if available else "error", details, evidence)]
    if kind == "timeout":
        details = {"scope": _text(record, "scope"), "interpretation": "possible_hang",
                   "deadlock_proven": False, **ids}
        if "timeout_ns" in record:
            details["timeout_ns"] = _nonnegative(record, "timeout_ns")
        return [_event("execution.timeout", "warning", details, evidence)]
    raise ValueError("unknown event kind")


def analyze_events(text: str) -> dict[str, Any]:
    """Recognize evidence in captured text; return no execution/compatibility claim.

    Evidence uses one-based line numbers and the original line contents. Known
    dyld continuation lines belong to one event. Every other recognized line is
    an independent observation. Incomplete input is accepted and remains explicit.
    """
    if not isinstance(text, str):
        raise TypeError("text must be a string")
    lines = text.splitlines()
    events: list[dict[str, Any]] = []
    pending: dict[tuple[Any, ...], tuple[dict[str, Any], list[dict[str, Any]]]] = {}
    index = 0
    while index < len(lines):
        raw = lines[index]
        line = raw.strip()
        evidence = [{"line": index + 1, "text": raw}]
        index += 1
        if raw.startswith(EVENT_PREFIX):
            try:
                events.extend(_structured(raw[len(EVENT_PREFIX):], evidence, pending))
            except (ValueError, RecursionError) as error:
                # JSON parser offsets vary; give malformed JSON a stable reason.
                reason = "invalid JSON" if isinstance(error, (json.JSONDecodeError, RecursionError)) else str(error)
                events.append(_event("parser.invalid_record", "warning", {"reason": reason}, evidence))
            continue
        match = _LOAD_ERROR.match(line)
        if match:
            library = match[1] == "Library not loaded"
            details = {"library" if library else "symbol": match[2]}
            while index < len(lines):
                continuation = _LOAD_CONTEXT.match(lines[index])
                if not continuation:
                    break
                field = continuation[1].lower().replace(" ", "_")
                details[field] = continuation[2]
                evidence.append({"line": index + 1, "text": lines[index]})
                index += 1
            symbol = details.get("symbol", "")
            if symbol.startswith("_OBJC_CLASS_$_"):
                details["objc_class"] = symbol[len("_OBJC_CLASS_$_"):]
            events.append(_event("loader.missing_library" if library else "loader.missing_symbol",
                                 "error", details, evidence))
            continue
        match = _SELECTOR.search(line)
        if match:
            events.append(_event("objc.unrecognized_selector", "error", match.groupdict(), evidence))
            continue
        match = _MISSING_CLASS.match(line)
        if match:
            events.append(_event("objc.class_unavailable", "error", {"class": match[1]}, evidence))
            continue
        match = _DUPLICATE_CLASS.match(line)
        if match:
            events.append(_event("objc.duplicate_class", "warning", {"class": match[1]}, evidence))
            continue
        match = _C_STUB.match(line)
        if match:
            details = {key: value for key, value in match.groupdict().items() if value is not None}
            events.append(_event("stub.invocation", "warning", details, evidence))
            continue
        match = _OBJC_STUB.search(line)
        if match:
            events.append(_event("stub.invocation", "warning", {"selector": match[1], "class": match[2]}, evidence))
            continue
        match = _IPC_ERROR.search(line)
        if match:
            events.append(_event("mach.ipc_error", "error", match.groupdict(), evidence, "medium"))
            continue
        match = _THREAD_ERROR.search(line)
        if match:
            events.append(_event("thread.operation_error", "error", match.groupdict(), evidence, "medium"))
            continue
        if _TIMEOUT.match(line):
            events.append(_event("execution.timeout", "warning",
                                 {"interpretation": "possible_hang", "deadlock_proven": False}, evidence))
            continue
        match = _SIGNAL.match(line)
        if match:
            # Signal numbers vary by OS/architecture: do not decode a bare number.
            key = "signal" if match[1].startswith("SIG") else "signal_number"
            events.append(_event("crash.signal", "error", {key: match[1]}, evidence))
            continue
        match = _EXCEPTION.match(line)
        if match:
            details = {"exception": match[1]}
            if match[2]:
                details["signal"] = match[2]
            events.append(_event("crash.exception", "error", details, evidence))
            continue
        match = _SHELL_CRASH.match(line)
        if match:
            events.append(_event("crash.signal", "error", {"signal": _SIGNAL_NAMES[match[1]]}, evidence))
            continue
        match = _INIT_LOG.match(line)
        if match:
            events.append(_event("framework.initializer_called", "info", {"image": match[1]}, evidence))

    for details, evidence in pending.values():
        events.append(_event("framework.initialization_incomplete", "info",
                             {**details, "completion_observed": False}, evidence))
    events.sort(key=lambda event: event["evidence"][0]["line"])
    counts = Counter(event["category"] for event in events)
    return {
        "schema_version": SCHEMA_VERSION,
        "analysis_kind": "captured_log",
        "line_count": len(lines),
        "events": events,
        "summary": {"total_events": len(events), "categories": dict(sorted(counts.items()))},
        "confidence_scope": "diagnostic recognition; runtime behavior and root causes are not validated",
        "behavioral_validation": "not_performed",
    }


def _checked_fingerprint(event: Any) -> str:
    """Validate the version 1 event shape, then verify its canonical identity."""
    if not isinstance(event, dict) or not isinstance(event.get("category"), str):
        raise ValueError("report has an invalid event")
    category, details = event["category"], event.get("details")
    if category not in _DETAIL_FIELDS or not isinstance(details, dict):
        raise ValueError("report has an unknown category or invalid event details")
    required, optional = _DETAIL_FIELDS[category]
    if not required <= details.keys() or details.keys() - (required | optional):
        raise ValueError("event details have missing or unknown fields")
    for key, value in details.items():
        if key in _IDS:
            _identifier(details, key, required=True)
        elif key in {"duration_ns", "timestamp_ns", "timeout_ns"}:
            _nonnegative(details, key)
        elif key in {"registered", "available", "matching_begin_observed", "completion_observed", "deadlock_proven"}:
            _boolean(details, key)
        elif not isinstance(value, str) or (key not in _LOAD_FIELDS and not value.strip()):
            raise ValueError(f"event detail {key} must be text")
    for key, allowed in {
        "action": {"start", "exit"}, "dispatch": {"+", "-"},
        "timing_source": {"probe_reported", "probe_monotonic_timestamps"},
        "interpretation": {"possible_hang"},
    }.items():
        if key in details and details[key] not in allowed:
            raise ValueError(f"invalid event detail {key}")
    for key in ("matching_begin_observed", "completion_observed", "deadlock_proven"):
        if key in details and details[key] is not False:
            raise ValueError(f"event detail {key} contradicts the observation category")
    if category == "crash.signal" and len(details) != 1:
        raise ValueError("signal event requires exactly one signal representation")
    if category == "stub.invocation":
        fields = details.keys()
        if not (fields == {"symbol"} or fields == {"framework", "symbol"}
                or fields == {"class", "selector"}):
            raise ValueError("stub event requires a symbol or a class and selector")
        if "framework" in details and details["framework"] not in {"CoreAudio", "AudioToolbox"}:
            raise ValueError("unsupported framework-prefixed stub event")
    if (event.get("severity") not in ("info", "warning", "error")
            or event.get("confidence") not in ("low", "medium", "high")
            or event.get("validation_confidence") != "not_assessed"):
        raise ValueError("event has invalid severity or confidence")
    evidence = event.get("evidence")
    if not isinstance(evidence, list) or not evidence:
        raise ValueError("event requires line evidence")
    for item in evidence:
        if (not isinstance(item, dict) or type(item.get("line")) is not int or item["line"] < 1
                or not isinstance(item.get("text"), str)):
            raise ValueError("event has invalid line evidence")
    canonical = _fingerprint(category, details)
    if event.get("fingerprint") != canonical:
        raise ValueError("event fingerprint does not match its category and details")
    return canonical


def compare_events(before_report: dict[str, Any], after_report: dict[str, Any]) -> dict[str, Any]:
    """Compare observations, not fixes; absence may reflect incomplete/different logs."""
    def collect(report: dict[str, Any]) -> tuple[Counter[str], dict[str, dict[str, Any]]]:
        if (not isinstance(report, dict) or type(report.get("schema_version")) is not int
                or report["schema_version"] != SCHEMA_VERSION
                or report.get("analysis_kind") != "captured_log" or not isinstance(report.get("events"), list)):
            raise ValueError("expected a version 1 captured_log report")
        counts: Counter[str] = Counter()
        examples: dict[str, dict[str, Any]] = {}
        for event in report["events"]:
            key = _checked_fingerprint(event)
            counts[key] += 1
            examples.setdefault(key, event)
        return counts, examples

    before, old_examples = collect(before_report)
    after, new_examples = collect(after_report)
    changes: dict[str, list[dict[str, Any]]] = {"newly_observed": [], "resolved": [], "persistent": []}
    for key in sorted(before.keys() | after.keys()):
        group = "newly_observed" if key not in before else "resolved" if key not in after else "persistent"
        event = new_examples.get(key, old_examples.get(key))
        changes[group].append({
            "fingerprint": key,
            "category": event["category"],
            "before_count": before[key],
            "after_count": after[key],
            "occurrence_delta": after[key] - before[key],
            "presence": "not_observed_after" if group == "resolved" else group,
            "validation_confidence": "not_assessed",
            "example": event,
        })
    return {
        "schema_version": SCHEMA_VERSION,
        "comparison_kind": "captured_log_observations",
        **changes,
        "resolved_meaning": "not observed in the later log; a behavioral fix is not established",
        "behavioral_validation": "not_performed",
    }
