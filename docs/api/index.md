<!-- SPDX-License-Identifier: AGPL-3.0-only -->

# API reference

euxis is a C++23 code base: its API is the public headers of the
libraries under `libs/<name>/include/euxis/<name>/` (for example
`libs/scan/include/euxis/scan/rule_engine.hpp`) and of the CLI under
`apps/cli/include/euxis/cli/`. Each header documents its types and
functions in place.

To render them as HTML, install Doxygen and build the `docs` target:

```sh
cmake -B build/cmake-build -S . -DEUXIS_BUILD_DOCS=ON
cmake --build build/cmake-build --target docs
```

The command-line interface is described in the
[CLI reference](../reference/cli-reference.md) and the
[exit codes](../reference/exit-codes.md).
