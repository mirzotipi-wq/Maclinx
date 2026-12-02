"""Original filesystem/Git fixtures for bounded installation identity evidence."""
import copy
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("maclinx_runtime_identity", ROOT / "tools/compatibility/runtime_identity.py")
identity = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(identity)

# Keep the fixture's expected coverage independent of the implementation list:
# removing a required startup file must fail these tests, not shrink the fixture.
HOST_FILES = ("bin/darling", "bin/darlingserver",
              "libexec/darling/usr/libexec/darling/mldr")
STARTUP_FILES = ("/sbin/launchd", "/bin/launchctl", "/usr/libexec/shellspawn",
                 "/usr/libexec/darling-prefsd")
GUEST_FILES = STARTUP_FILES + (
    "/usr/lib/dyld", "/usr/lib/libSystem.B.dylib", "/usr/lib/libobjc.A.dylib",
    "/usr/lib/system/libdispatch.dylib", "/usr/lib/system/libsystem_kernel.dylib",
    "/usr/lib/system/libsystem_pthread.dylib",
    "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation")


class RuntimeIdentity(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.base = Path(self.temporary.name)
        self.repo = self.base / "source"
        self.build = self.base / "build"
        self.prefix = self.base / "installation"
        for path in (self.repo, self.build, self.prefix):
            path.mkdir()
        self.git(self.repo, "init", "--quiet")
        (self.repo / "source.c").write_text("/* original source fixture */\n")
        (self.repo / ".gitignore").write_text("*.pyc\nignored/\n")
        self.commit(self.repo)
        self.cache = self.build / "CMakeCache.txt"
        self.cache.write_text("CMAKE_HOME_DIRECTORY:INTERNAL=" + str(self.repo) + "\n"
                              "CMAKE_CACHEFILE_DIR:INTERNAL=" + str(self.build) + "\n"
                              "CMAKE_INSTALL_PREFIX:PATH=" + str(self.prefix) + "\n")
        self.guest = self.prefix / "libexec/darling"
        self.launcher = self.prefix / "bin/darling"
        for name in HOST_FILES:
            path = self.prefix / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(("original host identity fixture: " + name).encode())
            path.chmod(0o755)
        for name in GUEST_FILES:
            path = self.guest / name.lstrip("/")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(("original guest identity fixture: " + name).encode())
            path.chmod(0o755 if name in STARTUP_FILES else 0o644)
        self.output = self.base / "identity.json"

    def git(self, repo, *args):
        return subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True,
                              timeout=15, env={**os.environ, "GIT_CONFIG_NOSYSTEM": "1",
                                               "GIT_CONFIG_GLOBAL": os.devnull}).stdout

    def commit(self, repo):
        self.git(repo, "add", "--all")
        self.git(repo, "-c", "user.name=Identity Fixture", "-c", "user.email=identity@example.invalid",
                 "commit", "--quiet", "-m", "Original identity fixture")

    def generate(self, **kwargs):
        return identity.generate_identity(self.repo, self.prefix, build_dir=self.build,
                                          required_submodules=kwargs.pop("required_submodules", ()), **kwargs)

    def save(self, value=None):
        identity.write_identity(self.output, self.generate() if value is None else value)

    def verify(self, **kwargs):
        parameters = {"repo_root": self.repo, "guest_root": self.guest, "launcher": self.launcher,
                      "required_submodules": ()}
        parameters.update(kwargs)
        return identity.verify_identity(self.output, **parameters)

    def test_round_trip_records_local_scope_and_all_required_artifacts(self):
        value = self.generate()
        self.save(value)
        result = self.verify()
        self.assertEqual(result["status"], "verified")
        self.assertFalse(result["build_provenance_verified"])
        self.assertFalse(result["running_container_verified"])
        self.assertTrue(result["source"]["clean"])
        self.assertEqual([(item["domain"], item["path"]) for item in result["artifacts"]],
                         [("host", name) for name in HOST_FILES] +
                         [("guest", name) for name in GUEST_FILES])
        self.assertEqual(value, self.generate())

    def test_changed_or_missing_critical_artifact_is_rejected(self):
        self.save()
        for name in HOST_FILES:
            with self.subTest(name=name):
                path = self.prefix / name
                original = path.read_bytes()
                path.write_bytes(original + b"changed")
                with self.assertRaises(identity.IdentityError):
                    self.verify()
                path.write_bytes(original)
        path = self.guest / "usr/lib/dyld"
        path.unlink()
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_each_startup_file_content_permissions_and_presence_are_checked(self):
        self.save()
        for name in STARTUP_FILES:
            path = self.guest / name.lstrip("/")
            original = path.read_bytes()
            for change in ("content", "mode", "missing"):
                with self.subTest(name=name, change=change):
                    try:
                        if change == "content":
                            # Preserve size so the digest must detect the change.
                            path.write_bytes(b"X" + original[1:])
                        elif change == "mode":
                            path.chmod(0o644)
                        else:
                            path.unlink()
                        with self.assertRaises(identity.IdentityError):
                            self.verify()
                        if change == "missing":
                            with self.assertRaises(identity.IdentityError):
                                self.generate()
                    finally:
                        path.write_bytes(original)
                        path.chmod(0o755)

    def test_each_startup_file_owner_and_incomplete_records_are_checked(self):
        original = self.generate()
        for name in STARTUP_FILES:
            for change in ("owner", "omitted"):
                with self.subTest(name=name, change=change):
                    value = copy.deepcopy(original)
                    record = next(item for item in value["artifacts"] if item["path"] == name)
                    self.assertEqual(record["uid"], os.getuid())
                    self.assertEqual(record["mode"], 0o755)
                    if change == "owner":
                        record["uid"] += 1
                    else:
                        value["artifacts"].remove(record)
                    self.save(value)
                    with self.assertRaises(identity.IdentityError):
                        self.verify()
        original["artifacts"] = [item for item in original["artifacts"]
                                 if item["path"] not in STARTUP_FILES]
        self.save(original)
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_file_permissions_are_part_of_identity(self):
        self.save()
        self.launcher.chmod(0o4755)
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_launcher_and_link_root_must_match_exact_installation(self):
        self.save()
        alias = self.base / "alias-launcher"
        alias.symlink_to(self.launcher)
        with self.assertRaises(identity.IdentityError):
            self.verify(launcher=alias)
        other = self.base / "different-root"
        other.mkdir()
        with self.assertRaises(identity.IdentityError):
            self.verify(guest_root=other)

    def test_host_symlink_escape_is_rejected_even_with_identical_bytes(self):
        self.save()
        foreign = self.base / "foreign-launcher"
        self.launcher.rename(foreign)
        self.launcher.symlink_to(foreign)
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_intermediate_host_directory_symlink_is_rejected(self):
        server_dir = self.prefix / "bin"
        foreign = self.base / "foreign-bin"
        server_dir.rename(foreign)
        server_dir.symlink_to(foreign, target_is_directory=True)
        with self.assertRaises(identity.IdentityError):
            self.generate()

    def test_guest_absolute_symlink_is_scoped_to_guest_root(self):
        library = self.guest / "usr/lib/libSystem.B.dylib"
        actual = library.with_name("actual.dylib")
        library.rename(actual)
        library.symlink_to("/usr/lib/actual.dylib")
        self.save()
        record = next(item for item in self.verify()["artifacts"] if item["path"] == "/usr/lib/libSystem.B.dylib")
        self.assertEqual(record["resolved"], "/usr/lib/actual.dylib")
        actual.write_bytes(b"replacement")
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_guest_symlink_escape_and_loop_are_rejected(self):
        library = self.guest / "usr/lib/dyld"
        library.unlink()
        for target in ("../../../../outside", "dyld"):
            with self.subTest(target=target):
                library.symlink_to(target)
                with self.assertRaises(identity.IdentityError):
                    self.generate()
                library.unlink()

    def test_build_cache_must_bind_the_checkout_prefix_and_build_directory(self):
        original = self.cache.read_text()
        for replacement in ((str(self.repo), str(self.base)), (str(self.prefix), "/elsewhere"),
                            (str(self.build), str(self.repo))):
            with self.subTest(replacement=replacement):
                self.cache.write_text(original.replace(*replacement))
                with self.assertRaises(identity.IdentityError):
                    self.generate()
        self.cache.write_text(original + "CMAKE_INSTALL_PREFIX:PATH=" + str(self.prefix) + "\n")
        with self.assertRaises(identity.IdentityError):
            self.generate()

    def test_cache_changes_after_generation_are_rejected(self):
        self.save()
        self.cache.write_text(self.cache.read_text() + "CMAKE_C_FLAGS:STRING=-DCHANGED\n")
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_dirty_tracked_untracked_and_ignored_sources_are_rejected(self):
        source = self.repo / "source.c"
        original = source.read_text()
        source.write_text("/* changed source */\n")
        with self.assertRaises(identity.IdentityError):
            self.generate()
        source.write_text(original)
        untracked = self.repo / "new.c"
        untracked.write_text("/* untracked source */\n")
        with self.assertRaises(identity.IdentityError):
            self.generate()
        untracked.unlink()
        ignored = self.repo / "ignored"
        ignored.mkdir()
        (ignored / "source.c").write_text("/* ignored source */\n")
        with self.assertRaises(identity.IdentityError):
            self.generate()

    def test_ignored_assembly_generators_and_includes_invalidate_identity(self):
        self.save()
        ignored = self.repo / "ignored"
        ignored.mkdir()
        for suffix in (".S", ".s", ".inc", ".defs", ".asm", ".in", ".y", ".l", ".m4", ".swift"):
            with self.subTest(suffix=suffix):
                source = ignored / ("new" + suffix)
                source.write_text("original ignored source fixture\n")
                try:
                    with self.assertRaises(identity.IdentityError):
                        self.verify()
                finally:
                    source.unlink()

    def test_new_source_commit_invalidates_existing_identity(self):
        self.save()
        (self.repo / "source.c").write_text("/* next source revision */\n")
        self.commit(self.repo)
        with self.assertRaises(identity.IdentityError):
            self.verify()

    def test_git_flags_cannot_hide_changed_source(self):
        for flag in ("--assume-unchanged", "--skip-worktree"):
            with self.subTest(flag=flag):
                self.git(self.repo, "update-index", flag, "source.c")
                with self.assertRaises(identity.IdentityError):
                    self.generate()
                self.git(self.repo, "update-index", "--no-" + flag[2:], "source.c")

    def test_missing_required_pin_is_rejected(self):
        with self.assertRaises(identity.IdentityError):
            self.generate(required_submodules=("dependency",))

    def test_initialized_submodule_pin_and_cleanliness_are_verified(self):
        dependency = self.repo / "dependency"
        dependency.mkdir()
        self.git(dependency, "init", "--quiet")
        (dependency / "dep.c").write_text("/* original dependency fixture */\n")
        self.commit(dependency)
        self.commit(self.repo)
        value = self.generate(required_submodules=("dependency",))
        self.assertEqual(value["source"]["gitlinks"][0]["path"], "dependency")
        self.assertTrue(value["source"]["gitlinks"][0]["initialized"])
        (dependency / "dep.c").write_text("/* changed dependency */\n")
        with self.assertRaises(identity.IdentityError):
            self.generate(required_submodules=("dependency",))
        self.commit(dependency)
        with self.assertRaises(identity.IdentityError):
            self.generate(required_submodules=("dependency",))

    def test_malformed_unknown_duplicate_and_oversized_identities_are_rejected(self):
        valid = self.generate()
        values = [None, [], {}, {**valid, "schema_version": True}, {**valid, "extra": "unknown"}]
        broken = copy.deepcopy(valid)
        broken["installation"]["prefix"] = "relative/path"
        values.append(broken)
        broken = copy.deepcopy(valid)
        broken["artifacts"][0]["size"] = True
        values.append(broken)
        for value in values:
            with self.subTest(value=value):
                self.output.write_text(json.dumps(value))
                with self.assertRaises(identity.IdentityError):
                    self.verify()
        for text in ('{"schema_version":1,"schema_version":1}', '{"value":NaN}', "{" * 2000,
                     '{"value":' + "1" * 10000 + "}",
                     " " * (identity.MAX_IDENTITY_BYTES + 1)):
            self.output.write_text(text)
            with self.assertRaises(identity.IdentityError):
                self.verify()

    def test_missing_and_symlinked_identity_files_are_rejected(self):
        with self.assertRaises(identity.IdentityError):
            self.verify()
        target = self.base / "other.json"
        target.write_text("{}")
        self.output.symlink_to(target)
        with self.assertRaises(identity.IdentityError):
            self.verify()
        with self.assertRaises(identity.IdentityError):
            self.save(self.generate())

    def test_nonregular_identity_and_artifact_files_are_rejected(self):
        os.mkfifo(self.output)
        with self.assertRaises(identity.IdentityError):
            self.verify()
        self.launcher.unlink()
        os.mkfifo(self.launcher)
        with self.assertRaises(identity.IdentityError):
            self.generate()

    def test_in_tree_build_directory_is_rejected(self):
        build = self.repo / "ignored"
        build.mkdir()
        with self.assertRaises(identity.IdentityError):
            identity.generate_identity(self.repo, self.prefix, build_dir=build, required_submodules=())


if __name__ == "__main__":
    unittest.main()
