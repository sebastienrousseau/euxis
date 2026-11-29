# SPDX-License-Identifier: AGPL-3.0-or-later
"""Unit tests for scripts/release/render_formula.py."""
from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
_SPEC = importlib.util.spec_from_file_location(
    "render_formula", REPO_ROOT / "scripts" / "release" / "render_formula.py")
rf = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(rf)

SUMS = "\n".join([
    "a" * 64 + "  euxis-v0.0.19-darwin-arm64.tar.gz",
    "b" * 64 + "  euxis-v0.0.19-linux-arm64.tar.gz",
    "c" * 64 + "  euxis-v0.0.19-linux-amd64.tar.gz",
    "d" * 64 + "  euxis-v0.0.19-linux-amd64-debug.tar.gz",
    "e" * 64 + "  euxis-v0.0.19-linux-amd64.tar.gz.sha256",
]) + "\n"


class Render(unittest.TestCase):
    def test_every_target_gets_its_url_and_digest(self) -> None:
        out = rf.render("v0.0.19", SUMS)
        base = "https://github.com/sebastienrousseau/euxis/releases/download/v0.0.19/"
        for target, digest in (("darwin-arm64", "a"), ("linux-arm64", "b"),
                               ("linux-amd64", "c")):
            self.assertIn(f'url "{base}euxis-v0.0.19-{target}.tar.gz"', out)
            self.assertIn(f'sha256 "{digest * 64}"', out)
        # The debug archive and the .sha256 files are not install sources.
        self.assertNotIn("d" * 64, out)
        self.assertNotIn("e" * 64, out)

    def test_self_contained_binaries_have_no_dependencies(self) -> None:
        self.assertNotIn("depends_on", rf.render("v0.0.19", SUMS))

    def test_missing_target_fails(self) -> None:
        partial = "\n".join(SUMS.splitlines()[:2]) + "\n"
        with self.assertRaises(rf.FormulaError):
            rf.render("v0.0.19", partial)

    def test_bad_tag_fails(self) -> None:
        with self.assertRaises(rf.FormulaError):
            rf.render("0.0.19", SUMS)

    def test_checked_in_formula_matches_a_render(self) -> None:
        # The copy in the repository is a render of a published release,
        # never a hand edit.
        text = (REPO_ROOT / "scripts" / "release" / "Formula" /
                "euxis.rb").read_text(encoding="utf-8")
        version = rf.formula_version(text)
        sums = rf.sums_from_formula(text)
        self.assertEqual(rf.render(version, sums), text)


if __name__ == "__main__":
    unittest.main()
