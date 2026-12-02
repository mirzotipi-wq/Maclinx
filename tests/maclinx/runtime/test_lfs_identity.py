"""Original offline fixtures exercising actual Git LFS clean/smudge behavior.

Contract: https://git-scm.com/docs/gitattributes (filter drivers).
No external LFS object or application content is used.
"""
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("maclinx_lfs_identity", ROOT / "tools/compatibility/runtime_identity.py")
identity = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(identity)


@unittest.skipUnless(shutil.which("git-lfs"), "actual git-lfs is required for offline LFS fixtures")
class LFSIdentity(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.repo = self.base / "source"
        self.repo.mkdir()
        self.global_config = self.base / "global.gitconfig"
        self.environment = {key: value for key, value in os.environ.items() if not key.startswith("GIT_")}
        self.environment.update(GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=str(self.global_config),
                                HOME=str(self.base), GIT_TERMINAL_PROMPT="0")
        self.git(self.repo, "init", "--quiet")
        self.git(self.repo, "lfs", "install", "--skip-repo")
        self.original = b"Original offline LFS identity payload\n" * 64
        self.data = self.repo / "data.bin"
        (self.repo / ".gitattributes").write_text("*.bin filter=lfs diff=lfs merge=lfs -text\n")
        self.data.write_bytes(self.original)
        self.commit(self.repo)
        self.pointer = self.git(self.repo, "show", "HEAD:data.bin")
        self.assertTrue(self.pointer.startswith(b"version https://git-lfs.github.com/spec/v1\n"))
        self.assertNotEqual(self.pointer, self.original)
        # Replace the worktree with the committed pointer, then hydrate solely
        # from the local object written by git-lfs clean during git add.
        self.data.write_bytes(self.pointer)
        self.git(self.repo, "lfs", "checkout")
        self.assertEqual(self.data.read_bytes(), self.original)
        # Force content comparison even if checkout refreshed the index stats.
        self.data.write_bytes(self.original)

    def git(self, repo, *args, environment=None):
        return subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True,
                              env=environment or self.environment, timeout=15).stdout

    def commit(self, repo):
        self.git(repo, "add", "--all")
        self.git(repo, "-c", "user.name=LFS Fixture", "-c", "user.email=lfs@example.invalid",
                 "commit", "--quiet", "-m", "Original offline LFS fixture")

    def source(self, repo=None, required=()):
        with mock.patch.dict(os.environ, self.environment, clear=True):
            return identity.source_identity(repo or self.repo, required_submodules=required)

    def test_global_only_lfs_hydration_is_clean_and_changed_content_is_dirty(self):
        # This is the original regression: isolating the global config without
        # supplying a clean filter compares hydrated bytes to pointer bytes.
        isolated = {**self.environment, "GIT_CONFIG_GLOBAL": os.devnull}
        before = self.git(self.repo, "status", "--porcelain=v1", environment=isolated)
        self.assertIn(b" M data.bin", before)
        self.assertTrue(self.source()["clean"])
        self.data.write_bytes(b"Changed!" + self.original[8:])
        with self.assertRaisesRegex(identity.IdentityError, "dirty"):
            self.source()

    def test_local_filter_commands_cannot_override_selected_lfs_tool(self):
        self.git(self.repo, "config", "filter.lfs.clean", "exit 91")
        self.git(self.repo, "config", "filter.lfs.process", "exit 92")
        self.assertTrue(self.source()["clean"])
        self.data.write_bytes(self.original + b"changed")
        with self.assertRaisesRegex(identity.IdentityError, "dirty"):
            self.source()

    def test_missing_lfs_is_explicit_even_when_index_stats_are_current(self):
        self.git(self.repo, "status", "--porcelain=v1")
        with mock.patch.object(identity.shutil, "which", return_value=None):
            with self.assertRaisesRegex(identity.IdentityError, "git-lfs is required"):
                self.source()

    def test_nested_lfs_checkout_uses_same_normalization(self):
        parent = self.base / "parent"
        parent.mkdir()
        dependency = parent / "dependency"
        self.repo.rename(dependency)
        self.repo = dependency
        self.data = dependency / "data.bin"
        self.git(parent, "init", "--quiet")
        self.commit(parent)
        result = self.source(parent, required=("dependency",))
        self.assertTrue(result["clean"])
        self.assertTrue(result["gitlinks"][0]["initialized"])
        self.data.write_bytes(self.original + b"changed")
        with self.assertRaisesRegex(identity.IdentityError, "dirty"):
            self.source(parent, required=("dependency",))

    def test_non_lfs_repository_does_not_require_git_lfs(self):
        plain = self.base / "plain"
        plain.mkdir()
        self.git(plain, "init", "--quiet")
        (plain / "source.c").write_text("/* original non-LFS source */\n")
        self.commit(plain)
        with mock.patch.object(identity.shutil, "which", return_value=None):
            self.assertTrue(self.source(plain)["clean"])


if __name__ == "__main__":
    unittest.main()
