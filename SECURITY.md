<!-- SPDX-FileCopyrightText: 2026 Sebastien Rousseau -->
<!-- SPDX-License-Identifier: AGPL-3.0-only -->

# Security Policy

## Supported versions

Security fixes go into the next release; there are no back-ports.

| Version              | Supported |
| -------------------- | --------- |
| Latest release       | Yes       |
| Any earlier release  | No        |

Upgrade to the latest release to receive fixes. The releases page lists
it: <https://github.com/sebastienrousseau/euxis/releases/latest>.

## Reporting a vulnerability

**Do not open a public issue, discussion or pull request.**

Report privately through GitHub:
<https://github.com/sebastienrousseau/euxis/security/advisories/new>
("Report a vulnerability" on the repository's Security tab). Only the
maintainer sees the report, and the fix and advisory are prepared in the
same private thread. There is no security email address.

Please include:

1. the affected version (`euxis --version`) and platform;
2. what an attacker controls (a scanned repository, a gateway request, a
   configuration file, an environment variable) and what they gain;
3. steps or a proof of concept that reproduce it;
4. a suggested fix, if you have one.

### What happens next

| Step                         | Target                                       |
| ---------------------------- | -------------------------------------------- |
| Acknowledgement              | within 7 days                                |
| Assessment with a plan       | within 30 days                               |
| Fix for a critical or high   | in the next release, as soon as it is ready  |
| Advisory and CVE             | published with the fixed release             |

These are targets for a single maintainer, not contractual guarantees.
Reporters are credited in the advisory unless they ask not to be.

## Scope

In scope: the `euxis` CLI and gateway, the libraries in `libs/`, the
GitHub Action in `.github/actions/euxis-scan`, the release artifacts
(binaries, packages, container image, Homebrew formula) and the release
workflow that builds them.

Treat as hostile, and report a way around:

- a repository being scanned (`euxis scan`, `check`, `triage`, `review`);
- requests to the gateway;
- evidence bundles passed to `euxis verify`.

## Known limitations

These are open and tracked in `docs/audits/2026-11-23-audit-and-roadmap.md`;
a report that only restates one is not needed, but a new way to exploit
one is welcome.

- Skills without a sandbox policy run directly, as the user, with an
  allowlisted environment; a skill with a policy runs only under nsjail
  (Linux) and is refused when nsjail is missing. There is no sandbox on
  macOS.
- The gateway speaks plain HTTP and WebSocket, with no rate limit or
  connection cap. It binds `127.0.0.1` and requires a token by default;
  to expose it, put a TLS-terminating, rate-limiting proxy in front.
- Agents read the scanned repository: its text is in their prompts and
  they open its files with read-only tools (claude: Read, Grep, Glob;
  gemini in plan mode; opencode's plan agent; aider in dry-run). Text
  planted in the repository can still mislead a verdict, though no tool
  an agent has can write, run commands or reach the network, and the
  repository's own agent settings and MCP servers are not loaded.
- `euxis verify` checks a self-signed Ed25519 signature against the key
  you pass with `--key`; it does not check a Sigstore certificate or a
  transparency-log entry yet.

## Verifying a release

Every release asset is signed keyless with Sigstore from the release
workflow and has GitHub build provenance; the container image is signed
by digest. For example:

```sh
cosign verify-blob --bundle SHA256SUMS.cosign.bundle \
  --certificate-identity-regexp '^https://github\.com/sebastienrousseau/euxis/\.github/workflows/release\.yml@' \
  --certificate-oidc-issuer https://token.actions.githubusercontent.com SHA256SUMS
sha256sum -c SHA256SUMS
gh attestation verify euxis-<tag>-linux-amd64.tar.gz --repo sebastienrousseau/euxis
cosign verify ghcr.io/sebastienrousseau/euxis:<tag> \
  --certificate-identity-regexp '^https://github\.com/sebastienrousseau/euxis/' \
  --certificate-oidc-issuer https://token.actions.githubusercontent.com
```

Image signatures and asset SBOMs start with v0.0.19.

## Accepted dependency advisories

- **`chromadb` 1.x**: GHSA-rhcg-vfgg-c2c3 (critical, pre-authentication
  code injection). Used only by `docs/benchmarks/performance-verification.py`;
  no shipped binary links or loads it. No patched version exists; the
  Dependabot `ignore` entry in `.github/dependabot.yml` is re-evaluated on
  every chromadb minor release.
