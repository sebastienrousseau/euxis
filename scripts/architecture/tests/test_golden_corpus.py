# SPDX-License-Identifier: AGPL-3.0-only
"""Tests for check_golden_corpus.problems()."""

from __future__ import annotations

import importlib.util
import json
import sys
import unittest
from pathlib import Path

_SPEC = importlib.util.spec_from_file_location(
    "check_golden_corpus", Path(__file__).resolve().parents[1] / "check_golden_corpus.py")
gate = importlib.util.module_from_spec(_SPEC)
sys.modules["check_golden_corpus"] = gate
_SPEC.loader.exec_module(gate)


def sarif(*results: tuple[str, str, int, str]) -> str:
    return json.dumps({"runs": [{"results": [
        {"ruleId": rule,
         "locations": [{"physicalLocation": {"artifactLocation": {"uri": f"corpus/{file}"},
                                             "region": {"startLine": line, "startColumn": 1}}}],
         "partialFingerprints": {"euxis.stable.v2": fp}}
        for rule, file, line, fp in results]}]})


EXPECTED = [{"rule": "r", "file": "a.py", "line": 2, "column": 1}]


class GoldenCorpus(unittest.TestCase):
    def test_matching_runs_pass(self) -> None:
        run = sarif(("r", "a.py", 2, "f1"))
        self.assertEqual(gate.problems(run, run, EXPECTED), [])

    def test_a_duplicate_finding_fails(self) -> None:
        run = sarif(("r", "a.py", 2, "f1"), ("r", "a.py", 1, "f2"))
        self.assertEqual(gate.problems(run, run, EXPECTED),
                         ["unexpected: {'rule': 'r', 'file': 'a.py', 'line': 1, 'column': 1}"])

    def test_cold_and_warm_must_match(self) -> None:
        found = gate.problems(sarif(("r", "a.py", 2, "f1")), sarif(("r", "a.py", 2, "f9")), EXPECTED)
        self.assertIn("the warm (cached) run wrote different SARIF from the cold run", found)

    def test_shared_fingerprints_fail(self) -> None:
        run = sarif(("r", "a.py", 2, "same"), ("r", "a.py", 2, "same"))
        self.assertTrue(any("shared by 2" in p for p in gate.problems(run, run, EXPECTED + EXPECTED)))

    def test_no_sarif_fails(self) -> None:
        self.assertEqual(gate.problems("", "", EXPECTED), ["the scan wrote no SARIF"])


if __name__ == "__main__":
    unittest.main()
