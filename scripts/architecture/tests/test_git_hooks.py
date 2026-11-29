# SPDX-License-Identifier: AGPL-3.0-or-later
"""Tests for the branding git hooks in scripts/git-hooks/.

Both hooks must take the footer from data/config/branding/signature.txt
(or the installed copy), never from a hard-coded string, so a change to
the signature cannot silently break them.
"""
from __future__ import annotations

import os
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
HOOKS_DIR = REPO_ROOT / "scripts" / "git-hooks"

SIGNATURE = (
    "---\n"
    "THE ARCHITECT ᛫ Test Author ᛫ https://author.example\n"
    "THE ENGINE ᛞ EUXIS ᛫ Test Engine ᛫ https://github.com/example/euxis\n"
)
FOOTER = SIGNATURE.split("\n", 1)[1]
OLD_FOOTER = (
    "Designed by Test Author — https://author.example\n"
    "Engineered with Euxis — Test Engine — https://euxis.co\n"
)


class _TempDir(unittest.TestCase):
    def setUp(self) -> None:
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.tmp = Path(td.name)
        self.home = self.tmp / "home"
        self.home.mkdir()

    def env(self, **extra: str) -> dict[str, str]:
        env = {k: v for k, v in os.environ.items()
               if k not in ("CI", "EUXIS_HOME", "EUXIS_PR_SIGNATURE_ENFORCE")}
        env["HOME"] = str(self.home)
        env.update(extra)
        return env


class PrePushTest(_TempDir):
    """pre-push accepts a PR body only when it carries every footer line."""

    def setUp(self) -> None:
        super().setUp()
        self.repo = self.tmp / "repo"
        self.repo.mkdir()
        subprocess.run(["git", "init", "-q", "-b", "topic"],
                       cwd=self.repo, check=True)
        self.bin = self.tmp / "bin"
        self.bin.mkdir()
        gh = self.bin / "gh"
        gh.write_text('#!/usr/bin/env bash\nprintf "%s" "$FAKE_PR_BODY"\n')
        gh.chmod(gh.stat().st_mode | stat.S_IXUSR)

    def write_repo_signature(self) -> None:
        sig = self.repo / "data" / "config" / "branding" / "signature.txt"
        sig.parent.mkdir(parents=True)
        sig.write_text(SIGNATURE, encoding="utf-8")

    def run_hook(self, body: str, **extra: str
                 ) -> subprocess.CompletedProcess[str]:
        env = self.env(FAKE_PR_BODY=body, **extra)
        env["PATH"] = f"{self.bin}{os.pathsep}{env['PATH']}"
        return subprocess.run(["bash", str(HOOKS_DIR / "pre-push")],
                              cwd=self.repo, env=env,
                              capture_output=True, text=True)

    def test_current_footer_passes(self) -> None:
        self.write_repo_signature()
        result = self.run_hook(f"Summary\n\n{FOOTER}")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_quoted_footer_passes(self) -> None:
        self.write_repo_signature()
        quoted = "".join(f"> {line}\n" for line in FOOTER.splitlines())
        result = self.run_hook(f"Summary\n\n{quoted}")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_old_footer_fails(self) -> None:
        self.write_repo_signature()
        result = self.run_hook(f"Summary\n\n{OLD_FOOTER}")
        self.assertEqual(result.returncode, 1)
        self.assertIn("THE ENGINE", result.stderr)

    def test_partial_footer_fails(self) -> None:
        self.write_repo_signature()
        result = self.run_hook(f"Summary\n\n{FOOTER.splitlines()[0]}\n")
        self.assertEqual(result.returncode, 1)
        self.assertIn("THE ENGINE", result.stderr)

    def test_installed_signature_is_the_fallback(self) -> None:
        euxis_home = self.tmp / "euxis"
        sig = euxis_home / "config" / "branding" / "signature.txt"
        sig.parent.mkdir(parents=True)
        sig.write_text(SIGNATURE, encoding="utf-8")
        ok = self.run_hook(f"x\n{FOOTER}", EUXIS_HOME=str(euxis_home))
        self.assertEqual(ok.returncode, 0, ok.stderr)
        bad = self.run_hook("x\n", EUXIS_HOME=str(euxis_home))
        self.assertEqual(bad.returncode, 1)

    def test_empty_signature_file_fails(self) -> None:
        # Matches check_commit_branding.py: a file with only markers or
        # blank lines is an error, not "nothing to check".
        sig = self.repo / "data" / "config" / "branding" / "signature.txt"
        sig.parent.mkdir(parents=True)
        sig.write_text("---\n\n   \n", encoding="utf-8")
        result = self.run_hook(f"x\n{FOOTER}")
        self.assertEqual(result.returncode, 1)
        self.assertIn("empty", result.stderr)

    def test_missing_signature_file_fails(self) -> None:
        result = self.run_hook(f"x\n{FOOTER}")
        self.assertEqual(result.returncode, 1)
        self.assertIn("signature", result.stderr)


class PrepareCommitMsgTest(_TempDir):
    """prepare-commit-msg appends the footer once and never twice."""

    def setUp(self) -> None:
        super().setUp()
        self.euxis_home = self.tmp / "euxis"
        sig = self.euxis_home / "config" / "branding" / "signature.txt"
        sig.parent.mkdir(parents=True)
        sig.write_text(SIGNATURE, encoding="utf-8")
        self.msg = self.tmp / "COMMIT_EDITMSG"

    def run_hook(self, source: str = "message") -> str:
        subprocess.run(
            ["bash", str(HOOKS_DIR / "prepare-commit-msg"), str(self.msg),
             source],
            env=self.env(EUXIS_HOME=str(self.euxis_home)), check=True)
        return self.msg.read_text(encoding="utf-8")

    def test_appends_footer(self) -> None:
        self.msg.write_text("feat: thing\n", encoding="utf-8")
        out = self.run_hook()
        self.assertEqual(out.count("THE ENGINE"), 1)
        self.assertTrue(out.endswith(FOOTER))

    def test_does_not_append_twice(self) -> None:
        self.msg.write_text(f"feat: thing\n\n{FOOTER}", encoding="utf-8")
        out = self.run_hook(source="commit")
        self.assertEqual(out.count("THE ENGINE"), 1, out)

    def test_partial_footer_gets_full_footer(self) -> None:
        self.msg.write_text("feat: thing\n\nTHE ARCHITECT ᛫ Test Author ᛫ "
                            "https://author.example\n", encoding="utf-8")
        out = self.run_hook()
        self.assertEqual(out.count("THE ENGINE"), 1, out)

    def test_merge_is_left_alone(self) -> None:
        self.msg.write_text("Merge branch 'x'\n", encoding="utf-8")
        out = self.run_hook(source="merge")
        self.assertNotIn("THE ENGINE", out)


if __name__ == "__main__":
    unittest.main()
