<!-- SPDX-License-Identifier: AGPL-3.0-only -->

# Golden corpus

A small corpus with one known issue per finding, and the findings
`euxis scan` must report on it (`expected.json`, reviewed by hand).
`scripts/architecture/check_golden_corpus.py --cli <euxis>` runs the scan
twice, cold and warm (from the cache), and fails when:

- the findings differ from `expected.json` (one too many is as wrong as
  one too few: one AWS key id is one finding);
- the cold and warm runs write different SARIF;
- two findings share a fingerprint.

C++ CI runs it after the build on every platform. `clean.py` has no
findings on purpose. When a change to the engine moves these results,
update `expected.json` in the same commit and say why.
