#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Every relative link in the Markdown docs points at a file that exists.

    check_doc_links.py [--root <repo>]

Reads the top-level *.md files and docs/**/*.md (not the dated records
in docs/audits/ and docs/reports/), skips code blocks and inline code,
and checks each link without a scheme ("guides/x.md", "../y.md#part")
against the file system. Offline: external URLs are not fetched.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

EXCLUDED = ("docs/audits/", "docs/reports/")
LINK = re.compile(r"!?\[[^\]]*\]\(\s*<?([^)\s>]+)>?(?:\s+\"[^\"]*\")?\s*\)")
SCHEME = re.compile(r"^[a-zA-Z][a-zA-Z0-9+.-]*:")


def markdown_files(root: Path) -> list[Path]:
    files = sorted(root.glob("*.md")) + sorted((root / "docs").rglob("*.md"))
    return [p for p in files if not p.relative_to(root).as_posix().startswith(EXCLUDED)]


def prose(text: str) -> str:
    """`text` without fenced code blocks and inline code spans."""
    text = re.sub(r"^(```|~~~).*?^\1", "", text, flags=re.S | re.M)
    return re.sub(r"`[^`\n]*`", "", text)


def broken_links(path: Path, root: Path) -> list[str]:
    out = []
    for match in LINK.finditer(prose(path.read_text(encoding="utf-8", errors="replace"))):
        target = match.group(1).split("#", 1)[0]
        if not target or SCHEME.match(target):
            continue
        if not (path.parent / target).exists():
            out.append(f"{path.relative_to(root).as_posix()}: {match.group(1)}")
    return out


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    root = parser.parse_args(argv).root.resolve()
    files = markdown_files(root)
    broken = [line for path in files for line in broken_links(path, root)]
    for line in broken:
        print(line)
    if broken:
        print(f"FAIL: {len(broken)} broken relative link(s)")
        return 1
    print(f"OK: relative links resolve in {len(files)} Markdown files")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
