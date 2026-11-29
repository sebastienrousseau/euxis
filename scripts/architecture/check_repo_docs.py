#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Check the repository's policy and governance files.

    check_repo_docs.py [--repo-root <dir>]

- exactly one security policy, SECURITY.md at the root (GitHub shows
  .github/SECURITY.md first, so a second copy hides the root one);
- SECURITY.md points reporters at GitHub private vulnerability reporting;
- AGENTS.md, GOVERNANCE.md and SUPPORT.md exist and are not empty;
- CITATION.cff has the keys CFF 1.2.0 requires.

Exit 0 when every check passes, 1 otherwise (each problem on stderr).
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

PVR_PATH = "/security/advisories/new"
EXTRA_POLICIES = (".github/SECURITY.md", "docs/SECURITY.md")
GOVERNANCE = ("AGENTS.md", "GOVERNANCE.md", "SUPPORT.md")
CFF_KEYS = ("cff-version", "title", "message")


def problems(root: Path) -> list[str]:
    found = []
    policy = root / "SECURITY.md"
    if not policy.is_file():
        found.append("SECURITY.md is missing at the repository root")
    elif PVR_PATH not in policy.read_text(encoding="utf-8"):
        found.append(f"SECURITY.md does not link private vulnerability reporting ({PVR_PATH})")
    found += [f"{rel} duplicates SECURITY.md; keep one policy at the root"
              for rel in EXTRA_POLICIES if (root / rel).exists()]
    for name in GOVERNANCE:
        path = root / name
        if not path.is_file() or not path.read_text(encoding="utf-8").strip():
            found.append(f"{name} is missing or empty")
    cff = root / "CITATION.cff"
    if not cff.is_file():
        found.append("CITATION.cff is missing")
    else:
        text = cff.read_text(encoding="utf-8")
        found += [f"CITATION.cff has no {key}: key" for key in CFF_KEYS
                  if not re.search(rf"^{re.escape(key)}:", text, re.M)]
    return found


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo-root", type=Path,
                        default=Path(__file__).resolve().parents[2])
    args = parser.parse_args(argv)
    found = problems(args.repo_root)
    for line in found:
        print(f"ERROR: {line}", file=sys.stderr)
    if found:
        return 1
    print("OK: one security policy, governance files and CITATION.cff present")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
