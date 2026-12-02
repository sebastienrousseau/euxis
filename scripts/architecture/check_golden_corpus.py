#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""euxis scan on tests/golden-corpus/ reports exactly the expected findings.

    check_golden_corpus.py --cli <path-to-euxis> [--root <repo>]

Runs the scan cold, then warm from the same cache, and fails unless both
SARIF files are byte-identical, every fingerprint is unique, and the
findings (rule, file, line, column) equal tests/golden-corpus/expected.json.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path


def scan(cli: str, root: Path, work: Path, sarif: Path) -> None:
    subprocess.run([cli, "scan", str(root / "tests/golden-corpus/corpus"),
                    f"--rules={root / 'data/rules/examples.yaml'}",
                    f"--cache-db={work / 'cache.sqlite'}", f"--sarif={sarif}", "--quiet"],
                   check=False, capture_output=True, text=True,
                   env={"HOME": str(work), "PATH": "/usr/bin:/bin"})


def findings(sarif: dict) -> list[dict]:
    out = []
    for result in sarif["runs"][0]["results"]:
        loc = result["locations"][0]["physicalLocation"]
        out.append({"rule": result["ruleId"],
                    "file": Path(loc["artifactLocation"]["uri"]).name,
                    "line": loc["region"]["startLine"],
                    "column": loc["region"].get("startColumn")})
    return sorted(out, key=lambda f: (f["rule"], f["file"], f["line"], f["column"] or 0))


def problems(cold: str, warm: str, expected: list[dict]) -> list[str]:
    if not cold:
        return ["the scan wrote no SARIF"]
    found = []
    if cold != warm:
        found.append("the warm (cached) run wrote different SARIF from the cold run")
    sarif = json.loads(cold)
    prints = Counter(r.get("partialFingerprints", {}).get("euxis.stable.v2")
                     for r in sarif["runs"][0]["results"])
    found += [f"fingerprint {fp} is shared by {n} findings" for fp, n in prints.items() if n > 1]
    actual = findings(sarif)
    found += [f"missing: {f}" for f in expected if f not in actual]
    found += [f"unexpected: {f}" for f in actual if f not in expected]
    return found


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cli", required=True)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    opts = parser.parse_args(argv)
    expected = json.loads((opts.root / "tests/golden-corpus/expected.json").read_text())["findings"]
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        cli = str(Path(opts.cli).resolve())
        texts = []
        for name in ("cold.sarif", "warm.sarif"):
            scan(cli, opts.root, work, work / name)
            texts.append((work / name).read_text() if (work / name).exists() else "")
    return report(problems(texts[0], texts[1], expected), len(expected))


def report(found: list[str], total: int) -> int:
    for line in found:
        print(line)
    if found:
        print(f"FAIL: golden corpus: {len(found)} problem(s)")
        return 1
    print(f"OK: golden corpus: {total} expected findings, cold and warm SARIF identical")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
