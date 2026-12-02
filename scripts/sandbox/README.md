# Skill sandbox scripts

Run the skill sandbox tests (`libs/bridge/tests/test_sandbox.cpp`) in a
real nsjail, locally and in the C++ CI `sandbox` job alike.

- `buildNsjail.sh [dest]` builds the pinned nsjail release from source
  into `dest` (default `build/nsjail`), once per pin.
- `runSandboxTests.sh [build-dir]` runs the sandbox tests with nsjail
  from `PATH` and fails if any is skipped.

Locally: `make cpp-sandbox-test` does both. The build needs git, make,
a C++ compiler, autoconf, bison, flex, libtool, pkg-config, protobuf
and libnl-route-3, and unprivileged user namespaces (on Ubuntu 24.04,
`kernel.apparmor_restrict_unprivileged_userns=0`).
