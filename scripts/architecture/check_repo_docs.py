#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Check the repository's policy and governance files.

    check_repo_docs.py [--repo-root <dir>]

- exactly one security policy, SECURITY.md at the root (GitHub shows
  .github/SECURITY.md first, so a second copy hides the root one);
- SECURITY.md points reporters at GitHub private vulnerability reporting;
- AGENTS.md, GOVERNANCE.md and SUPPORT.md exist and are not empty;
- CITATION.cff has the keys CFF 1.2.0 requires;
- every SPDX-License-Identifier and package-manifest licence is the
  project's, AGPL-3.0-only;
- no file names an @euxis.co address: the domain has a null MX record
  (RFC 7505) and accepts no mail.

Exit 0 when every check passes, 1 otherwise (each problem on stderr).
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

PVR_PATH = "/security/advisories/new"
EXTRA_POLICIES = (".github/SECURITY.md", "docs/SECURITY.md")
GOVERNANCE = ("AGENTS.md", "GOVERNANCE.md", "SUPPORT.md")
CFF_KEYS = ("cff-version", "title", "message")
PROJECT_LICENCE = "AGPL-3.0-only"
SPDX = re.compile(r"SPDX-License-Identifier:\s*([A-Za-z0-9.+-]+)")
MANIFESTS = {"Cargo.toml", "pyproject.toml", "package.json"}
MANIFEST_LICENCE = re.compile(r'(?m)^\s*"?license"?\s*[:=]?\s*(?:\{\s*text\s*=\s*)?"([^"]+)"')
DEAD_ADDRESS = re.compile(r"[\w.+-]+@euxis\.co\b")
# History and the tests that exercise these checks may quote what they ban.
NOT_SCANNED = ("LICENSE", "CHANGELOG.md", "docs/audits/", "scripts/architecture/tests/")


def tracked_files(root: Path) -> list[str]:
    """Tracked paths when root is a git checkout, else every file under it."""
    out = subprocess.run(["git", "-C", str(root), "ls-files"], capture_output=True,
                         text=True, check=False)
    if out.returncode == 0 and out.stdout:
        return out.stdout.splitlines()
    return [str(p.relative_to(root)) for p in root.rglob("*") if p.is_file()]


def file_problems(root: Path, rel: str) -> list[str]:
    """Licence and contact problems in one file."""
    try:
        text = (root / rel).read_text(encoding="utf-8")
    except (UnicodeDecodeError, OSError):
        return []
    found = [f"{rel} declares {lic}; the project licence is {PROJECT_LICENCE}"
             for lic in SPDX.findall(text) if lic != PROJECT_LICENCE]
    if Path(rel).name in MANIFESTS:
        found += [f"{rel} declares licence {lic}; the project licence is {PROJECT_LICENCE}"
                  for lic in MANIFEST_LICENCE.findall(text) if lic != PROJECT_LICENCE]
    if DEAD_ADDRESS.search(text):
        found.append(f"{rel} names an @euxis.co address, which cannot receive mail")
    return found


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
    for rel in tracked_files(root):
        if not rel.startswith(NOT_SCANNED):
            found += file_problems(root, rel)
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
    print("OK: one security policy, governance files, CITATION.cff, one licence, no dead contacts")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
