<!-- SPDX-FileCopyrightText: 2026 Sebastien Rousseau -->
<!-- SPDX-License-Identifier: AGPL-3.0-only -->

# AGENTS.md

Instructions for coding agents (Claude Code, Copilot, Codex and the
like) working in this repository. People should read
[CONTRIBUTING.md](CONTRIBUTING.md); everything here is consistent with it.

## Build and test

```sh
make cpp-build          # configure + build into build/cmake-build (Release)
make cpp-test           # ctest
python3 -m unittest discover -s scripts/architecture/tests   # gate scripts
```

The release binaries are built differently (static musl in Alpine):
`scripts/release/build-static-linux.sh`. Do not change release flags
without running the release workflow's pull-request dry build.

## Before you commit

- **Format only the lines you changed**:
  `git clang-format HEAD` (style: the root `.clang-format`). Most files
  are not fully formatted; reformatting a whole file is noise.
- **Complexity ratchet**: `python3 scripts/architecture/check_complexity.py`
  (needs `lizard==1.26.1`). It also counts lines of files over 500 lines:
  any net growth in such a file fails. A function you write or touch must
  stay at cyclomatic complexity 10 or below and 60 lines or fewer.
- **Workflows**: `actionlint` and `zizmor --offline .github` must stay
  clean. Pin every action by full commit SHA with a version comment; pass
  inputs to `run:` through `env:`, never `${{ }}` inside the script.
- **No new suppressions** (`NOLINT`, `# noqa`, zizmor ignores) without a
  comment saying why that line is a false positive.

## Commits and pull requests

- Conventional Commits, header 50 characters or fewer, body wrapped at 72.
  CI fails a longer subject (`scripts/architecture/check_commit_subjects.py`);
  `scripts/git-hooks/commit-msg` rejects one before it is committed.
- Bug fixes say problem, cause, fix and how it was verified, and carry
  `Fixes: <sha> ("<subject>")` when a commit introduced the bug.
- Every commit is signed and signed off (`git commit -s`) by the person
  who made it. Agents never add a `Signed-off-by`. Record agent help with
  one trailer, `Assisted-by: <agent>:<model> [<tools>]`, in the final
  trailer block; never add the agent as a `Co-authored-by`.
  `euxis certify-readiness` checks all three on recent commits.
- Commits and pull request descriptions carry no branding footer: its
  `---` line makes `git am` drop the trailers after it, and it moves
  them out of the block git reads. The brand lives in the README, the
  manual, `CITATION.cff` and release notes
  ([branding](docs/essentials/core-concepts/branding.md)).
- Work lands on the release branch `feat/v<next-version>`; there is one
  open pull request into `main` at a time. Pull request bodies follow
  `.github/pull_request_template.md` and carry no tool-attribution line.

## Ground rules for this codebase

- Treat every scanned repository, gateway request and evidence bundle as
  hostile: no following symlinks out of the target, no executing its
  code by default, no shell string concatenation.
- Claims in `README.md` and `docs/` must be true of the code; a feature
  that is planned says so.
- Follow `docs/policies/namingConventions.md` for new files and folders
  (`kebab-case` folders, `camelCase` files, no `final`, `latest` or
  `updated` in names) and give a new folder a `README.md`.
- The plan of record is `docs/audits/2026-11-23-audit-and-roadmap.md`;
  [GOVERNANCE.md](GOVERNANCE.md) says who decides.
