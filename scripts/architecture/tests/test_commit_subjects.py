# SPDX-License-Identifier: AGPL-3.0-only
"""Tests for check_commit_subjects.py against a throwaway repository."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "check_commit_subjects.py"
# The developer's own git config (global hooks, signing) stays out.
ENV = {**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}


def git(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True,
                          text=True, env=ENV).stdout.strip()


class CommitSubjects(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.repo = Path(self._tmp.name)
        git(self.repo, "init", "-q", "-b", "main")
        git(self.repo, "config", "user.name", "Test")
        git(self.repo, "config", "user.email", "test@example.invalid")
        git(self.repo, "config", "commit.gpgsign", "false")
        self.base = self.commit("chore: start")

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def commit(self, message: str) -> str:
        git(self.repo, "commit", "-q", "--allow-empty", "-m", message)
        return git(self.repo, "rev-parse", "HEAD")

    def run_check(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run([sys.executable, str(SCRIPT), "--repo", str(self.repo), *args],
                              capture_output=True, text=True, env=ENV)

    def test_subjects_of_fifty_or_fewer_pass(self) -> None:
        head = self.commit("feat: " + "x" * 44)  # exactly 50
        result = self.run_check("--base", self.base, "--head", head)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_a_long_subject_fails_and_is_named(self) -> None:
        self.commit("fix(security)!: keep forks' code and agents' tools in check")
        head = self.commit("docs: short")
        result = self.run_check("--base", self.base, "--head", head)
        self.assertEqual(result.returncode, 1)
        self.assertIn("59 characters", result.stdout)
        self.assertIn("keep forks' code", result.stdout)
        self.assertNotIn("docs: short", result.stdout)

    def test_characters_not_bytes_are_counted(self) -> None:
        head = self.commit("docs: " + "é" * 44)  # 50 characters, 94 bytes
        self.assertEqual(self.run_check("--base", self.base, "--head", head).returncode, 0)

    def test_merge_commits_are_exempt(self) -> None:
        git(self.repo, "checkout", "-q", "-b", "topic")
        self.commit("feat: topic")
        git(self.repo, "checkout", "-q", "main")
        git(self.repo, "merge", "-q", "--no-ff", "-m",
            "Merge pull request #231 from sebastienrousseau/feat/v0.0.20", "topic")
        head = git(self.repo, "rev-parse", "HEAD")
        self.assertEqual(self.run_check("--base", self.base, "--head", head).returncode, 0)

    def test_bot_commits_are_exempt(self) -> None:
        git(self.repo, "commit", "-q", "--allow-empty", "--author",
            "dependabot[bot] <49699333+dependabot[bot]@users.noreply.github.com>",
            "-m", "build(deps): bump actions/checkout from 4.1.0 to 4.2.2 in /.github")
        head = git(self.repo, "rev-parse", "HEAD")
        self.assertEqual(self.run_check("--base", self.base, "--head", head).returncode, 0)

    def test_without_a_base_only_the_head_commit_is_checked(self) -> None:
        self.commit("x" * 60)
        head = self.commit("docs: fine")
        self.assertEqual(self.run_check("--head", head).returncode, 0)
        self.assertEqual(self.run_check("--base", "0" * 40, "--head", head).returncode, 0)

    # After a force-push, GitHub's "before" is a commit the clone no
    # longer has: check the head commit (no origin/main here) instead of
    # crashing.
    def test_an_unknown_base_falls_back_instead_of_crashing(self) -> None:
        self.commit("x" * 60)
        head = self.commit("docs: fine")
        missing = "d520806f2d1080dcaee5db964a9ec00e196d366d"
        result = self.run_check("--base", missing, "--head", head)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        long_head = self.commit("y" * 60)
        self.assertEqual(self.run_check("--base", missing, "--head", long_head).returncode, 1)

    def test_an_unknown_base_uses_the_merge_base_with_origin_main(self) -> None:
        git(self.repo, "update-ref", "refs/remotes/origin/main", self.base)
        self.commit("z" * 60)
        head = self.commit("docs: fine")
        missing = "d520806f2d1080dcaee5db964a9ec00e196d366d"
        self.assertEqual(self.run_check("--base", missing, "--head", head).returncode, 1)

    def test_message_file_mode_for_the_commit_msg_hook(self) -> None:
        msg = self.repo / "MSG"
        msg.write_text("# comment\nfeat: " + "y" * 50 + "\n\nbody\n", encoding="utf-8")
        self.assertEqual(self.run_check("--message-file", str(msg)).returncode, 1)
        msg.write_text("feat: ok\n", encoding="utf-8")
        self.assertEqual(self.run_check("--message-file", str(msg)).returncode, 0)


if __name__ == "__main__":
    unittest.main()
