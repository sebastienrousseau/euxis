# Changelog

All notable changes to Euxis will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed
- **The manual lives at <https://docs.euxis.co/>**: it was served from GitHub Pages under `sebastienrousseau.com/euxis/`, a personal domain, while `euxis --help` metadata (`cli-schema.json`) and the man page already named `docs.euxis.co`. Cloudflare Workers now serves the manual on `docs.euxis.co` (`docs-site/wrangler.jsonc`, deployed by the Docs workflow on a release tag, with a noindex 404 page served with status 404 and the euxis favicon), and the README badge, `docs/README.md` and the Docs workflow point there; `sebastienrousseau.github.io/euxis/` and `sebastienrousseau.com/euxis/` redirect to it, page for page

### Fixed
- **A malformed lockfile no longer crashes a scan**: `parse_npm_lock` and `parse_pipfile_lock` caught only `json::parse_error`, so a number too large for a double (`out_of_range`) escaped and terminated euxis, and in package-lock.json so did a member of an unexpected type, such as an object for `lockfileVersion` (`type_error`). Both are now a `ParseError`. A `lockfileVersion` that is not an integer is now unsupported: it was converted to `int`, and a float beyond `int`'s range (such as `3.5e125`) was undefined behaviour. The same `parse_error`-only catch is widened to `json::exception` in the ten other places that parse JSON from files, model responses and the gateway's `/mcp` route. Found by the new fuzzers.
- **purl qualifiers with an empty key or value are dropped when parsing**, as the purl spec and `Purl::to_string()` already did, so a parsed purl round-trips.
- **Search no longer trips the edge rate limit**: the manual's search fetched every matching page to show a snippet, over 100 requests for a common word, which the `euxis.co` rate-limiting rule (100 requests per 10 s per IP) answered with a 10-second block on the whole site. `html_show_search_summary = False` lists the results without those fetches.

### Added
- **Fuzzing**: libFuzzer harnesses (`fuzz/`, `-DEUXIS_BUILD_FUZZERS=ON`, Clang) for the parsers that read untrusted input: Cargo.lock, go.sum, package-lock.json and Pipfile.lock (`libs/sca`), and purls (`libs/sbom`, with a round-trip check). The Fuzz workflow runs each for 60 s on every push and pull request and 30 min weekly, under ASan and UBSan, and keeps any crashing input.

## [0.0.20] - 2026-12-02

### Security
- **CI installs Python tools by hash**: four workflow steps ran `pip install` on a version pin (lizard, gcovr) or a requirements file of top-level pins (the Sphinx toolchain), so a dependency could change, or be replaced on PyPI, without a reviewed edit. Each now installs a lock file compiled by `uv pip compile --generate-hashes`, transitive dependencies included, with `--require-hashes`: `.github/requirements/lizard.txt` and `gcovr.txt`, and `docs/requirements.txt` (its direct pins moved to `docs/requirements.in`). This closes four OpenSSF Scorecard *Pinned-Dependencies* alerts
- **The skill sandbox fails closed and isolates** (**Breaking** for skills with a policy on hosts without nsjail): a skill with a sandbox policy ran unsandboxed when nsjail was missing; under nsjail, `deny_all` passed `--disable_clone_newnet 0`, which keeps the host network, and `--chroot /` showed the whole filesystem read-only; and every skill inherited euxis's environment, API keys included, with a deny list that missed `LD_AUDIT`, `GLIBC_TUNABLES`, `NODE_OPTIONS`, `PYTHONPATH`, `PYTHONSTARTUP` and `BASH_ENV`. Now a policy without nsjail is an error; the jail sees read-only binds of `/usr`, `/bin`, `/lib`, `/lib64` (and the runtime's own install prefix), the skill folder (writable only when the policy allows), a private `/tmp` and its own network namespace under `deny_all`; and every skill, sandboxed or not, gets an allowlisted environment (`PATH`, `HOME`, locale, `TERM`, `TMPDIR` and the skill's `EUXIS_*` values, minus loader and interpreter hooks), built before `fork()`. A new C++ CI job installs nsjail, runs skills in it (no network under `deny_all`; no `/home` or `/etc`) and fails if one of those tests is skipped (audit S5, S6)
- **Size caps on hostile files and responses**: a scanned repository could hand the parser a file of any size, and a remote agent or OSV.dev mirror a response of any size, all read whole into memory. `euxis scan` (and the scan behind `check --sarif/--evidence/--fail-on`) now skips files over 4 MiB, saying so on stderr; `--max-file-bytes=<n>` changes the limit. The a2a transport refuses responses over 8 MiB and the OSV.dev client over 32 MiB (`OsvClientConfig::max_response_bytes`): the transfer is cut off at the cap through `euxis::network::capped_post()`/`capped_get()`, not buffered first. Not yet capped: dependency lockfiles read by the SBOM, and the chat adapters', inference engines' and provider CLIs' HTTP responses, which come from configured services rather than the scanned code (audit S12)
- **The gateway is closed by default** (**Breaking**): it bound `0.0.0.0` and, without a configured token, accepted any WebSocket client; the token sat in each message, there was no Origin check (cross-site WebSocket hijacking), no message-size cap, and the HTTP body limit was checked after httplib had read the body. The shipped `gateway-e2e.json`, the default config, carried the literal token `${EUXIS_E2E_TOKEN}`, which nothing expands, so a default gateway accepted a token published in this repository. Now the gateway binds `127.0.0.1` and reads `gateway.bind` and `gateway.port`, the documented keys it ignored; it refuses to start (exit 1) without a token of at least 16 characters that is not a `${...}` placeholder; WebSocket clients are authenticated and Origin-checked when they connect (browser origins must be in `gateway.allowed_origins`; `?token=` only with `allow_query_param`), and a refused client's messages are never handled; messages over 1 MiB close the connection; oversized HTTP bodies are refused before they are read. See `DEPRECATIONS.md` (audit S8, S9)
- **Secret files are owner-only from the moment they exist**: the auth profile store (`~/.euxis/data/config/auth_profiles.json`, which holds provider tokens) and `euxis attest --keygen`'s private key were created under the umask and only then narrowed to 0600, so for a moment another user could open them, and the write followed a symlink planted at the path. Both now go through `write_secret_file()`: a new file next to the target, created with `O_CREAT | O_EXCL | O_NOFOLLOW` and mode 0600, synced, then renamed over the target, which replaces a symlink instead of writing through it. Tests run under umask 000 (audit S10)
- **`--run-verifiers` never runs a fork's code in CI**: with `--run-verifiers`, euxis runs the scanned repository's build and test commands, and nothing stopped a pipeline from passing it on a pull request from a fork. In CI for a pull or merge request from a fork it is now ignored, with a note in the output: GitHub Actions (the event's head repository is not the base; an unreadable pull-request event counts as a fork), GitLab (source project is not the target), Azure Pipelines (`SYSTEM_PULLREQUEST_ISFORK`) and Jenkins (`CHANGE_FORK`). A test scans a fixture whose `make check` writes a canary under a simulated fork pull request; the canary never appears, and a control test shows the same fixture does run for a same-repository pull request (**Breaking** for pipelines that relied on it for forks)
- **Provider CLIs get a minimal environment and read-only tools**: agents ran each provider's CLI with euxis's whole environment, so a CI token or cloud credential reached a tool that a scanned repository's text could steer. They now run through `env -u` for every variable outside an allowlist (`PATH`, `HOME`, locale, temp and XDG directories, proxies, CA bundles, `MISE_*`, `CLAUDE_CONFIG_DIR`, `OLLAMA_HOST`) plus the forwarded `OPENAI_API_KEY` and `GEMINI_API_KEY`; only variable names reach the argument list. Each CLI runs with read-only tools: claude with `--tools Read,Grep,Glob`, `--setting-sources user` (the scanned repository's `.claude` settings are not loaded) and `--strict-mcp-config` (nor its MCP servers), gemini with `--approval-mode plan`, opencode with its `plan` agent and aider with `--dry-run`. A prompt that starts with `-` can no longer be read as a flag: it follows `--`, or is `--message=`/`--prompt=` for aider and gemini. Agents still run in the repository's directory, because the playbook's prompts name the target and the agents read its files; an empty working directory, as the plan proposed, would leave them nothing to review
- **Provider CLIs leave nothing behind in the scanned repository**: every provider call now gets a scratch directory that euxis creates and removes, with whatever is in it, when the call returns; it is the CLI's `TMPDIR`. Every CLI but claude also runs inside it and sees only the prompt, so aider's history and cache files land there, and the scanned repository's own `.aider.conf.yml`, `.env`, `.gemini/` settings or `opencode.json` (which can start MCP servers, that is, run commands) are never loaded. claude, whose agents read the repository with read-only tools, keeps running in it with no session persistence; a real run left the directory empty. Only gemini loses anything: it could not read files before either, because of the `ask` bug below. A test runs a stub CLI that writes into its working directory: the repository stays untouched and the scratch directory is gone afterwards
- **The gemini provider ran interactively**: it called `gemini ask <prompt>`, but `ask` is not a gemini subcommand, so the CLI opened its interactive mode with "ask ..." as the first message and waited until the agent timed out. It now runs headless with `--prompt=`

### Changed
- **The scanner walks its code property graph in linear time**: `Graph::children`, `parent` and `descendant_count`, and the taint analyzer's data-flow expansion, scanned every edge of a file's graph per call. The graph now keeps a per-node edge index. A scan of `apps/` runs 4.0x faster on all cores (412 to 103 ms) and 2.2x faster on one; `libs/` 29% faster. Findings and SARIF are byte-identical
- **The gateway answers in microseconds, not 41 ms**: cpp-httplib leaves `TCP_NODELAY` off, so every response waited for the client's delayed ACK, capping the gateway near 560 requests/s; its listen backlog of 5 dropped connection bursts into 1 to 7 s retransmits; and builds that found Brotli compressed every response at quality 11, ~460 us of CPU each. All httplib users now build with `TCP_NODELAY`, a backlog of 1024 and no Brotli (gzip remains). On loopback, `GET /health` serves ~300k requests/s with p50 0.05 ms and p95 0.15 ms up to 4000 connections; p99 grows with connections (3 ms at 256, 27 ms at 4000) because 23 worker threads serve them
- **The `euxis-scan` action uses `actions/cache` v6.1.0** (**Breaking** for self-hosted runners older than 2.327.1): v5 moved the action to the Node.js 24 runtime; GitHub-hosted runners already qualify
- **Version**: Bumped to v0.0.20 in CMakeLists.txt (the CLI, SARIF, provenance and the manual read it from there), data configs, man page and docs
- **Commits and pull requests no longer carry the branding footer**: from 2026-12-02 the `---` / `THE ARCHITECT` / `THE ENGINE` footer is retired from commit messages and pull request descriptions. No project, style guide or tool treats branding as part of a commit message; the footer's `---` line makes `git format-patch | git am` drop every trailer after it, `Signed-off-by` included (tested with git 2.56.1); placed as the last paragraph it hides the trailers above it from git's parser (97 earlier commits in the author's repositories have a `Signed-off-by` git cannot parse); and, the same on every commit, it proves nothing. Removed: the `prepare-commit-msg` hook that appended it, the `pre-push` hook that required it in PR bodies, `scripts/architecture/check_commit_branding.py` and its CI step (the job is now `commit-messages`, *Commit subjects*), their tests, and the footer in `.github/pull_request_template.md`. The agent prompts (orchestrator, writer, gatekeeper and the security-boundaries and docs-branding protocols) now tell agents to keep it out of commits and PRs, to record their help as an `Assisted-by: <agent>:<model> [<tools>]` trailer and never to add `Signed-off-by`. The brand stays in the README, the manual, `CITATION.cff`, release notes and the CLI; `data/config/branding/signature.txt` keeps the wording for documents and release notes. Existing commits are not rewritten. If you installed the old hooks, delete `prepare-commit-msg` and `pre-push` from `.git/hooks/`. `docs/essentials/core-concepts/branding.md` explains where the brand lives now
- **The `commit_signing` gate checks what each commit proves** (**Breaking** under `--strict`): `certify-readiness` counted a commit as signed when `git log --format=%G?` gave `G` or `U` and checked nothing else. A commit in the window (`--commit-window`, default 20) now passes only with a good signature (`G`); a `Signed-off-by` chain as the Linux kernel defines it (at least one sign-off, one naming the author and the last naming the committer, by name or email, ignoring case, so Dependabot's `dependabot[bot] <support@github.com>` counts as its author's), read the same by `git log`'s `%(trailers)` and by `git interpret-trailers --parse` (which stops at a `---` line, as `git am` does); and every `Assisted-by:` line read as a trailer by both. The gate keeps its name, statuses and `window`/`signed`/`unsigned` data, and adds `signed_off` (commits with a valid chain), `assisted_by_not_trailer` and `merges`. A merge (more than one parent) is checked for its signature only, as the DCO app does: GitHub commits every merge made on github.com and never signs off. GitHub's merges show `G` only where its signing key is trusted. A cherry-picked Dependabot commit as Dependabot writes it still fails: its message has a `---` line above the trailers, so `git am` drops both sign-offs; remove that line when cherry-picking (`git cherry-pick -e -s`). The gate moves to `apps/cli/src/certification_commits.cpp`, which takes `gate_commit_signing` off the complexity baseline
- **Rule packs fail closed** (**Breaking**): the loader dropped an unknown language token (so the rule ran on every language), kept an empty or non-text `pattern:` as an empty literal (so the rule never matched), accepted a rule with no pattern, and only warned about `metavariable-pattern`/`metavariable-regex`, which the engine cannot evaluate (so the rule matched more than its author meant). Each is now a load error that names the rule and the line, and `euxis scan` prints it as `rules.yaml:4: rules[0]: rule 'x': unknown language 'klingon'`; so are `patterns`/`pattern-either` that are not a non-empty list (audit F3)
- **The scan cache keeps whole findings**: it stored a subset of each finding, so a warm run lost the taint flow's steps, the rule source, CWE details, fixes and snippets, and wrote different SARIF from a cold run; an unreadable entry counted as a hit with no findings; and the cache key covered only each rule's top-level pattern text, so editing a nested pattern, a language or a severity left stale results. Findings are now cached with `euxis::security::to_json()` and read back with `finding_from_json()`, which rejects anything malformed or out of range; an entry that does not read back is a miss and the file is scanned again; the key covers `canonical_text()` of each rule pack (every rule's id, message, severity, languages, whole pattern tree and metadata). A cold and a warm run write byte-identical SARIF, so `check --sarif` uses the cache again (audit F9)
- **One version, from CMakeLists.txt**: the CLI reported versions from a dozen literals: SARIF said `0.0.3` for `euxis scan` and `0.1.0` for `euxis slopsquatting`, attest provenance `0.1.0`, the gateway's MCP server `0.0.3`, and a release bump edited each by hand. `cmake/version.hpp.in` now generates `euxis/version.hpp` (`euxis::kVersion`, `EUXIS_VERSION`) from `project(euxis VERSION ...)`, and the CLI and gateway use it, so SARIF `tool.driver.version` is the release version. The scan cache key includes it, so a new release starts with a fresh cache. SARIF fingerprints move to the key `euxis.stable.v2`, as their algorithm changed. Still literal: the MCP client name the CLI sends to MCP servers and the frozen etx Qt app
- **A rule match is one finding, with an identity that survives edits** (**Breaking**): the rule engine reported a finding for every syntax node whose text contained the pattern, so one `AKIA…` key in a Python file gave 7 findings (the string, the assignment, the statement, the function body, the function, the module) and one `eval(` gave 5. A rule now fires on the deepest nodes that match, those with no matching child: one match, one finding, at the match. Two matches still give two. Each finding's `stable_fingerprint` is now a hash of the rule, the normalised path, the enclosing function or class and the whitespace-normalised matched text, plus an ordinal for identical repeats in the file: adding lines above a finding or reindenting it keeps its fingerprint, and two identical matches get different ones (they collided). Taint findings get the same treatment: their fingerprint hashed the sink's byte offset, so any edit above a flow changed it; it now hashes the rule, path, enclosing symbol and the source and sink names. Taint findings were also labelled `RuleSource::LlmInferred` although the analyzer is deterministic; they are now `EuxisCore` (audit F2). Finding counts and every fingerprint change once; see `DEPRECATIONS.md`
- **Exit codes follow the documented contract** (**Breaking**): `check`, `triage` and `review` returned 0, 1 for every non-passing verdict (including policy violations), and 2 for both "no evidence" and usage errors, against the codes `docs/reference/exit-codes.md` documents. They now return 0 trusted, 1 infrastructure error (no evidence), 2 advisory (`CAUTION`), 3 blocking (failing evidence, `BLOCKED`, a verdict rejected at `--human-approve`), 4 policy violation, 5 partial result after a timeout, and 64 for usage errors; the `--ci` artifact's `exit_code` matches. The mapping is one function, `verdict_exit_code()`, with a test per row. Migration notes in the new `DEPRECATIONS.md`
- **Unknown flags are usage errors** (**Breaking**): `check`, `triage`, `review` and `compare` silently dropped flags they did not know and any second positional argument, so a misspelled or not-yet-implemented flag (`--fail-on`, `--sarif`) ran a scan without it. Both now exit 64 with a message, as does `--format` without a value. The man pages list the new codes
- **One licence declaration: AGPL-3.0-only**: 52 files under `scripts/`, `docs/` and `.github/`, the SDK doc crate's `Cargo.toml` and the package template's `pyproject.toml` declared `AGPL-3.0-or-later`, while the shipped code in `libs/` and `apps/`, the README, the Homebrew formula and the released packages declared `AGPL-3.0-only`. Every file now declares `AGPL-3.0-only`. `scripts/architecture/check_repo_docs.py` fails on any other `SPDX-License-Identifier` or package-manifest licence, and on any `@euxis.co` address

### Added
- **The manual is published on release**: the README's *Docs* badge pointed at a GitHub Pages site that did not exist (404). `.github/workflows/docs.yml` builds the Sphinx manual and deploys it to <https://sebastienrousseau.github.io/euxis/> when a release is tagged (or on demand); Pages has to be turned on once with GitHub Actions as its source. Sphinx is the one doc system: the unused `docs/mkdocs.yml` is removed and `docs/README.md` no longer says MkDocs builds the site. The toolchain is pinned in `docs/requirements.txt`, and `docs/conf.py` reads the version from `CMakeLists.txt` instead of a literal. `docs/api/` documented a Python package layout (Python modules `cli`, `adapters`, `gateway`; a Textual TUI) that does not exist; it is replaced by one page on the C++ headers and the Doxygen target. `scripts/architecture/check_doc_links.py`, run with the docs build, fails on a relative link to a missing file; it found 11, now fixed (two pointed at a private document outside the repository). The build's warnings drop from 109 to 59; the rest are pages not yet in a table of contents (WP-R2)
- **A golden corpus gates the scanner**: `tests/golden-corpus/` holds six small files with one known issue per expected finding (a hard-coded AWS key id, two `eval` calls, a weak hash, `pickle.loads`, a Python and a Go command-injection flow) and one clean file; `expected.json` lists the seven findings, reviewed by hand. `scripts/architecture/check_golden_corpus.py`, run by C++ CI on every platform, scans it cold and then warm from the cache and fails unless the findings match exactly, the two SARIF files are byte-identical and every fingerprint is unique. Against the v0.0.19 binary it reports 25 problems
- **Commit subjects over 50 characters fail CI**: AGENTS.md set the limit and nothing checked it, so two commits of this release went over. `scripts/architecture/check_commit_subjects.py` runs in the commit-messages job (*Commit subjects*) on every pull request (all its commits) and push (what it added), skipping merge commits, which GitHub writes, and bot commits; `scripts/git-hooks/commit-msg` rejects a long subject before it is committed
- **`check`, `triage` and `review` write CI outputs**: `--sarif <path>` writes the findings of a deterministic scan (`euxis scan` with its built-in taint specs and reachability) as SARIF 2.1.0; `--fail-on <severity>` (`critical`, `high` by default, `medium`, `low`, `info`, `none`) makes a finding at or above it exit 3, and findings below it 2; `--sbom <path>` writes a CycloneDX 1.6 SBOM; `--evidence <path>` writes an evidence pack, a `.tar.gz` of `findings.sarif`, `sbom.cdx.json` and `metadata.json` that `euxis attest` signs and `euxis verify --artifact` checks. The process exits with the worse of the scan's code and the verdict's. The tarball is byte-for-byte determined by its files (fixed tar headers, stored gzip, no new dependency), and the scan's SARIF is the same across runs, cached or not. The shipped GitHub Action and the GitLab, Azure and Jenkins templates passed these four flags to a CLI that ignored them (and since the exit-code change, rejected them); they now work

- **Every documented command line is checked against the CLI**: `scripts/architecture/check_documented_flags.py` reads the euxis command lines of the README, the guides, `docs/` (not the dated records in `docs/audits/` and `docs/reports/`), the man page source, the CI templates, the shipped Action and `.pre-commit-hooks.yaml`, and fails when one names a command the CLI does not register, runs a script-era `euxis-<command>` name, or, for the commands whose parsers reject unknown flags (`check`, `triage`, `review`, `compare`, `scan`, `sbom`, `attest`, `verify`, `slopsquatting`), does not parse: it runs the line with `--help` appended in an empty home directory, so the parser checks every flag and value and nothing runs. C++ CI runs it after the build on every platform. The other commands ignore `--help` or unknown flags (some run when given `--help`), so only their names are checked; moving them to one strict parser is planned. To let the gate work, `check`, `triage`, `review` and `compare` now parse their arguments before honouring `--help`, so `euxis check --bogus --help` is a usage error (64). On the docs as they were, the gate failed 194 of 522 lines
- **`make cpp-sandbox-test` runs the sandbox tests locally**: they ran only in CI's sandbox job, which built nsjail inline. `scripts/sandbox/buildNsjail.sh` builds the pinned nsjail once into `build/nsjail` and `runSandboxTests.sh` runs the sandbox tests with it, failing on a skipped test; the CI job calls the same scripts

### Fixed
- **Sandboxed skills run under a version manager's Python or Node**: with a mise, asdf or pyenv shim first on `PATH`, the jail ran the shim, which needs its configuration under `$HOME` (hidden in the jail) and, under mise, crashed at the jail's memory limit. The executor now asks the runtime for its real executable before jailing it and runs that
- **The manual credits its author**: the Sphinx footer read "Copyright © <year>, Euxis Fleet". Every page now ends with `© <year> Sebastien Rousseau`, the name linked to <https://sebastienrousseau.com/>, from `docs/_templates/page.html` (furo escapes HTML in the `copyright` setting)
- **The CI sandbox job installs nsjail**: Ubuntu 24.04 does not package nsjail, so the job failed at `apt-get install` on every run. It now builds the nsjail 3.6 release from source, fetched by commit
- **`docs/reports/ci-workflows-documentation.md` is marked historical**: it described eight v0.0.3 workflows, the branding check among them, none of which exist; a note now says so and lists the current ones
- **The docs run the commands they show**: the first run of the documented-command gate found 194 lines that could not run. About 170 called an agent by name (`euxis debugger "..."`), which no command does: the pages that do so now open with a dated status note saying the syntax is planned and what runs agents today, and their examples are plain text. 230 lines ran script-era names (`euxis-squad`, `euxis-dispatch`, `euxis-cortex` and the like) that no binary provides; they now run `euxis squad` and so on. `docs/reference/cli-reference.md` described `euxis verify` as a removed release-gate runner; it now documents the bundle verifier. Two of the four pre-commit hooks ran commands that do not exist (`euxis secrets`, `euxis sbom-gate`) and are removed, and the slopsquatting hook passed every staged manifest to a command that takes one target, so it failed whenever two changed; it now scans the repository. The docs also showed `--provider` on `triage` and `combo run`, `--provider-verbose` on `check`, `--local-only`, and the `EUXIS_API_TIMEOUT` and `EUXIS_MAX_PARALLEL` variables, none of which exist (local-only mode is the `EUXIS_LOCAL_ONLY` variable); `provider-strategy.md` said routing decisions are written to the verdict artifact, which they are not. Those passages now say what exists (`EUXIS_DEFAULT_CODING_PROVIDER`, the time budgets) or what is planned. A broken fence in `troubleshooting.md` that turned half the page into a code block is fixed
- **Installed euxis runs its main commands**: `check`, `triage` and `review` read their playbook and agents from `~/.euxis/data`, and the release tarball, `.deb`, `.rpm`, Homebrew formula, container image and one-line installer shipped only the binary, so on a fresh machine every one of them printed "Invalid Manifest" and exited 1 (confirmed on the published v0.0.19 tarball). Every channel now ships `data/` as `share/euxis/data` beside the binary (`/usr/share/euxis/data` in the packages, `pkgshare` in Homebrew, `/share/euxis/data` in the image, `~/.local/share/euxis/data` from the installer), and on its first command the CLI copies it into the data folder, where run history is also written. An upgrade adds the new release's new files and never overwrites one; a data folder euxis did not seed, such as a source checkout, is never written to; symlinks in the shipped folder are not followed. The release workflow checks the seeding on the tarball of every target and on the installed `.deb`, and the formula's test does the same. The installer refuses Intel macOS, for which no binary is built, instead of failing on a missing download, and checks the SHA-256 with `sha256sum` where `shasum` is missing. The README's `.deb` and `.rpm` commands downloaded file names that releases do not use (404); they now use `gh release download`
- **The CI templates run**: the GitLab and Jenkins templates ran a shell script inside the release image, which is `FROM scratch` and has no shell, and passed flags nothing implements (`--gitlab-codequality`, `--junit`); every template and the Action ran `euxis forensic`, which is not a command. The GitLab and Jenkins jobs now download the static release binary and check its SHA-256, `forensic` runs `review --forensic`, and exit 2 (advisory) is a warning (GitLab `allow_failure`, Jenkins `UNSTABLE`, Azure and the Action a warning annotation) while any other non-zero code fails. The Azure template passes its parameters through the environment, and the Action reports `exit-code` and no longer lists a `darwin-amd64` binary that releases do not build
- **`euxis scan --fail-on=none` no longer blocks on every finding**: a threshold of none counted every finding as at or above it, so the scan exited 3 whenever it found anything. None now blocks nothing and findings are advisory (2)
- **`--json`, `--fix` and `--format sarif` are no longer accepted by `check`** (**Breaking**): `check --help` listed them and the playbook read none of them. They are usage errors (64); see `DEPRECATIONS.md`. `compare` rejects the CI output flags instead of ignoring them
- **The evidence-pack docs describe the pack that exists**: `docs/evidence-packs/anatomy.md` listed SPDX, OpenVEX and compliance-overlay files that nothing wrote, and `verifying-a-bundle.md` said a re-run reproduces the signed tarball's digest. They now list the three files `--evidence` writes, and say a re-run reproduces `findings.sarif` but not the tarball, whose SBOM has a fresh serial number and timestamp
- **The docs no longer call evidence packs Sigstore-signed**: the two blog posts and the architecture docs described evidence packs as keyless-signed with Fulcio certificates and Rekor entries and verifiable by any Sigstore tool. Evidence packs are Ed25519-signed in the Sigstore Bundle layout and checked with `euxis verify --key`; keyless signing is planned. Each post opens with a dated status note, every sentence about euxis's own signing now says what ships and what is planned, and the *No retracted claims* gate rejects the phrase <!-- lint-retracted-ok -->
- **Conduct reports have a working channel**: `CODE_OF_CONDUCT.md` sent them to `security@euxis.co`, which cannot receive mail. Reports now go through GitHub: **Report content → Report to repository admins** on the comment, issue, pull request or discussion, or GitHub's abuse form for anything else or a report about the maintainer. There is no email address for conduct reports. The API design document's example contact moves from `api@euxis.co` to the issue tracker

## [0.0.19] - 2026-11-29

### Security
- **Every GitHub Action is pinned by commit SHA**: the 62 `uses:` references in the workflows and the shipped `euxis-scan` Action named a moving tag (`@v4`) and the Bencher CLI a branch (`@main`), so whoever could move a tag could run code in CI with the job's token. Each now names a full commit SHA with its version in a comment; Bencher moves to v0.6.17. Dependabot keeps them current, now also in `.github/actions/*`, and waits 7 days before proposing any new version (security updates are not delayed)
- **Workflow tokens are read-only unless a job needs more**: every workflow defaults to `contents: read`, and only the jobs that sign, attest, upload or publish ask for `id-token`, `attestations`, `security-events`, `packages` or `contents: write`. `release.yml` granted all three write scopes to every job, and `cpp.yml` had no permissions block. The reusable scan workflow drops `id-token: write`, which verifying a signature does not need. No checkout keeps its credentials in `.git/config` (`persist-credentials: false`)
- **The `euxis-scan` Action no longer expands inputs inside its scripts**: `mode`, `target`, the output paths, `fail-on` and `version` were written into `run:` blocks with `${{ }}`, so a crafted input (for example a branch name passed through) could run shell commands in the caller's job. They now reach the scripts as environment variables, as do the Bencher matrix values and the reusable workflow's summary fields. zizmor reports no finding on `.github/` apart from the self-reference fixed next
- **The container image is signed and carries build provenance**: the release pushed `ghcr.io/sebastienrousseau/euxis` with buildx's own provenance and SBOM but no signature. The docker job now signs the pushed digest with cosign (keyless) and attests it with `actions/attest-build-provenance`, pushed to the registry. Check an image with `cosign verify ghcr.io/sebastienrousseau/euxis:<tag> --certificate-identity-regexp '^https://github\.com/sebastienrousseau/euxis/' --certificate-oidc-issuer https://token.actions.githubusercontent.com` and `gh attestation verify oci://ghcr.io/sebastienrousseau/euxis:<tag> --owner sebastienrousseau`
- **`euxis verify` checks the keyid**: a bundle signed by the trusted key passed even when its key hint, or the signature's `keyid`, named a different key, so a bundle could claim one signer while being checked against another. Both must now be empty or equal the trusted key's keyid (BLAKE2b-256 of the key); a mismatch is a policy violation (exit 4). `verify_envelope()` in `libs/attest` applies the same rule to signature keyids
- **Vulnerability reports reach the maintainer**: both security policies sent reporters to `security@euxis.co`, and euxis.co publishes a null MX record (it accepts no mail), so every report bounced. `SECURITY.md` now sends reports to GitHub private vulnerability reporting (enabled on the repository), and `docs/guides/troubleshooting.md` does the same. There is one policy: `.github/SECURITY.md`, which GitHub showed instead of the root file and which listed v0.0.9 as supported, and `security-policy.json`, which nothing read and which named scanners the project does not run, are removed. The policy supports only the latest release, states the 7-day acknowledgement and 30-day assessment targets of the family's standards, and lists the open limitations (no sandbox without nsjail, `deny_all` keeping host networking, the gateway's default bind and token-less WebSocket, `verify` without Sigstore) instead of claiming controls that do not exist

### Added
- **Governance files and a check that keeps them**: `AGENTS.md` (the repository's rules for coding agents; `.github/copilot-instructions.md` now points to it), `GOVERNANCE.md`, `SUPPORT.md` and `CITATION.cff` (valid CFF 1.2.0), with SPDX headers as the family's standards ask. `scripts/architecture/check_repo_docs.py`, run by Architecture and Quality Gates, fails when a second `SECURITY.md` appears, when the policy does not link private vulnerability reporting, or when a governance file is missing or empty
- **Workflow lint and OpenSSF Scorecard**: `workflow-lint.yml` runs actionlint 1.7.12 and zizmor 1.32.0 (`--offline`) on every pull request and push to `main`, each installed by exact version and checked against a pinned SHA-256. `scorecard.yml` runs `ossf/scorecard-action` v2.5.0 weekly, on `main` and on branch-protection changes, uploads its SARIF to code scanning and publishes the result to the Scorecard API
- **Releases verify themselves after publishing**: a final `verify` job runs those two image checks, then downloads every release asset and checks `SHA256SUMS` (its signature and each digest) and each archive's, SBOM's and package's cosign bundle and build provenance. A failure fails the release run
- **A CycloneDX SBOM for every release archive**: `euxis-<tag>-<target>.cdx.json`, signed and attested like the archive. `scripts/release/build_sbom.py` lists what the build used: each FetchContent checkout with its tag and commit, and the statically linked system libraries with their exact Alpine (`apk info -v`) or Homebrew versions. Test-only dependencies (googletest, benchmark) stay listed as `scope: excluded`. The output is deterministic
- **`.deb` and `.rpm` packages are attached to releases**: `scripts/release/package-linux.sh` wraps the static musl binary of the tarball as `/usr/bin/euxis`, so the packages declare no dependencies and run on any distribution of their architecture. The job installs the `.deb`, unpacks the `.rpm`, runs both binaries, and signs and attests both packages. Through v0.0.18 the job compiled a separate glibc binary whose packages declared none of the libraries it loads, and threw them away
- **The Homebrew formula is generated**: `scripts/release/render_formula.py` renders `euxis.rb` from the release's `SHA256SUMS`, the release attaches it, and the `homebrew` job opens a pull request with it on `sebastienrousseau/homebrew-tap` when a `TAP_PUSH_TOKEN` secret is set

### Changed
- **The README says what ships**: it claimed sixteen-odd compliance frameworks, a Sigstore-signed bundle and measured scan times. It now names what exists (SOC 2 and ISO 27001 readiness checklists, CWE and OWASP Top 10 (2025) tags), says the bundle is signed with a self-signed Ed25519 key in the Sigstore Bundle layout with keyless signing planned, and gives the 45-second, 3-minute and 10-minute figures as the time budgets they are (the forensic budget was given as about 3 minutes). The *No retracted claims* gate now rejects the two retracted phrases. The check that every documented flag parses lands with the CI-contract work in 0.0.20, because `check` does not accept those flags yet <!-- lint-retracted-ok -->
- **One cosign everywhere, v3.1.4**: `sigstore/cosign-installer` v4 installs cosign v3 unless told otherwise, and the release jobs pinned v2.4.1 while publish and the supply-chain job took the default, so a bundle signed by one would have been checked by the other. Every install now pins v3.1.4, which signs Sigstore v0.3 bundles and still verifies the bundles of earlier releases. The supply-chain job signs its SBOM into a bundle (`sbom.spdx.cosign.bundle`), which cosign v3 requires, instead of a separate signature and certificate
- **Dependency updates**: actions `upload-artifact` 7.0.2, `attest-build-provenance` 4.2.2 (now a wrapper over `actions/attest`, same inputs), `cosign-installer` 4.1.3, `scorecard-action` 2.6.0 and `sbom-action` 0.24.3, in the workflows and the shipped Action; the reusable scan workflow's Action pin moves to the v0.0.19 merge; Python lower bounds `requests` 2.34.2, `anyio` 4.16.0, `certifi` 2026.11.20, `idna` 3.20 and `pyyaml` 6.0.4
- **Version**: Bumped to v0.0.19 across CMakeLists.txt, engine, lifecycle, TUI, data configs, man page and docs
- **The formula in the repository is a render of v0.0.18**: it pointed at v0.0.16 and still declared the brotli, libsodium and openssl@4 dependencies that macOS binaries dropped in v0.0.17. A unit test checks that the checked-in copy is a render, never a hand edit
- **Nothing under `build/` is tracked**: `.clang-format` moves to the repository root, where `clang-format` and `git clang-format` find it without `--style=file:build/.clang-format` (the Makefile's `cpp-format` follows). `build/.clang-tidy` (an older copy of the root `.clang-tidy`, which is the one clang-tidy reads) and `build/vcpkg.json` / `build/vcpkg-configuration.json` (version 0.0.10; vcpkg reads a manifest only from the source root, so these were never used) are removed, and `.gitignore` ignores all of `build/`
- **Coverage Floor and Supply Chain Integrity run on pull requests**, so both can be required checks. Coverage ran only after merge, which is how the drop fixed in 271aabc reached `main`. The supply-chain job generates the SBOM on pull requests and signs it on pushes, and its signature check now accepts only this repository's `supply-chain.yml` identity instead of any `https://github.com/` workflow
- **Releases are published with `gh release`** instead of `softprops/action-gh-release`: one less third-party action holding `contents: write`. Each asset is listed once, from one list that also feeds the notes' Checksums section
- **The branding signature points at the GitHub repository**: the engine line of `data/config/branding/signature.txt` ends in `https://github.com/sebastienrousseau/euxis` instead of `https://euxis.co`, which downstream PR signature checks (dotfiles `pr-signature.yml`) require. The PR template, `docs/essentials/core-concepts/branding.md`, `docs/user-guide.md` and the docs-branding, gatekeeper and writer agent prompts now show the current `THE ARCHITECT` / `THE ENGINE` footer; they still showed the retired "Designed by / Engineered with" wording and the euxis.co URL

### Fixed
- **The pre-push hook checks the footer from the signature file**: `scripts/git-hooks/pre-push` accepted a PR body only if it contained the strings `Sebastien Rousseau` and `euxis.co`, so it rejected every PR carrying the new footer and passed one carrying the old footer. It now requires every line of the repository's `data/config/branding/signature.txt` (or the installed `$EUXIS_HOME/config/branding/signature.txt`), lists the missing lines, and fails when neither file exists or the file holds no footer lines (as `check_commit_branding.py` does)
- **The prepare-commit-msg hook appends the footer once**: it skipped messages containing `Engineered with Euxis`, a string the current footer does not have, so an amend or reword appended the footer a second time. It now skips a message that already holds every line of the signature file

## [0.0.18] - 2026-11-26

### Security
- **Certification reads and runs only files inside the target**: `certify-readiness` followed symlinks planted in the target repository. The docs gate read `README.md` and `docs/**/*.md` through a link (so `~/.ssh/id_*`, or `/dev/zero` as an unbounded read), the security gate and evidence collection did the same for `.gitignore` and `CMakeLists.txt`, and the unit-test gate executed a `build/tests` linked to a binary outside the repository. Every read and test-binary probe now requires a regular file whose canonical path is under the target; links that stay inside the repository keep working
- **Scans never follow a symlink out of the target**: `euxis scan`, the SCA lockfile scanner, the skill static analyzer and certification quality-risk read files a hostile repository linked to from outside itself (`~/.ssh/id_*`, `~/.aws/credentials`) into findings, SBOMs and reports. They now accept only regular files and never follow a link
- **Gateway store ids are validated**: `POST /api/sessions` used `session_id` and `run_id` from the request body as file names, so `../../x` or an absolute path created or appended `.jsonl` files outside the session store. Ids must be 1 to 128 characters of `[A-Za-z0-9_:-]`; anything else is a 400, and every store read and write checks the id again

### Changed
- **Release notes follow the standards**: the release workflow titles each release `euxis <version>` (v0.0.15 and v0.0.16 were titled with the bare tag) and composes its notes with `scripts/release/compose_notes.py`: hand-written highlights from `.github/releases/<tag>.md`, then What's Changed, Checksums of every attached asset and the Full Changelog link. Publishing fails if a piece is missing. The notes of v0.0.12, v0.0.14, v0.0.15 and v0.0.16 were rebuilt the same way
- **Version**: Bumped to v0.0.18 across CMakeLists.txt, engine, lifecycle, TUI, data configs, man page and docs

### Fixed
- **Coverage builds count atomically**: tests run code on several threads, and gcov's plain counter increments raced, so gcovr aborted on a negative hit count (`libs/core/src/delegation.cpp:32` on CI) and the Coverage Floor job failed on main. Coverage builds now compile with `-fprofile-update=atomic`

## [0.0.17] - 2026-11-26

Covers every release after 0.0.9 up to 0.0.17 (v0.0.10 to v0.0.16 were tagged without their own sections here).

### Security
- **The claude provider uses your Claude Code login, never an API key**: euxis read Claude Code's OAuth token only from `~/.claude/.credentials.json`, which macOS does not use (it keeps the login in the Keychain), so every claude agent fell back to `ANTHROPIC_API_KEY` and, without one, failed with "No Anthropic auth found." while the run still reported a verdict. The claude provider (and its `anthropic` alias) now always runs the `claude` CLI, which uses its own logged-in session, with `ANTHROPIC_API_KEY` and `ANTHROPIC_AUTH_TOKEN` removed from its environment; an auth passed in by the caller is ignored. Without the CLI on PATH the agent fails with a message saying to install Claude Code and run `claude` to log in. The pre-flight probe no longer reports "Native API Key Active" for claude. The direct Anthropic HTTP path (`execute_claude`, `resolve_anthropic_token`) is removed. **Breaking:** runs that authenticated claude with `ANTHROPIC_API_KEY` alone must install Claude Code and log in
- **`euxis verify` requires a trusted key**: without `--key` it verified the signature against the public key embedded in the bundle, which whoever made the bundle chose, so a bundle signed with any key passed with exit 0. `--key` is now required and the embedded key is never used. `verify` also rejects any DSSE payloadType other than in-toto, prints the keyid of the trusted key rather than the bundle's unverified hint, and states that the transparency log is not checked. New `--artifact=<path>` checks the file's sha256 against the signed statement's subjects (exit 4 on mismatch). **Breaking:** scripts calling `euxis verify <bundle>` without `--key` now fail
- **Scanning no longer runs the scanned repository's code by default**: `check`, `triage`, `review` and `playbook` ran the repo's own build and test commands (`cargo test`, `npm test`, `go test`, `make check`, or the `.euxis.yaml` `verify:` list) to back agent claims, so scanning an untrusted pull request executed its code on the runner. That now happens only with the new `--run-verifiers` flag; without it euxis prints that claim verification was skipped. **Breaking:** runs that relied on claim verification must add `--run-verifiers`
- **Memory store encryption runs on every CPU**: `EncryptedMemoryStore` seals new entries with XChaCha20-Poly1305 (libsodium, random 24-byte nonce) and records the algorithm in each entry's `alg` field. It used AES-256-GCM, which libsodium only provides with AES instructions, so it failed on Linux arm64 (no arm64 AES-GCM in Ubuntu's libsodium 1.0.18), on x86 CPUs without AES-NI and on the Raspberry Pi. Older entries (no `alg`) stay readable where AES is available; `migrate_legacy_entries()` re-encrypts them atomically, all or nothing, keeping unparsable lines verbatim. AES-GCM calls now return `CryptoError::Unsupported` instead of a generic failure where the CPU lacks AES instructions, and the crypto library initialises libsodium itself (before `sodium_init()`, libsodium reports AES-GCM as unavailable). The performance suite adds `crypto_throughput_xchacha` and registers the AES-GCM benchmarks only on CPUs with AES instructions
- `data/config/requirements/requirements.txt` drops chromadb, whose releases through 1.5.9 (the latest) have unfixed advisories (GHSA-xph7-9rjv-w5fr, GHSA-2wm9-hf6c-p5cr, GHSA-36p7-vc44-83pf); only `docs/benchmarks/performance-verification.py` uses it, and it reports `RECALL_ERROR` without it.

### Added
- **SARIF Output**: `--format sarif` flag for CI/CD integration with GitHub/GitLab security tabs (SARIF v2.1.0)
- **Autofix Suggestions**: `--fix` flag requests targeted fix suggestions from agents, output as unified diffs
- **LSP Diagnostics Bridge**: `euxis lsp` subcommand emits LSP-compatible diagnostics JSON for IDE integration
- **Language Detection**: Explicit language/framework detection via file extensions and config files (package.json, Cargo.toml, go.mod, pyproject.toml, etc.)
- **Man Page**: `data/docs/man/euxis.1` covering all commands, options, environment variables, and exit codes
- **Documentation Guides**: certify-readiness, forensic-mode, and provider-strategy user guides
- **CLI Surface Layer**: Verb-first Core command group (`check`, `triage`, `review`, `compare`, `stats`, `policy`) as the primary user-facing interface
- **Certification Readiness** (`certify-readiness`): 18-domain certification assessment with framework overlays (general, SOC2, ISO 27001), 5 hard gates, quality risk analysis, and structured JSON artifacts
- **Provider Strategy Routing**: Semantic task classification with 11 task classes routing to optimal providers (OpenAI for research, Claude for coding, Gemini for security, Ollama for local). Configuration via `data/config/provider_strategy.json`
- **Forensic Mode Routing**: `route_forensic()` with per-agent overrides — opus for critical agents (architect, strategist, investigator, sentinel, reviewer), sonnet for support agents, gemini-pro for research agents
- **Benchmark Suite**: Deterministic `--stats` and `--compare` test fixtures with synthetic verdict history (12 entries, 5 compare tests, 7 stats tests)
- **Command Aliases**: `quick`→triage, `deep`→review, `diag`→doctor, `metrics`→stats, `pb`→playbook
- **Shell Completions**: Tab completion for Bash, Zsh, and Fish (`data/config/completions/`)
- **Help Smoke Tests**: 9 snapshot-like tests verifying help output stability for all Core commands
- **Policy Command**: Standalone policy inspection (`show`), validation (`validate`), and enforcement (`check`) without requiring a full playbook run
- **Lifecycle Commands**: `install`, `update`, `upgrade`, `uninstall`, `self` for installation management

### Changed
- **Directory Restructuring**: `cmd/`→`apps/`, `pkg/`→`libs/`, `internal/platform/`→`libs/platform/`, `build/cmake/`→`cmake/`
- **Agent Tier Promotions**: sentinel, strategist, and investigator promoted from fleet to core tier for Reason-class model routing
- **Version**: Bumped to v0.0.17 across CMakeLists.txt, engine, lifecycle, TUI, data configs, man page and docs. The releases tagged v0.1.2 and v0.1.3 are now v0.0.10 and v0.0.11; the v0.1.x line is retired
- **Homebrew formula**: Points at the v0.0.16 release assets and checksums, and declares the Homebrew libraries the macOS binary links (brotli, libsodium, openssl@4); the Linux binaries are static and need none
- **Help Output**: "Core" group now appears first in `euxis --help`, before System/Fleet/Knowledge groups
- **README**: Rewritten with accurate C++23 build instructions, provider strategy overview, and complete Core commands table
- **CONTRIBUTING.md**: Updated for C++23 workflow (CMake/GCC prerequisites, `make cpp-test`, AGPL-3.0 license, commit signing required)
- **Documentation**: User guide, quick start, and CLI reference updated to use Core commands as primary examples; all stale `cmd/`/`pkg/` path references updated
- **Test Suite**: 1115 tests (up from 961), all passing
- **CI Workflows**: Fixed stale artifact paths, added `cpp-bench` and `cpp-clang-tidy` Makefile targets, bumped release refs to v0.0.10
- **TEMPLATE_CONFORMANCE**: Updated all 16 test path references from `euxis-cpp/` to `apps/`/`libs/`
- **Data Config Versions**: Bumped `registry.json`, `squads.json`, `router.json`, `capabilities.json`, `codex.json` from v0.0.3 to v0.0.18
- **Documentation**: Updated ~40 doc files from v0.0.4 footers/badges to v0.0.10, fixed `euxis-cpp/` monorepo paths to `apps/`/`libs/`

### Security
- **SSE Buffer Race (CRITICAL)**: Removed static SSE buffer in `execute_claude()` — was shared across concurrent streams causing data corruption
- **Thread Safety**: Replaced `std::thread::detach()` with managed `std::jthread` vector in fleet orchestration — prevents use-after-free on early exit
- **Shell Injection**: `shell_interactive()` now uses `Process::run()` instead of `std::system()`, inheriting setsid/timeout/kill-group protections
- **Audit Log Permissions**: Audit files created with 0600 mode (was 0644 world-readable)
- **Credential Gitignore**: Added `auth_profiles.json` to `.gitignore`
- **libsodium Init**: Added `sodium_init()` call at program start — required for defined HMAC behavior
- **Token Expiration**: `verify_capability_token()` now rejects expired tokens (was ignoring `expires_at` field)
- **Sandbox Hardening**: Added `execveat`, `memfd_create`, `userfaultfd` to seccomp blocklist; replaced raw `new[]`/`delete[]` with `std::unique_ptr`
- **MCP Env Sanitization**: Environment variables passed to MCP subprocesses validated against allowlist, shell metacharacters rejected
- **PII Filter**: Added patterns for JWTs, SSNs, and credit card numbers
- **CWE-78 Mitigation**: `shell_interactive()` rejects shell metacharacters (`$(`, `` ` ``, `;`, `&&`, `||`, `|`, `>>`, `<<`) with 12 new tests
- **SOUP Register**: Formal Software of Unknown Provenance classification for all 9 dependencies per IEC 62304 (`docs/compliance/soup-classification.md`)
- **Software Validation Procedure**: ISO 13485 SVP with traceability matrix, release checklist, and non-conformance handling (`docs/compliance/software-validation-procedure.md`)
- **C++ CI**: the `ubuntu-22.04` build leg is dropped. It could only install g++-14 from the ubuntu-toolchain-r PPA, whose Launchpad outages kept main red, and the release binaries need glibc 2.38 (Ubuntu 24.04) to run. No workflow adds that PPA any more; g++-14 comes from the 24.04 archive
- **SAST**: `.clang-tidy` config with security-focused checks (bugprone-*, cert-*, concurrency-*, use-after-move as error)
- **Credential Exclusion**: `.gitignore` expanded with `.env*`, `*.key`, `*.pem`, `credentials*`, `*.p12`, `*.pfx`, `*.keystore`

### Fixed
- **Static Linux binary crashed on an unresolvable host**: IXWebSocket v11.4.4 passed a null pointer to `freeaddrinfo` after a failed DNS lookup. glibc ignores that; musl dereferences it, so the static musl build segfaulted whenever a WebSocket host did not resolve. IXWebSocket is now patched at fetch time (`cmake/patches/ixwebsocket-null-addrinfo.patch`, applied once by `cmake/ApplyPatch.cmake`), and `DnsLookupTest.UnresolvableHostFailsCleanly` covers it
- **Release packaging**: the .deb/.rpm job caps its build at `--parallel 2` (an unbounded `make -j` got it killed on v0.0.12), builds arm64 on the arm64 runner, and runs on pull requests that change `release.yml`
- **Release binaries**: built with `EUXIS_DISABLE_SANITIZERS=ON`. Through v0.0.12 every release binary shipped with ASan/UBSan, and the macOS one needed `libclang_rt.asan` from the build runner's Xcode to start; the build now fails if a sanitizer runtime is linked
- **Release publishing**: `SHA256SUMS.cosign.bundle` is matched by one upload pattern instead of two (the duplicate upload failed v0.0.13's publish), and the build fails if `euxis-cli --version` does not report the tag being released (v0.0.13 binaries printed v0.0.12)
- **Portable Linux release binaries**: `linux-amd64` and `linux-arm64` are fully static (musl, built in Alpine) and target the baseline ISA. Through v0.0.15 they needed glibc 2.38, libstdc++ 13+, OpenSSL 3 and SQLite from the host, and AVX2 (x86-64-v3) or ARMv8.4 CPUs; they failed on Debian 12, RHEL 8/9, older CPUs and Raspberry Pi. CI runs the full suite under musl and checks each binary on an old CPU (QEMU) and on Alpine, Debian 12, Rocky 8/9 and Fedora, including a verified HTTPS request. New CMake options: `EUXIS_STATIC_BINARY`, `EUXIS_PORTABLE_ARCH`
- **Docker image**: `ghcr.io/sebastienrousseau/euxis` could not start (`FROM scratch` with a dynamically linked binary: "no such file or directory"); it now carries the static binary. Its CA stage moves from Alpine 3.20 (end of life) to a pinned 3.22
- **TLS CA bundle**: on Linux the CLI points OpenSSL at the host's CA bundle when `SSL_CERT_FILE` and `SSL_CERT_DIR` are unset, probing the Debian, Fedora/RHEL, openSUSE and Alpine locations
- **`_FORTIFY_SOURCE`**: undefined before it is set, so compilers that predefine a different level (Alpine) do not fail the build with a redefinition
- **Linux release binaries**: libsodium is linked statically (`EUXIS_STATIC_SODIUM=ON`). Through v0.0.14 they needed Ubuntu's `libsodium.so.23` and failed to load on Arch, Fedora and other distros; the release build now runs the binary in a Fedora container
- **Security Hardening**: Auth profile store bounds checks, path traversal guards, command injection prevention, bare `catch(...)` elimination
- **Circular Dependency**: Broke crypto↔identity circular include
- **Dependency Vulnerabilities**: Patched flatted (CVE-2026-32141), PyJWT (CVE-2026-32597), removed `/tmp` fallback paths
- **Custodian Task Class**: Fixed routing hint from "security" to "coding" (observability agent)
- **PolicyViolationBadVerdict Test**: Fixed false pass caused by mock execution producing TRUSTED verdict that satisfied the `min_verdict` gate

---

## [0.0.9] - 2026-02-16

### Changed
- **Dependency Security**: Updated `cryptography` to address Dependabot-reported vulnerabilities

### Fixed
- **Release Hygiene**: Documented issue closure status and release summary artifacts

### Security
- **Dependency Patching**: Resolved 3 high and 2 moderate vulnerability alerts in the default branch

---

## [0.0.8] - 2026-02-17

### Added
- **Multi-Tier Model Routing**: Intelligent cost optimization with capability-to-model mapping (`router.sh`)
- **ClawRouter Task Analysis**: Automatic task complexity classification for optimal model selection
- **Local Model Fallback**: Ollama integration for zero-cost routine operations (heartbeats, status checks)
- **Prompt Caching Support**: Cache control hints for 90% API cost reduction on long prompts
- **Benchmark Tool**: `euxis-bench` for cost estimation and multi-tier performance validation
- **TUI Router Transparency**: Color-coded cost tier indicators on agent cards ($=Routine, $$$$=Reason)
- **TUI Throttle UX**: Visual "Throttled" and "Cooling" states when Resource Guard triggers
- **TUI Audit Mode**: `python -m tui --audit` for performance benchmarking and cross-platform checks
- **TUI Router Shortcut**: `Ctrl+R` shows router status in notification
- **A2A Mesh Communication Protocol**: Peer-to-peer agent discovery, shared state sync, and hand-off with deadlock detection (`mesh.sh`)
- **Hardware-Aware Resource Throttling**: Automatic CPU/RAM/load detection with thermal-aware staggered agent launches (`resources.sh`)
- **Agent Bootstrap Wrapper**: Mesh-mode agent launcher with capability registration and cleanup handling
- **Concurrent Write Safety**: flock-based locking for state.json preventing data corruption under parallel writes
- **Process Priority Management**: `nice -n 15` scheduling for UI-friendly background agent execution
- **Orphan Process Cleanup**: SIGTERM→SIGKILL cascade on Ctrl+C with PID tracking
- **Runtime Peer Discovery**: `mesh_discover_runtime()` finds active agents by capability tag
- **Shared Research Log**: Append-only log for cross-agent collaboration without context bloat
- **Gateway Protocol Architecture**: Complete gateway server implementation with WebSocket support and multi-adapter framework
- **Voice Streaming Pipeline**: Real-time STT/TTS hooks with streaming WebSocket delivery and webhook payloads
- **Gateway Authentication System**: Hardened auth with token validation, rate limiting, and secure session management
- **Voice Command Safety**: Command filtering, audio validation, and safety hooks for voice interactions
- **Gateway Canvas UI**: Interactive canvas system with gesture support and real-time collaboration
- **Gateway Adapters**: Slack and Telegram adapter implementations with session management
- **Gateway CLI Tools**: Complete CLI toolkit for gateway management and testing
- **Gateway JSON Schemas**: Comprehensive schema validation for request/response/event frames
- **Gateway Protocol Validation**: Test harness and smoke testing suite for protocol compliance
- **Documentation Overhaul**: AI-ready `llms.txt` file and comprehensive gateway documentation
- **New Core Agents**: `guard`, `pair`, `route` for specialized coordination and safety
- **New Fleet Agents**: `bridge`, `deep-researcher`, `distill`, `govern`, `heal`, `trace` for enhanced capabilities
- **Crypto Library Enhancements**: Improved error handling, key management, and performance optimizations
- **TUI Performance Improvements**: Enhanced fleet monitoring, tips system, and configuration management
- **Benchmark Infrastructure**: TUI performance benchmarking and comprehensive test coverage

### Changed
- **Repository Reorganization**: Modular `euxis-*` directory structure for distribution readiness
- **Dispatch Mode Integration**: Mesh mode now uses bootstrap wrapper instead of prompt-only coordination
- **Agent Bootstrap Enhancement**: Added router integration for automatic model selection before agent launch
- **Cost Tier Configuration**: Added `router.json` for customizable model mappings and cost estimates
- **Dynamic Load Thresholds**: Changed from static per-core limits to `nproc × 0.8` formula
- **Memory Threshold**: Lowered to 75% for macOS swap safety (was 85%)
- **Version Alignment**: All 102 files synchronized to registry.json as single source of truth
- **Voice Retention System**: Enhanced audio processing with configurable retention policies
- **Gateway Event Handling**: Streamlined event processing with improved error recovery
- **Authentication Flow**: Simplified handshake process with better security controls
- **Documentation Architecture**: Restructured gateway docs with progressive disclosure
- **Agent Escalation Paths**: Enhanced inter-agent communication and conflict resolution
- **Performance Metrics**: Improved collectors and analyzers for better observability
- **Test Infrastructure**: Expanded test coverage with property-based and edge case testing

### Fixed
- **Concurrent State Corruption**: flock locking prevents race conditions in mesh state writes
- **euxis-loop Not Found**: Added PATH setup to dispatch and playbook scripts
- **Hyphenated Agent IDs**: jq `setpath/getpath` handles keys with special characters
- **Zombie Processes**: Proper cleanup on interrupt with PID tracking and process group termination
- **Gateway Auth Vulnerabilities**: Hardened token validation and session security
- **Voice Command Processing**: Fixed audio stream handling and command safety
- **TUI Layout Issues**: Resolved fleet monitor grid spacing and responsive design
- **Crypto Operations**: Fixed error handling in key management and encryption operations
- **Performance Bottlenecks**: Optimized collectors and reduced memory overhead
- **Documentation Links**: Fixed cross-references throughout gateway documentation
- **Test Reliability**: Stabilized flaky tests and improved test isolation

### Security
- **Gateway Security Hardening**: Input validation, rate limiting, and secure defaults
- **Voice Command Safety**: Audio validation and command filtering to prevent abuse
- **Authentication Improvements**: Token expiration, secure session handling, and audit logging
- **Crypto Library Security**: Enhanced key management and secure random generation

---

## [0.0.7] - 2026-02-09

### Added
- **ETX Terminal Experience**: Full-featured TUI built on Python Textual framework with dark/light/contrast themes
- **Metrics Dashboard**: Real-time performance sparklines and fleet monitoring with visual indicators
- **Squad Detail View**: Comprehensive squad management interface with member status and coordination
- **Playbook Browser**: Visual playbook selection and execution with 16 language playbooks
- **Cortex Screen**: Memory browser for episodic, semantic, and procedural knowledge
- **Provider Modal**: Interactive AI provider selection with capability indicators
- **Welcome Screen**: Onboarding experience for new users with guided setup
- **Help and About Screens**: In-app documentation and version information
- **Tool Runner Screen**: Direct tool execution interface with output streaming
- **Command Palette**: Quick actions via `Ctrl+K` with fuzzy search
- **16 Language Playbooks**: Go, Rust, Python, TypeScript, Java, Kotlin, Swift, C++, Ruby, PHP, Scala, Elixir, Haskell, Clojure, C#, and Dart with consistency-audited 10-gate enforcement
- **91 TUI Tests**: Comprehensive test suite (51 + 40 tests) ensuring UI reliability
- **SQLite Registry**: Migrated from JSON to SQLite for improved performance across 15 files
- **Agent Escalation Protocols**: Automated escalation paths for complex tasks
- **Shell Test Infrastructure**: Comprehensive testing framework for shell libraries
- **Python Unit Tests**: 95%+ code coverage with comprehensive test suite
- **Weekly Cache Cleanup**: Automated CI workflow for cache management

### Changed
- **Architecture Cleanup**: Lean cross-platform structure with improved modularity
- **CI Optimization**: GitHub Actions workflows optimized for $0 budget operation
- **Provider Clarity**: Made provider usage explicit with command syntax documentation
- **Documentation Style**: Apple-style progressive disclosure throughout all guides
- **Branding Signatures**: Standardized across all outputs and documentation
- **Version Format**: Updated for certification compliance requirements
- **Agent Descriptions**: Expanded with clearer role definitions and capabilities
- **Tone Consistency**: Replaced em dashes with colons for natural, conversational tone
- **Provider Naming**: Renamed Amazon Q to Kiro CLI for clarity
- **Removed Providers**: OpenCode and Kilo Code removed from supported providers

### Deprecated
- **JSON Registry Format**: SQLite is now the primary storage; JSON support will be removed in a future release

### Removed
- **OpenCode Provider**: Discontinued due to lack of active development
- **Kilo Code Provider**: Merged functionality into other providers
- **Gitignored Audit Files**: Removed from version control for cleaner repository

### Fixed
- **Test Failures**: Resolved 3 test failures from standards enforcement
- **Playbook Standards**: Addressed 14 playbook findings for consistency
- **TUI Security**: Hardened input validation and sandboxing
- **Dependency Pinning**: All dependencies now pinned to specific versions
- **Broken Documentation Links**: Fixed cross-references throughout docs
- **Gemini Provider Config**: Removed invalid `--search-web` flag
- **Security Vulnerabilities**: Resolved all identified security findings with mandatory enforcement gate
- **Dispatch Output**: Fixed "Verify: null" display issue in dispatch functions
- **Fleet Monitor Layout**: Fixed grid layout taking incorrect space allocation
- **Bash Compatibility**: Resolved `set -e` compatibility issues in setup.sh and euxis-health
- **CI Workflow Bugs**: Fixed issues across enforced-ci, merge-gate, and cross-platform pipelines
- **Subprocess Forks**: Eliminated unnecessary process spawning
- **Shell Portability**: Hardened for BSD/macOS compatibility
- **Copyright Headers**: Added missing headers across all source files
- **Input Validation**: Strengthened validation throughout the codebase

### Security
- **Input Validation Library**: New centralized validation for all user inputs
- **Timeout Handling**: Graceful degradation for long-running operations
- **Sandbox Mode**: TUI operations run in isolated environment
- **Dependency Audit**: All dependencies scanned and vulnerabilities resolved

### Breaking Changes

#### Command Syntax
- Provider selection now uses explicit syntax: `euxis <agent> "<task>" <provider>`
- Previous implicit provider detection is no longer supported

#### Migration Steps
1. Update any scripts using implicit provider selection
2. Review playbooks for deprecated JSON registry references
3. Update automation using removed providers (OpenCode, Kilo Code)

### Migration Notes
- Run `euxis-health` after upgrade to verify installation
- Run `euxis-certify` to validate configuration compliance
- Existing JSON configurations will auto-migrate to SQLite on first run

---

## [0.0.6] - 2026-01-15

### Added
- **Voice Pipeline**: Sub-3-second response latency with 100% compliance (13/13 metrics)
- **Cross-Platform CI**: Comprehensive workflows for macOS, Linux, and WSL
- **Verify-All Pipeline**: Unified verification across all quality gates
- **UI/UX Fleet Agent Prompts**: Enhanced visual feedback during operations
- **Concurrency Tests**: Performance benchmarks for parallel agent execution
- **Fleet Constitution**: Formal governance document for agent coordination
- **6 Missing Protocols**: Complete protocol coverage for all agent types
- **Branding Signature System**: Git hooks and PR template enforcement
- **Codex Prompt Template Library**: 4 battle-tested templates for common tasks
- **Security-Lead Core Agent**: Dedicated security oversight role
- **3 Core Agent Promotions**: reviewer, product-manager, compliance-officer elevated to core tier

### Changed
- **Agent Classification**: Reclassified into Core/Default/On-Demand tiers
- **Fleet Freeze Rule**: Established stable agent roster with activation modes
- **README Rewrite**: Apple-style documentation with progressive disclosure
- **Provider Models Update**: Claude Sonnet 4 and Gemini 2.0 Flash support
- **Capability Registry**: Enhanced with squad and playbook engine integration

### Fixed
- **Multi-line PR Bodies**: Proper handling in branding compliance check
- **macOS CI Timeout**: Removed unavailable timeout command
- **Cross-Platform YAML**: Resolved parsing errors in CI workflows
- **eval Injection**: Removed sensitive file vulnerabilities
- **Weak Language**: Eliminated throughout documentation

### Security
- **Gate 5 Enforcement**: Branding compliance verification
- **Gate 6 Enforcement**: Documentation governance checks
- **Cryptographic Signing**: Enforced commit.gpgsign in Gate 5
- **Sensitive File Removal**: Purged credentials and secrets from history

---

## [0.0.5] - 2026-01-01

### Added
- **Protocol v6.0**: Message bus architecture with GraphRAG memory
- **Dynamic Agent Synthesis**: Runtime agent creation for specialized tasks
- **Hybrid Dispatch**: Combined sync/async execution patterns
- **Tri-Typed Memory**: Episodic, semantic, and procedural memory stores
- **3-Layer Self-Correction**: Automated error detection and recovery
- **Conflict Resolution Protocol**: Multi-agent disagreement handling
- **Squads System**: Pre-configured agent groups for common workflows
- **Playbooks System**: Repeatable multi-step automation sequences
- **Combos System**: Sequential agent chains with output passing
- **Progress Monitor**: Visual dispatch progress during execution
- **QA-Coordinator Agent**: Quality assurance orchestration
- **Incident-Commander Agent**: Emergency response coordination

### Changed
- **Framework Architecture**: Migrated from shell-gpt to Codex CLI
- **Dispatch System**: Added progress monitoring and live status tables
- **Documentation**: Brand-evangelist polish pass on all content
- **Enterprise Rebrand**: "Enterprise Unified eXecution Intelligence System"

### Fixed
- **Fleet Roster Injection**: Fixed unbound EUXIS_DIR variable
- **JSON Extraction**: Proper handling when stdout is redirected
- **Security Vulnerabilities**: Hardened fleet scripts per architect review
- **Certify Pipeline**: Added timeout guard and deduplicated symlinks
- **Kaizen Findings**: Eliminated weak language, documented CLI tools

---

## [0.0.4] - 2025-12-15

### Added
- **Protocol v5.0**: Hybrid dispatch with conflict resolution
- **Protocol v4.5**: Intelligence tiering taxonomy with clean architecture
- **Cortex Semantic Memory**: Long-term knowledge storage and retrieval
- **Kaizen Self-Improvement Loop**: Continuous system optimization
- **Safe Daemon Mode**: Background operation with file-hash checks
- **Certification Suite**: Comprehensive validation pipeline
- **Golden Tests**: Baseline comparison for regression detection
- **User Guide**: Complete CLI reference documentation
- **Governance Loop**: Audit runner, bench, sync-docs integration
- **Librarian v4.5**: Enhanced knowledge management

### Changed
- **Architecture**: Restructured to clean architecture patterns
- **Agent Versions**: Synchronized all agents to v4.5
- **Provider Models**: Updated to claude-sonnet-4 and gemini-2.0-flash
- **Bash Scripts**: Hardened with strict error handling

### Fixed
- **Health Check**: Improved provider detection accuracy
- **Security Probe**: Fixed false positive in shell injection test
- **euxis-sync-docs**: Added ~/bin to PATH for resolution
- **Linux Compatibility**: Fixed stat flag order in euxis-lint

---

## [0.0.3] - 2025-12-01

### Added
- **Protocol v4.0**: Cortex semantic memory integration
- **Protocol v3.0**: ReAct loop with tiered memory and DAG orchestration
- **Reflexion Protocol**: Debate rounds for improved reasoning
- **Agent S Components**: Self-correction loop and memory distillation
- **SOTA Components**: Gym evals, Council protocol, Tool Belt
- **Marketing Division**: 3 new marketing-focused agents
- **Unit-Tester Agent**: Dedicated testing specialist
- **Compliance Agent**: Regulatory oversight
- **Globalization Agent**: Internationalization support
- **Observability Agent**: System monitoring and telemetry

### Changed
- **Quality Scores**: Achieved 100/100 on all quality criteria
- **euxis.sh Refactor**: Split monolithic function into discrete phases
- **Protocol Footer**: Upgraded to v2.0 format
- **Agent Prompts**: Enterprise-grade quality improvements

### Fixed
- **Protocol Version**: Synchronized across all components
- **Registry Sync**: Dynamic scoring alignment
- **Architect Audit**: Protocol v2.1 with section standardization

---

## [0.0.2] - 2025-11-15

### Added
- **4 Specialist Agents**: Domain-specific expertise roles
- **Protocol v2.0**: Enhanced agent communication format
- **Dynamic Discovery**: Automatic agent capability detection
- **Shared Protocol**: Unified communication layer
- **Delegation System**: Task routing between agents
- **README**: Initial documentation with architecture overview
- **Security Hardening**: Initial vulnerability mitigations

### Changed
- **Agent Prompts**: Upgraded to enterprise-grade quality
- **Framework Structure**: Improved organization and modularity

---

## [0.0.1] - 2025-11-01

### Added
- **Initial Framework**: Core Euxis infrastructure
- **Agent Discovery**: Dynamic agent loading system
- **Dispatch System**: Basic task routing to agents
- **Provider Integration**: Claude, Gemini, Ollama support
- **Configuration System**: YAML-based agent definitions
- **CLI Interface**: Basic command-line operations
- **Health Check**: System validation tooling

---

## Version Comparison Links

[Unreleased]: https://github.com/sebastienrousseau/euxis/compare/v0.0.20...HEAD
[0.0.20]: https://github.com/sebastienrousseau/euxis/compare/v0.0.19...v0.0.20
[0.0.19]: https://github.com/sebastienrousseau/euxis/compare/v0.0.18...v0.0.19
[0.0.18]: https://github.com/sebastienrousseau/euxis/compare/v0.0.17...v0.0.18
[0.0.17]: https://github.com/sebastienrousseau/euxis/compare/v0.0.16...v0.0.17
[0.0.16]: https://github.com/sebastienrousseau/euxis/compare/v0.0.15...v0.0.16
[0.0.15]: https://github.com/sebastienrousseau/euxis/compare/v0.0.14...v0.0.15
[0.0.14]: https://github.com/sebastienrousseau/euxis/compare/v0.0.12...v0.0.14
[0.0.12]: https://github.com/sebastienrousseau/euxis/compare/v0.0.11...v0.0.12
[0.0.11]: https://github.com/sebastienrousseau/euxis/compare/v0.0.10...v0.0.11
[0.0.10]: https://github.com/sebastienrousseau/euxis/compare/v0.0.9...v0.0.10
[0.0.9]: https://github.com/sebastienrousseau/euxis/compare/v0.0.8...v0.0.9
[0.0.8]: https://github.com/sebastienrousseau/euxis/compare/v0.0.7...v0.0.8
[0.0.7]: https://github.com/sebastienrousseau/euxis/compare/v0.0.6...v0.0.7
[0.0.6]: https://github.com/sebastienrousseau/euxis/compare/v0.0.5...v0.0.6
[0.0.5]: https://github.com/sebastienrousseau/euxis/compare/v0.0.4...v0.0.5
[0.0.4]: https://github.com/sebastienrousseau/euxis/compare/v0.0.3...v0.0.4
[0.0.3]: https://github.com/sebastienrousseau/euxis/compare/v0.0.2...v0.0.3
[0.0.2]: https://github.com/sebastienrousseau/euxis/compare/v0.0.1...v0.0.2
[0.0.1]: https://github.com/sebastienrousseau/euxis/releases/tag/v0.0.1
