"""Real Linux cross-compiler outputs, inspected without guest execution.

The real-tool class is explicitly skipped if tools are unavailable. The builder
CLI itself returns nonzero for missing tools, so CI can require the build stage.
All source inputs are original fixtures; no SDK or Apple binary is needed.
"""

import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
SCRIPT = ROOT / "tools/compatibility/build_macho_fixtures.py"
SPEC = importlib.util.spec_from_file_location("maclinx_fixture_builder", SCRIPT)
builder = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(builder)


class BuilderReporting(unittest.TestCase):
    def test_missing_tool_returns_blocked_json_and_nonzero_exit(self):
        with tempfile.TemporaryDirectory() as directory:
            process = subprocess.run([sys.executable, str(SCRIPT), "--output-dir", directory,
                                      "--clang", str(Path(directory) / "absent-clang")],
                                     capture_output=True, text=True, timeout=15)
            self.assertEqual(process.returncode, 2, process.stderr)
            report = json.loads(process.stdout)
            self.assertEqual(report["status"], "blocked")
            self.assertIn("clang", report["missing_tools"])
            self.assertEqual(report["guest_execution"]["status"], "not_performed")
            self.assertEqual(report["stages"], [])
            saved = json.loads((Path(directory) / "build-report.json").read_text())
            self.assertEqual(saved, report)


class CompiledMachO(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        missing = [name for name, path in builder.find_tools().items() if path is None]
        if missing:
            raise unittest.SkipTest("Real Mach-O metadata build needs tools: " + ", ".join(missing))
        cls.temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.report = builder.build_fixtures(cls.temporary.name)
        if cls.report["status"] != "passed":
            problems = {"stages": [stage for stage in cls.report["stages"] if stage["status"] != "passed"],
                        "checks": [check for check in cls.report["checks"] if not check["passed"]],
                        "error": cls.report.get("error")}
            raise AssertionError(json.dumps(problems, indent=2))

    def test_compiles_four_original_objects_and_links_three_images(self):
        artifacts = self.report["artifacts"]
        self.assertEqual(len(artifacts), 7)
        self.assertEqual(sum(item["build_state"] == "compiles" for item in artifacts.values()), 4)
        self.assertEqual(sum(item["build_state"] == "links" for item in artifacts.values()), 3)
        for item in artifacts.values():
            self.assertTrue(Path(item["path"]).is_file())
            self.assertEqual(item["metadata"]["header"]["architecture"], "x86_64")
            self.assertEqual(item["metadata"]["header"]["bits"], 64)
            self.assertEqual(len(item["sha256"]), 64)

    def test_linking_uses_no_fabricated_runtime_or_unresolved_symbol_override(self):
        links = [stage for stage in self.report["stages"] if stage["kind"] == "link"]
        self.assertEqual(len(links), 3)
        for stage in links:
            command = stage["command"]
            self.assertIn("-Z", command)
            self.assertEqual(command[command.index("-undefined") + 1], "error")
            self.assertNotIn("-U", command)
            self.assertNotIn("dynamic_lookup", command)
            self.assertNotIn("-framework", command)
            self.assertNotIn("-lSystem", command)
        executable = self.report["artifacts"]["executable"]["metadata"]
        self.assertTrue(all(item["name"].startswith("_maclinx_fixture_") for item in executable["symbols"]["imports"]))

    def test_llvm_and_parser_agree_on_every_original_public_symbol_and_section(self):
        agreements = [check for check in self.report["checks"] if check["name"].endswith((":external_symbols_agree", ":section_names_agree"))]
        self.assertEqual(len(agreements), 14)
        self.assertTrue(all(check["passed"] for check in agreements))
        for artifact in self.report["artifacts"].values():
            self.assertGreater(Path(artifact["llvm_readobj"]).stat().st_size, 0)
            self.assertGreater(Path(artifact["llvm_nm"]).stat().st_size, 0)

    def test_constructors_exist_in_objects_and_linked_images(self):
        for name in ("core_object", "main_object", "core_dylib", "executable"):
            artifact = self.report["artifacts"][name]
            sections = [section for segment in artifact["metadata"]["segments"] for section in segment["sections"]]
            constructors = [section for section in sections if section["name"] == "__mod_init_func"]
            self.assertEqual(len(constructors), 1)
            self.assertEqual(constructors[0]["flags"] & 255, 9)
            self.assertEqual(constructors[0]["size"], 8)
            self.assertIn("__mod_init_func", artifact["llvm_sections"])

    def test_tls_keeps_real_runtime_dependency_and_is_not_linked(self):
        tls = self.report["artifacts"]["tls_object"]
        self.assertEqual(tls["build_state"], "compiles")
        self.assertTrue({"__thread_data", "__thread_bss", "__thread_vars"} <= set(tls["llvm_sections"]))
        self.assertEqual(self.report["tls_link"]["unresolved_symbols"], ["__tlv_bootstrap"])
        self.assertEqual(self.report["tls_link"]["status"], "not_attempted")
        for stage in self.report["stages"]:
            if stage["kind"] == "link":
                self.assertNotIn(tls["path"], stage["command"])

    def test_strong_and_weak_imports_preserve_library_ordinals(self):
        image = self.report["artifacts"]["executable"]["metadata"]
        imports = {symbol["name"]: symbol for symbol in image["symbols"]["imports"]}
        for name in ("_maclinx_fixture_bias", "_maclinx_fixture_library_initialized"):
            self.assertFalse(imports[name]["weak"])
            self.assertFalse(imports[name]["weak_library"])
            self.assertEqual(imports[name]["library"], "@rpath/libMaclinxFixtureCore.dylib")
        weak = imports["_maclinx_fixture_optional"]
        self.assertTrue(weak["weak"])
        self.assertTrue(weak["weak_library"])
        self.assertEqual(weak["library"], "@rpath/libMaclinxFixtureOptional.dylib")

    def test_emitted_rpath_resolves_both_original_dependencies(self):
        image = self.report["artifacts"]["executable"]["metadata"]
        self.assertEqual(image["rpaths"], ["@executable_path/../Frameworks"])
        resolved = builder.macho.resolve_dependencies(image, root=self.temporary.name,
                                                      loader_path="/bin/maclinx-metadata-fixture",
                                                      executable_path="/bin/maclinx-metadata-fixture")
        self.assertEqual([item["status"] for item in resolved], ["resolved", "resolved"])
        self.assertEqual([item["required"] for item in resolved], [True, False])

    def test_modern_metadata_is_not_misrepresented_as_complete(self):
        for name in ("core_dylib", "optional_dylib", "executable"):
            metadata = self.report["artifacts"][name]["metadata"]
            self.assertFalse(metadata["symbols"]["complete"])
            self.assertTrue(any(item["feature"] == "export_trie" for item in metadata["unsupported"]))

    def test_report_never_claims_guest_execution_or_framework_linking(self):
        self.assertTrue(self.report["metadata_validated"])
        self.assertEqual(self.report["guest_execution"]["status"], "not_performed")
        self.assertEqual(self.report["framework_linking"]["status"], "not_attempted")
        self.assertTrue(all(stage["kind"] in {"compile", "link", "metadata", "tool_probe"} for stage in self.report["stages"]))
        saved = json.loads((Path(self.temporary.name) / "build-report.json").read_text())
        self.assertEqual(saved, self.report)

    def test_failed_compiler_is_reported_and_stops_later_stages(self):
        with tempfile.TemporaryDirectory() as directory:
            # Python's version probe succeeds, but it cannot compile a C target.
            report = builder.build_fixtures(directory, tools={"clang": sys.executable})
            self.assertEqual(report["status"], "failed")
            failed = [stage for stage in report["stages"] if stage["status"] == "failed"]
            self.assertEqual(len(failed), 1)
            self.assertEqual(failed[0]["kind"], "compile")
            self.assertFalse(any(stage["kind"] == "link" for stage in report["stages"]))
            self.assertEqual(report["guest_execution"]["status"], "not_performed")


if __name__ == "__main__":
    unittest.main()
