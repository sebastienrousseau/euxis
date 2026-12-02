# SPDX-License-Identifier: AGPL-3.0-only
"""Tests for check_doc_links.py."""

from __future__ import annotations

import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "check_doc_links.py"


class DocLinks(unittest.TestCase):
    def run_on(self, files: dict[str, str]) -> subprocess.CompletedProcess[str]:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for rel, text in files.items():
                (root / rel).parent.mkdir(parents=True, exist_ok=True)
                (root / rel).write_text(textwrap.dedent(text), encoding="utf-8")
            return subprocess.run([sys.executable, str(SCRIPT), "--root", str(root)],
                                  capture_output=True, text=True)

    def test_existing_targets_and_urls_pass(self) -> None:
        result = self.run_on({
            "README.md": "[guide](docs/guide.md#start) and [site](https://example.com)\n",
            "docs/guide.md": "[back](../README.md) [img](img.png \"title\")\n",
            "docs/img.png": "",
        })
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_a_missing_target_fails(self) -> None:
        result = self.run_on({"docs/guide.md": "See [the plan](../../Drop/plan.md).\n"})
        self.assertEqual(result.returncode, 1)
        self.assertIn("docs/guide.md: ../../Drop/plan.md", result.stdout)

    def test_code_and_dated_records_are_skipped(self) -> None:
        result = self.run_on({
            "docs/guide.md": "`[x](nowhere.md)`\n\n```md\n[y](nowhere.md)\n```\n",
            "docs/audits/old.md": "[z](nowhere.md)\n",
        })
        self.assertEqual(result.returncode, 0, result.stdout)


if __name__ == "__main__":
    unittest.main()
