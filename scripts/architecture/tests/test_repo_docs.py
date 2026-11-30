# SPDX-License-Identifier: AGPL-3.0-only
"""Tests for scripts/architecture/check_repo_docs.py."""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT = REPO_ROOT / "scripts" / "architecture" / "check_repo_docs.py"
PVR = "https://github.com/sebastienrousseau/euxis/security/advisories/new"

GOOD = {
    "SECURITY.md": f"# Security\n\nReport at {PVR}\n",
    "AGENTS.md": "# Agents\n\nRules.\n",
    "GOVERNANCE.md": "# Governance\n\nOne maintainer.\n",
    "SUPPORT.md": "# Support\n\nIssues.\n",
    "CITATION.cff": "cff-version: 1.2.0\ntitle: euxis\nmessage: cite\n",
}


def run(root: Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run([sys.executable, str(SCRIPT), "--repo-root", str(root)],
                          capture_output=True, text=True)


class RepoDocs(unittest.TestCase):
    def make(self, files: dict[str, str]) -> Path:
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        root = Path(td.name)
        for rel, text in files.items():
            (root / rel).parent.mkdir(parents=True, exist_ok=True)
            (root / rel).write_text(text, encoding="utf-8")
        return root

    def test_complete_set_passes(self) -> None:
        result = run(self.make(GOOD))
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_second_security_policy_fails(self) -> None:
        result = run(self.make({**GOOD, ".github/SECURITY.md": "# other\n"}))
        self.assertEqual(result.returncode, 1)
        self.assertIn(".github/SECURITY.md", result.stderr)

    def test_policy_without_private_reporting_fails(self) -> None:
        files = {**GOOD, "SECURITY.md": "# Security\n\nMail security@x.y\n"}
        result = run(self.make(files))
        self.assertEqual(result.returncode, 1)
        self.assertIn("advisories/new", result.stderr)

    def test_missing_governance_file_fails(self) -> None:
        for name in ("AGENTS.md", "GOVERNANCE.md", "SUPPORT.md", "CITATION.cff"):
            files = {k: v for k, v in GOOD.items() if k != name}
            result = run(self.make(files))
            self.assertEqual(result.returncode, 1, name)
            self.assertIn(name, result.stderr)

    def test_citation_needs_its_keys(self) -> None:
        result = run(self.make({**GOOD, "CITATION.cff": "title: euxis\n"}))
        self.assertEqual(result.returncode, 1)
        self.assertIn("cff-version", result.stderr)


    def test_other_licence_identifier_fails(self) -> None:
        files = {**GOOD, "lib/a.cpp": "// SPDX-License-Identifier: AGPL-3.0-or-later\n"}
        result = run(self.make(files))
        self.assertEqual(result.returncode, 1)
        self.assertIn("lib/a.cpp", result.stderr)

    def test_manifest_licence_must_match(self) -> None:
        files = {**GOOD, "pkg/Cargo.toml": 'license = "AGPL-3.0-or-later"\n'}
        result = run(self.make(files))
        self.assertEqual(result.returncode, 1)
        self.assertIn("pkg/Cargo.toml", result.stderr)

    def test_project_licence_passes(self) -> None:
        files = {**GOOD, "lib/a.cpp": "// SPDX-License-Identifier: AGPL-3.0-only\n",
                 "pkg/Cargo.toml": 'license = "AGPL-3.0-only"\n'}
        result = run(self.make(files))
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_dead_contact_domain_fails(self) -> None:
        files = {**GOOD, "CODE_OF_CONDUCT.md": "Report to [x](mailto:security@euxis.co).\n"}
        result = run(self.make(files))
        self.assertEqual(result.returncode, 1)
        self.assertIn("CODE_OF_CONDUCT.md", result.stderr)

if __name__ == "__main__":
    unittest.main()
