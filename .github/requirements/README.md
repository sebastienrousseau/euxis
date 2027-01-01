# CI Python requirements

Hash-locked Python tools for the workflows. Every `pip install` in
`.github/workflows/` uses `--require-hashes`, so a package, or any of
its dependencies, can change only through a reviewed edit here
(OpenSSF Scorecard *Pinned-Dependencies*).

| Input (direct pin) | Lock file | Installed by |
|---|---|---|
| `lizard.in` | `lizard.txt` | `architecture-quality.yml` (complexity ratchet) |
| `gcovr.in` | `gcovr.txt` | `coverage.yml` |
| `../../docs/requirements.in` | `../../docs/requirements.txt` | `quality-gates.yml`, `docs.yml` |

Edit the `.in` file, then regenerate its lock file with the command in
the lock file's header, for example:

```sh
uv pip compile --universal --python-version 3.12 --generate-hashes \
  .github/requirements/lizard.in -o .github/requirements/lizard.txt
```

The workflows run Python 3.12, and 3.13 for the documentation, which
Sphinx 9.2 needs; compile for the version they use.
