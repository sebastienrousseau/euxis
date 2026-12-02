#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Commit subjects are 50 characters or fewer (AGENTS.md).

    check_commit_subjects.py --base <sha> --head <sha>   # every commit in base..head
    check_commit_subjects.py --head <sha>                # that commit only
    check_commit_subjects.py --message-file <path>       # commit-msg hook

Characters are counted, not bytes. Merge commits are skipped (GitHub
writes their subject, "Merge pull request #N from ..."), and so are
commits by bot accounts such as Dependabot, as in the branding check.
A missing or all-zero base (a new branch) checks the head commit only.
A base the clone does not have (GitHub's "before" after a force-push)
is replaced by the merge-base with origin/main, or the head alone.

Exit codes: 0 every subject fits; 1 at least one is too long.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

LIMIT = 50


def git(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), *args], check=True,
                          capture_output=True, text=True).stdout


def is_commit(repo: Path, ref: str) -> bool:
    return subprocess.run(["git", "-C", str(repo), "cat-file", "-e", f"{ref}^{{commit}}"],
                          capture_output=True, check=False).returncode == 0


def usable_base(repo: Path, base: str | None, head: str) -> str | None:
    """`base` if the clone has it, else the merge-base with origin/main."""
    if not base or not base.strip("0"):
        return None
    if is_commit(repo, base):
        return base
    if is_commit(repo, "refs/remotes/origin/main"):
        return git(repo, "merge-base", head, "refs/remotes/origin/main").strip()
    return None


def commits(repo: Path, base: str | None, head: str) -> list[tuple[str, str]]:
    """(sha, subject) of the commits to check: no merges, no bots."""
    base = usable_base(repo, base, head)
    target = f"{base}..{head}" if base else f"-1 {head}"
    out = git(repo, "log", "--no-merges", "--format=%H%x00%ae%x00%s", *target.split())
    rows = [line.split("\0", 2) for line in out.splitlines() if line]
    return [(sha, subject) for sha, email, subject in rows if "[bot]" not in email]


def subject_of(message: str) -> str:
    """The first line that is not a git comment."""
    for line in message.splitlines():
        if not line.startswith("#"):
            return line.rstrip()
    return ""


def too_long(subject: str) -> str | None:
    if len(subject) <= LIMIT:
        return None
    return f"{len(subject)} characters (limit {LIMIT}): {subject}"


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo", type=Path, default=Path.cwd())
    parser.add_argument("--base")
    parser.add_argument("--head", default="HEAD")
    parser.add_argument("--message-file", type=Path)
    opts = parser.parse_args(argv)
    if opts.message_file:
        found = [("message", subject_of(opts.message_file.read_text(encoding="utf-8")))]
    else:
        found = commits(opts.repo, opts.base, opts.head)
    problems = [(sha, msg) for sha, subject in found if (msg := too_long(subject))]
    for sha, msg in problems:
        print(f"{sha[:12]}: {msg}")
    if problems:
        print(f"FAIL: {len(problems)} commit subject(s) over {LIMIT} characters; "
              "reword them (AGENTS.md)")
        return 1
    print(f"OK: {len(found)} commit subject(s) of {LIMIT} characters or fewer")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
