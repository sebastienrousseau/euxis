<!-- SPDX-FileCopyrightText: 2026 Sebastien Rousseau -->
<!-- SPDX-License-Identifier: AGPL-3.0-only -->

# Deprecations and breaking changes

Each entry says what changed, from which release, and what callers must
do. The CHANGELOG marks the same changes **Breaking**.

## 0.0.20

### Exit codes of `check`, `triage` and `review` follow the documented contract

| Outcome | Through 0.0.19 | From 0.0.20 |
|---|---:|---:|
| `TRUSTED`, `TRUSTED WITH GAPS` | 0 | 0 |
| No evidence collected | 2 | 1 |
| `CAUTION` | 1 | 2 |
| Failing evidence, `BLOCKED`, contradictory evidence | 1 | 3 |
| Verdict rejected at `--human-approve` | 1 | 3 |
| Policy violation (`--policy`) | 1 | 4 |
| Agent timed out, verdict short of trusted | 1 | 5 |
| Usage error | 2 | 64 |

**What to do:** a pipeline that only checks for zero keeps working. One
that treated 1 as "blocked" should treat 3 (and 4, 5) as failing and 2 as
advisory; one that treated 2 as "no evidence" should treat 1 as an
infrastructure error. The `exit_code` field of the `--ci` artifact
changes the same way. Details: `docs/reference/exit-codes.md`.

### Unknown flags are errors

`check`, `triage`, `review` and `compare` ignored flags they did not know,
and a second positional argument. Both are now usage errors (64), as is
`--format` without a value. A misspelled flag no longer runs a scan with
the flag silently dropped.

**What to do:** remove flags these commands do not list in `--help`.

### `--json`, `--fix` and `--format sarif` are gone from `check`

`check --help` listed `--json`, `--fix` and `--format sarif`, and the
command passed them to the playbook, which read none of them: they
never changed the output. They are now usage errors (64). `--json` is
also a global flag, which the CLI strips before any command runs, so
`euxis check --json` still runs and still prints no JSON.

**What to do:** use `--sarif <path>` for SARIF and `--ci` for the
verdict as JSON on stdout. There is no autofix.
