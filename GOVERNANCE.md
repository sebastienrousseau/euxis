<!-- SPDX-FileCopyrightText: 2026 Sebastien Rousseau -->
<!-- SPDX-License-Identifier: AGPL-3.0-only -->

# Governance

## Roles

euxis has one maintainer, Sebastien Rousseau (@sebastienrousseau), who
owns the roadmap, reviews and merges pull requests, cuts releases and
handles security reports.

Contributors are anyone who opens an issue or a pull request. Regular
contributors may be invited to become maintainers; a second maintainer
would review the first's changes, which branch protection cannot require
today.

## How decisions are made

- **Day-to-day changes**: a pull request that passes the required checks
  and the maintainer's review is merged.
- **Larger changes** (a new command, a breaking change, a new dependency,
  a change to the evidence format): open an issue first describing the
  problem and the proposed change. A breaking change is marked
  **Breaking** in its CHANGELOG.md entry, with what callers must change.
- **Roadmap**: the plan of record is
  `docs/audits/2026-11-23-audit-and-roadmap.md`; trust and correctness
  work comes before new features.

## Releases

Releases are cut from `main` by the maintainer with a signed, annotated
tag. The release workflow builds, signs and attests every artifact,
publishes them, and then verifies what it published; see
[SECURITY.md](SECURITY.md#verifying-a-release).

## Licence and contributions

euxis is licensed under the GNU AGPL v3.0 (see [LICENSE](LICENSE)).
Contributions are accepted under the same licence with a Developer
Certificate of Origin sign-off on every commit (see
[CONTRIBUTING.md](CONTRIBUTING.md#developer-certificate-of-origin)). No
contributor licence agreement is required today; if that changes, it
will be announced here before it applies to any contribution.

## Code of conduct

Participation is governed by [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
