#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Every euxis command line in the docs must run on the built CLI.

    check_documented_flags.py --cli <path-to-euxis> [--root <repo>]

Sources: the README and the other top-level guides, docs/ (except the
dated records in docs/audits/ and docs/reports/), the man page source,
templates/, the shipped Action and .pre-commit-hooks.yaml. A command
line is a line of a shell code block, an inline code span, or a line of
a YAML or Groovy file that starts with `euxis` (also `./euxis`,
`/euxis`, `"$euxis"`), with backslash continuations joined. Optional
`[placeholders]` of a usage synopsis are dropped.

Every line must name a registered command (`euxis help`) or an alias,
and no code line may run `euxis-<command>`, a script-era name that no
binary provides (the command is `euxis <command>`).
On STRICT commands, whose parsers reject an unknown flag or a bad value
before they honour --help, the gate also runs `euxis <line> --help` in
an empty HOME and directory: exit 0 means the line parses, and nothing
ran. An inline code span is a mention (`euxis verify --key`), so only
its command is checked. The other commands ignore --help or unknown flags, so for them only
the command is checked; their flags were audited by hand in 0.0.20.
"""

from __future__ import annotations

import argparse
import os
import re
import shlex
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

STRICT = frozenset({"check", "triage", "review", "compare", "scan", "sbom",
                    "attest", "verify", "slopsquatting"})
ALIASES = frozenset({"quick", "deep", "diag", "metrics", "pb", "help", "version"})
SOURCES = ("README.md", "CONTRIBUTING.md", "AGENTS.md", "SECURITY.md",
           "DEPRECATIONS.md", "docs/**/*.md", "data/man/*.md", "templates/**/*",
           ".github/actions/**/*.yml", ".pre-commit-hooks.yaml")
EXCLUDED = ("docs/audits/", "docs/reports/")
SHELL_LANGS = frozenset({"", "bash", "sh", "shell", "console", "zsh", "fish",
                         "yaml", "yml", "groovy"})
# What a shell variable stands for when a line is run: the value a
# template passes, or a placeholder path.
VARIABLE_VALUES = {"--fail-on": "high", "--mode": "standard"}
BINARY = re.compile(r'"\$\{?(?:euxis|EUXIS)\}?"|(?<![\w/.-])\.?/euxis\b')
LINE = re.compile(r"^\s*(?:[$>-]\s+|(?:run|entry|script):\s*)?(?:sudo\s+)?euxis\s+(\S.*)$")
LEGACY = re.compile(r"^\s*(?:[$>-]\s+)?euxis-([a-z][a-z0-9-]*)(?:\s|$)")
OPERATORS = frozenset({"|", "||", "&&", ";", ">", ">>", "&", "<"})
ANSI = re.compile(r"\x1b\[[0-9;]*m")


@dataclass(frozen=True)
class Invocation:
    path: str
    args: tuple[str, ...]
    mention: bool = False  # an inline code span: only the command counts

    def __str__(self) -> str:
        return f"{self.path}: euxis {' '.join(self.args)}"


def source_files(root: Path) -> list[Path]:
    found = set()
    for pattern in SOURCES:
        found.update(p for p in root.glob(pattern) if p.is_file())
    return sorted(p for p in found
                  if not p.relative_to(root).as_posix().startswith(EXCLUDED))


def markdown_lines(text: str) -> list[tuple[str, bool]]:
    """Lines of shell code blocks, then inline code spans of the prose.
    Fences are matched line by line, so an indented fence in a list
    closes the block it belongs to."""
    lines, prose, lang = [], [], None
    for line in text.splitlines():
        fence = re.match(r"\s*(?:```|~~~)(.*)", line)
        if fence:
            lang = fence.group(1).strip().lower() if lang is None else None
        elif lang is None:
            prose.append(line)
        elif lang in SHELL_LANGS:
            lines.append((line, False))
    spans = re.findall(r"`([^`\n]+)`", "\n".join(prose))
    return lines + [(span, True) for span in spans]


def code_lines(path: Path) -> list[tuple[str, bool]]:
    """(line, is an inline mention) for every candidate line."""
    text = re.sub(r"\\\n\s*", " ", path.read_text(encoding="utf-8", errors="replace"))
    if path.suffix == ".md":
        return markdown_lines(text)
    return [(line, False) for line in text.splitlines()]


def resolve(token: str, previous: str) -> str:
    """A shell variable becomes a value its flag accepts."""
    if "$" not in token:
        return token
    return VARIABLE_VALUES.get(previous, "check" if previous == "euxis" else "placeholder")


def split_args(rest: str) -> tuple[str, ...]:
    lexer = shlex.shlex(rest, posix=True, punctuation_chars="|&;<>")
    lexer.whitespace_split = True
    lexer.commenters = "#"
    try:
        raw = list(lexer)
    except ValueError:  # an unbalanced quote: not a command line
        return ()
    args: list[str] = []
    for token in raw:
        if token in OPERATORS:
            break
        if not re.fullmatch(r"\[.*\]", token):  # an optional [placeholder]
            args.append(resolve(token, args[-1] if args else "euxis"))
    return tuple(args)


def invocations(root: Path) -> list[Invocation]:
    found = []
    for path in source_files(root):
        rel = path.relative_to(root).as_posix()
        for line, mention in code_lines(path):
            match = LINE.match(BINARY.sub("euxis", line))
            args = split_args(match.group(1)) if match else ()
            if args and re.fullmatch(r"[a-z][a-z0-9-]*", args[0]):
                found.append(Invocation(rel, args, mention))
    return found


def run(cli: str, args: list[str], timeout: int = 30) -> subprocess.CompletedProcess:
    with tempfile.TemporaryDirectory() as home:
        env = {"HOME": home, "PATH": "/usr/bin:/bin", "LANG": "C.UTF-8"}
        return subprocess.run([cli, *args], capture_output=True, text=True,
                              env=env, cwd=home, timeout=timeout, check=False)


def registered_commands(cli: str) -> set[str]:
    out = ANSI.sub("", run(cli, ["help"]).stdout)
    return set(re.findall(r"^  ([a-z][a-z0-9-]*)\s", out, re.M)) | ALIASES


def problem(cli: str, inv: Invocation, commands: set[str]) -> str | None:
    command = inv.args[0]
    if command not in commands:
        return f"'{command}' is not a euxis command"
    if inv.mention or command not in STRICT:
        return None
    result = run(cli, [*inv.args, "--help"])
    if result.returncode == 0:
        return None
    detail = (result.stderr.strip().splitlines() or ["(no message)"])[0]
    return f"does not parse (exit {result.returncode}): {detail}"


def legacy_lines(root: Path, commands: set[str]) -> list[str]:
    """Code lines that run `euxis-<command>` instead of `euxis <command>`."""
    problems = []
    for path in source_files(root):
        for line, mention in code_lines(path):
            match = None if mention else LEGACY.match(line)
            if match and match.group(1) in commands:
                problems.append(f"{path.relative_to(root).as_posix()}: {line.strip()}\n"
                                f"    no euxis-{match.group(1)} binary: use 'euxis {match.group(1)}'")
    return problems


def check(cli: str, root: Path) -> list[str]:
    commands = registered_commands(cli)
    problems, seen = legacy_lines(root, commands), {}
    for inv in invocations(root):
        key = (inv.args, inv.mention)
        if key not in seen:
            seen[key] = problem(cli, inv, commands)
        if seen[key]:
            problems.append(f"{inv}\n    {seen[key]}")
    return problems


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cli", required=True, help="the built euxis binary")
    parser.add_argument("--root", default=Path(__file__).resolve().parents[2], type=Path)
    opts = parser.parse_args(argv)
    problems = check(os.path.abspath(opts.cli), opts.root)
    for line in problems:
        print(line)
    total = len(invocations(opts.root))
    if problems:
        print(f"FAIL: {len(problems)} of {total} documented command lines do not run")
        return 1
    print(f"OK: {total} documented command lines name real commands; strict ones parse")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
