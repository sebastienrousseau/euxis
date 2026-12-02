# Branding

## What It Is

Where the Euxis name and its author's attribution appear, and where they
do not. The short version: the brand belongs on things people read as a
product (the README, the manual, `CITATION.cff`, release notes, the CLI
and TUI). It does not belong in commit messages or pull request
descriptions.

## Where the Brand Lives

| Place | What it carries |
|-------|-----------------|
| `README.md` | Project name, logo, links to the repository and manual |
| The manual (`docs/`) | Project name; pages may end with the signature block |
| `CITATION.cff` | Author and repository, for anyone citing Euxis |
| Release notes | The release's name and, where wanted, the signature block |
| CLI and TUI | Headers, splash screen and help text (checked by the `branding` phase of the pre-release playbook) |

The signature block's canonical wording is kept in
`data/config/branding/signature.txt` (installed as
`~/.euxis/config/branding/signature.txt`):

```
---
THE ARCHITECT ᛫ Sebastien Rousseau ᛫ https://sebastienrousseau.com
THE ENGINE ᛞ EUXIS ᛫ Enterprise Unified Execution Intelligence System ᛫ https://github.com/sebastienrousseau/euxis
```

Use it in documents and release notes only.

## Not in Commits or Pull Requests

Until 2026-12-02 a `prepare-commit-msg` hook appended the signature block
to every commit, a CI job required it on the tip commit, and a `pre-push`
hook required it in pull request descriptions. All three are gone, and
commits and pull requests no longer carry the footer, because:

- **No convention supports it.** No project, commit-message style guide
  or git tool found treats branding as part of a commit message.
- **It breaks trailers.** The footer starts with a `---` line.
  `git format-patch | git am` treats that line as the end of the message,
  so every trailer after the footer is dropped, `Signed-off-by`
  included (tested with git 2.56.1). Placed after the trailers as its own
  paragraph, the footer becomes the last paragraph, and git's trailer
  parser no longer finds the trailers above it: 97 earlier commits in the
  author's repositories have a `Signed-off-by` git cannot parse.
- **It says nothing about the commit.** It is the same on every commit,
  and anyone can type it, so it proves nothing. Who made a commit is
  shown by its signature and its `Signed-off-by`.

Existing commits keep their footer: history is never rewritten.

## What a Commit Carries Instead

The message ends with one trailer block, after a blank line, and nothing
after it:

```
feat(router): add provider strategy routing

<what changed and why>

Signed-off-by: Your Name <you@example.com>
Assisted-by: <agent>:<model> [<tools>]
```

- The commit is signed (`git commit -S`, or `commit.gpgsign=true`).
- `Signed-off-by:` comes from `git commit -s`. The author signs off, and
  whoever applies someone else's commit (a cherry-picked Dependabot
  update, say) adds theirs after it, as in the Linux kernel's sign-off
  chain. An agent never adds one.
- `Assisted-by:` records an AI agent's help, when there was some. This is
  this project's convention, used in its own repositories; follow the
  rules of any other project you contribute to, some of which forbid it.

## Checking It

`euxis certify-readiness .` runs the `commit_signing` gate over the last
20 commits (`--commit-window N`, or `--since-ref REF`). A commit passes
when:

- `git log --format=%G?` reports `G`, a good signature;
- its `Signed-off-by` trailers are read the same by `git log`'s
  `%(trailers)` and by `git interpret-trailers --parse` (which stops at
  a `---` line, as `git am` does), and form a chain: at least one, one
  of them names the author, and the last names the committer (a name or
  an email, ignoring case, so Dependabot's
  `dependabot[bot] <support@github.com>` counts for its commits; but
  Dependabot's messages put a `---` line above the trailers, so remove
  it when cherry-picking one, or `git am` and the gate drop the
  sign-offs);
- every line starting with `Assisted-by:` is a trailer that both read.

A merge commit (more than one parent) is checked for its signature only,
as the DCO app does: GitHub commits the merges made on github.com and
never signs off.

The gate is advisory unless `--strict` is given. To look by hand:

```bash
git log -5 --format='%h %G? author %an <%ae>, committer %cn <%ce> | %(trailers:key=Signed-off-by,valueonly,separator=%x2C)'
git log -1 --format=%B | git interpret-trailers --parse
```

## Upgrading

If you installed the old hooks, delete `prepare-commit-msg` and
`pre-push` from your `.git/hooks/` folder (only if they are the Euxis
ones), or they keep appending and demanding the footer.

**See Also**: [Certification Readiness](../../guides/certify-readiness.md)
