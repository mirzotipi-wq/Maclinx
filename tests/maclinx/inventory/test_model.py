import copy
import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("maclinx_inventory", ROOT / "tools/compatibility/inventory/model.py")
model = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(model)
compare, prioritize, validate = model.compare, model.prioritize, model.validate


def capability(identifier, dependencies=()):
    return {"id": identifier, "framework": "Synthetic", "subsystem": identifier,
            "status": "partially-implemented", "dependencies": list(dependencies),
            "evidence": [{"kind": "source-inspection", "path": "AGENTS.md", "detail": "fixture"}],
            "existing_tests": [], "missing_tests": [], "validation": [], "strategy": "exercise contract",
            "priority": dict(audio_importance=3, startup_importance=3, documentation=4,
                             test_readiness=4, regression_risk=2, complexity=2)}


class InventoryTests(unittest.TestCase):
    def setUp(self):
        self.doc = {"schema_version": 1, "capabilities": [capability("runtime"),
                    capability("audio", ["runtime"]), capability("studio", ["runtime", "audio"])]}

    def test_valid_diamond_counts_dependents_once(self):
        self.assertEqual(validate(self.doc, ROOT), [])
        ranked = prioritize(self.doc)
        self.assertEqual(ranked[0]["id"], "runtime")
        self.assertEqual(ranked[0]["transitive_dependents"], ["audio", "studio"])

    def test_cycle_and_unknown_dependency_rejected(self):
        self.doc["capabilities"][0]["dependencies"] = ["studio"]
        self.assertTrue(any("cycle" in error for error in validate(self.doc)))
        self.doc["capabilities"][0]["dependencies"] = ["absent"]
        self.assertTrue(any("unknown dependency" in error for error in validate(self.doc)))

    def test_duplicate_id_and_invalid_factors(self):
        self.doc["capabilities"].append(capability("runtime"))
        self.assertTrue(any("duplicate" in error for error in validate(self.doc)))
        self.doc["capabilities"][-1]["priority"]["complexity"] = True
        self.assertTrue(any("complexity" in error for error in validate(self.doc)))

    def test_validation_requires_context_and_evidence(self):
        self.doc["capabilities"][0]["validation"] = [{"state": "runtime-tested"}]
        self.assertTrue(any("execution context" in error for error in validate(self.doc)))

    def test_path_traversal_and_absent_sources(self):
        self.doc["capabilities"][0]["evidence"][0]["path"] = "../external"
        self.assertTrue(any("relative" in error for error in validate(self.doc, ROOT)))
        self.doc["capabilities"][0]["evidence"][0]["path"] = "not-present"
        self.assertTrue(any("missing evidence" in error for error in validate(self.doc, ROOT)))

    def test_diff_does_not_upgrade_host_evidence_to_guest(self):
        after = copy.deepcopy(self.doc)
        after["capabilities"][0]["validation"] = [{"state": "behavior-validated", "context": "linux-host",
                                                   "command": "cc fixture.c", "evidence": "test output"}]
        delta = compare(self.doc, after)
        self.assertEqual(delta["changed"], [{"id": "runtime", "fields": ["validation"]}])
        self.assertEqual(after["capabilities"][0]["status"], "partially-implemented")

    def test_risk_penalty_and_stable_ties(self):
        self.doc["capabilities"] = [capability("b"), capability("a")]
        self.assertEqual([entry["id"] for entry in prioritize(self.doc)], ["a", "b"])
        self.doc["capabilities"][1]["priority"]["regression_risk"] = 5
        self.assertEqual(prioritize(self.doc)[0]["id"], "b")

    def test_malformed_optional_containers_report_errors(self):
        self.doc["capabilities"][0]["validation"] = None
        self.assertTrue(any("validation" in error for error in validate(self.doc)))

    def test_unhashable_status_state_and_context_report_errors(self):
        entry = self.doc["capabilities"][0]
        for value in ([], {}):
            entry["status"] = value
            self.assertTrue(any("status" in error for error in validate(self.doc)))
            entry["status"] = "partially-implemented"
            entry["validation"] = [{"state": value}]
            self.assertTrue(any("state" in error for error in validate(self.doc)))
            entry["validation"] = [{"state": "compiles", "context": value}]
            self.assertTrue(any("context" in error for error in validate(self.doc)))
            entry["validation"] = []

    def test_schema_version_requires_integer(self):
        for value in (True, 1.0, "1"):
            self.doc["schema_version"] = value
            self.assertTrue(validate(self.doc))

    def test_validation_stage_cannot_be_claimed_from_source(self):
        entry = self.doc["capabilities"][0]
        for state in model.VALIDATION_CONTEXTS:
            entry["status"] = state
            self.assertTrue(any("matching contextual" in error for error in validate(self.doc)))
        entry["validation"] = [{"state": "performance-qualified", "context": "macho-compile",
                                 "command": "clang -fsyntax-only example.c", "evidence": "compile only"}]
        errors = validate(self.doc)
        self.assertTrue(any("execution context" in error for error in errors))
        self.assertTrue(any("measurements" in error for error in errors))

    def test_deep_valid_dependency_chain_is_iterative(self):
        self.doc["capabilities"] = [capability(f"n{i}", [f"n{i+1}"] if i < 1099 else []) for i in range(1100)]
        self.assertEqual(validate(self.doc), [])


if __name__ == "__main__":
    unittest.main()
