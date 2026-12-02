"""Evidence-based capability inventory and deterministic work prioritization.

Scores rank engineering work; they are not compatibility percentages. Source
implementation status and validation context intentionally remain separate.
"""

from __future__ import annotations

import json
import math
from pathlib import Path


STATES = (
    "missing", "declared-only", "stubbed", "partially-implemented", "compiles",
    "links", "runtime-tested", "behavior-validated", "integration-validated",
    "performance-qualified",
)
FACTORS = ("audio_importance", "startup_importance", "documentation",
           "test_readiness", "regression_risk", "complexity")
VALIDATION_CONTEXTS = {
    "compiles": {"linux-host", "macho-compile"},
    "links": {"linux-host", "macho-link"},
    "runtime-tested": {"linux-host", "maclinx-guest", "hardware"},
    "behavior-validated": {"linux-host", "maclinx-guest", "hardware"},
    "integration-validated": {"linux-host", "maclinx-guest", "hardware"},
    "performance-qualified": {"linux-host", "maclinx-guest", "hardware"},
}


def validate(document: dict, root: Path | None = None) -> list[str]:
    """Return actionable schema/graph errors without executing inventory content."""
    errors = []
    if (not isinstance(document, dict) or type(document.get("schema_version")) is not int
            or document["schema_version"] != 1):
        return ["expected an object with schema_version 1"]
    entries = document.get("capabilities")
    if not isinstance(entries, list):
        return ["capabilities must be a list"]
    by_id = {}
    for index, entry in enumerate(entries):
        where = f"capabilities[{index}]"
        if not isinstance(entry, dict):
            errors.append(f"{where}: expected object")
            continue
        identifier = entry.get("id")
        if not isinstance(identifier, str) or not identifier:
            errors.append(f"{where}: id must be a nonempty string")
            continue
        if identifier in by_id:
            errors.append(f"{where}: duplicate id {identifier}")
        by_id[identifier] = entry
        for field in ("framework", "subsystem", "strategy"):
            if not isinstance(entry.get(field), str) or not entry[field].strip():
                errors.append(f"{identifier}: {field} must be nonempty text")
        if entry.get("status") not in STATES:
            errors.append(f"{identifier}: unknown capability status")
        for field in ("dependencies", "existing_tests", "missing_tests", "validation"):
            if not isinstance(entry.get(field), list):
                errors.append(f"{identifier}: {field} must be a list")
            elif field != "validation" and any(not isinstance(value, str) or not value for value in entry[field]):
                errors.append(f"{identifier}: {field} entries must be nonempty strings")
        factors = entry.get("priority", {})
        for field in FACTORS:
            value = factors.get(field) if isinstance(factors, dict) else None
            if type(value) is not int or not 0 <= value <= 5:
                errors.append(f"{identifier}: priority.{field} must be an integer 0..5")
        evidence = entry.get("evidence")
        if not isinstance(evidence, list) or not evidence:
            errors.append(f"{identifier}: at least one evidence item is required")
            continue
        for item in evidence:
            if not isinstance(item, dict) or not isinstance(item.get("detail"), str) or not item["detail"].strip():
                errors.append(f"{identifier}: evidence needs a detail")
                continue
            if item.get("kind") not in ("source-inspection", "build", "test", "documentation"):
                errors.append(f"{identifier}: unknown evidence kind")
            path = item.get("path")
            if not isinstance(path, str) or not path or Path(path).is_absolute() or ".." in Path(path).parts:
                errors.append(f"{identifier}: evidence path must be repository relative")
            elif root is not None and not (root / path).exists():
                errors.append(f"{identifier}: missing evidence path {path}; initialize its pinned submodule if needed")
        validation = entry.get("validation", [])
        for item in validation if isinstance(validation, list) else []:
            if (not isinstance(item, dict) or not isinstance(item.get("state"), str)
                    or item["state"] not in VALIDATION_CONTEXTS):
                errors.append(f"{identifier}: invalid validation state")
                continue
            if (not isinstance(item.get("context"), str)
                    or item["context"] not in VALIDATION_CONTEXTS[item["state"]]):
                errors.append(f"{identifier}: validation needs a compatible execution context")
            if any(not isinstance(item.get(field), str) or not item[field].strip() for field in ("command", "evidence")):
                errors.append(f"{identifier}: validation needs nonempty command and evidence text")
            if item["state"] == "performance-qualified":
                measurements = item.get("measurements")
                if not isinstance(item.get("conditions"), str) or not item["conditions"].strip():
                    errors.append(f"{identifier}: performance qualification requires measurement conditions")
                if not isinstance(measurements, list) or not measurements:
                    errors.append(f"{identifier}: performance qualification requires measurements")
                else:
                    for measurement in measurements:
                        if (not isinstance(measurement, dict)
                                or not isinstance(measurement.get("name"), str) or not measurement["name"]
                                or not isinstance(measurement.get("unit"), str) or not measurement["unit"]
                                or type(measurement.get("value")) not in (int, float)
                                or (type(measurement["value"]) is float and not math.isfinite(measurement["value"]))):
                            errors.append(f"{identifier}: performance measurements need a name, finite value and unit")
        if isinstance(entry.get("status"), str) and entry["status"] in VALIDATION_CONTEXTS:
            if not isinstance(validation, list) or not any(
                    isinstance(item, dict) and item.get("state") == entry["status"] for item in validation):
                errors.append(f"{identifier}: status requires matching contextual validation evidence")
    for identifier, entry in by_id.items():
        for dependency in entry.get("dependencies", []) if isinstance(entry.get("dependencies"), list) else []:
            if not isinstance(dependency, str) or dependency not in by_id:
                errors.append(f"{identifier}: unknown dependency {dependency!r}")
    if not errors:
        # Iterative traversal supports deep valid graphs without recursion limits.
        dependencies = {identifier: set(entry["dependencies"]) for identifier, entry in by_id.items()}
        remaining = {identifier: len(values) for identifier, values in dependencies.items()}
        consumers = {identifier: set() for identifier in by_id}
        for identifier, values in dependencies.items():
            for dependency in values:
                consumers[dependency].add(identifier)
        ready = [identifier for identifier, count in remaining.items() if not count]
        visited = 0
        while ready:
            identifier = ready.pop()
            visited += 1
            for consumer in consumers[identifier]:
                remaining[consumer] -= 1
                if remaining[consumer] == 0:
                    ready.append(consumer)
        if visited != len(by_id):
            errors.append("dependency cycle: " + ", ".join(sorted(key for key, count in remaining.items() if count)))
    return errors


def load(path: Path, root: Path | None = None) -> dict:
    document = json.loads(path.read_text(encoding="utf-8"))
    errors = validate(document, root)
    if errors:
        raise ValueError("; ".join(errors))
    return document


def prioritize(document: dict) -> list[dict]:
    """Rank declared work using transitive dependents and documented ordinal factors."""
    errors = validate(document)
    if errors:
        raise ValueError("; ".join(errors))
    entries = {entry["id"]: entry for entry in document["capabilities"]}
    reverse = {identifier: set() for identifier in entries}
    for identifier, entry in entries.items():
        for dependency in entry["dependencies"]:
            reverse[dependency].add(identifier)

    def descendants(identifier):
        seen, pending = set(), list(reverse[identifier])
        while pending:
            dependent = pending.pop()
            if dependent not in seen:
                seen.add(dependent)
                pending.extend(reverse[dependent])
        return seen

    ranked = []
    for identifier, entry in entries.items():
        factors = entry["priority"]
        dependent_ids = sorted(descendants(identifier))
        # The maturity term favors existing, testable work over broad scaffolding.
        maturity = {"missing": 0, "declared-only": 1, "stubbed": 1,
                    "partially-implemented": 3}.get(entry["status"], 4)
        benefit = (3 * len(dependent_ids) + 4 * factors["audio_importance"]
                   + 4 * factors["startup_importance"] + 2 * factors["documentation"]
                   + 2 * factors["test_readiness"] + maturity)
        cost = 1 + factors["complexity"] + factors["regression_risk"]
        ranked.append({"id": identifier, "framework": entry["framework"],
                       "subsystem": entry["subsystem"], "status": entry["status"],
                       "score": round(benefit / cost, 4), "benefit": benefit, "cost": cost,
                       "transitive_dependents": dependent_ids,
                       "strategy": entry["strategy"], "factors": factors})
    return sorted(ranked, key=lambda item: (-item["score"], item["id"]))


def compare(before: dict, after: dict) -> dict:
    """Compare evidence records without assuming that a changed status is progress."""
    for document in (before, after):
        errors = validate(document)
        if errors:
            raise ValueError("; ".join(errors))
    old = {entry["id"]: entry for entry in before["capabilities"]}
    new = {entry["id"]: entry for entry in after["capabilities"]}
    return {
        "added": sorted(new.keys() - old.keys()),
        "removed": sorted(old.keys() - new.keys()),
        "changed": [{"id": identifier,
                     "fields": [key for key in sorted(set(old[identifier]) | set(new[identifier]))
                                if old[identifier].get(key) != new[identifier].get(key)]}
                    for identifier in sorted(old.keys() & new.keys())
                    if old[identifier] != new[identifier]],
        "interpretation": "Evidence changes require review; symbol or status changes alone do not establish compatibility.",
    }
