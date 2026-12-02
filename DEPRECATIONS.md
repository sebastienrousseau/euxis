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

### The gateway binds loopback and needs a real token

The gateway bound `0.0.0.0` by default and, without a configured token,
accepted any WebSocket client. It now binds `127.0.0.1` (and reads
`gateway.bind` and `gateway.port`, the documented keys, which it
ignored), refuses to start unless `gateway.auth.token.value` is at least
16 characters and not an unexpanded `${...}` placeholder, checks the
token when a WebSocket client connects instead of in each message, and
refuses browser origins not listed in `gateway.allowed_origins`.

**What to do:** set a real token (for example
`openssl rand -hex 32`); send it as `Authorization: Bearer <token>` when
opening the WebSocket (or `?token=` with `allow_query_param`), not in
messages; set `gateway.bind` or `host` to expose the gateway, behind a
TLS proxy; list web origins that must connect in
`gateway.allowed_origins`.

### Rule findings: fewer, and new fingerprints

A rule match used to produce a finding on every enclosing syntax node
(one hard-coded AWS key id gave 7 findings); it now produces one, on
the deepest matching node. `stable_fingerprint` (SARIF
`partialFingerprints`) is computed from the rule, path, enclosing symbol
and normalised matched text instead of the node kind and name.

**What to do:** expect lower finding counts from `euxis scan` and from
`check --sarif`. Baselines or suppressions keyed on fingerprints from
0.0.19 or earlier match nothing: regenerate them once with 0.0.20. From
then on fingerprints do not change when code moves or is reindented.

### Rule packs that loaded with silent fallbacks are refused

`euxis scan --rules=` used to load a rule with an unknown language
(running it on every language), an empty `pattern`, no pattern at all,
or a `metavariable-*` refinement it ignored. These are now load errors
with the file and line.

**What to do:** fix the named rule: use a language euxis knows (`c`,
`cpp`, `rust`, `go`, `python`, `js`, `ts`, `java`, ...), give it a
non-empty pattern, and drop `metavariable-*` keys until the engine
supports them.

