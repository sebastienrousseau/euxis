#!/usr/bin/env bash
# Run the skill sandbox tests in a real nsjail: BUILD_DIR (default
# build/cmake-build) must hold euxis-bridge-cpp_tests, and nsjail must
# be on PATH (scripts/sandbox/buildNsjail.sh). A skipped test fails, so
# "no nsjail" never passes as a working sandbox. The fail-closed test
# needs nsjail absent and runs with the rest of the suite instead.
set -euo pipefail

build_dir=${1:-build/cmake-build}
tests="$build_dir/libs/bridge/euxis-bridge-cpp_tests"
log=$(mktemp)
trap 'rm -f "$log"' EXIT

command -v nsjail >/dev/null || { echo "nsjail is not on PATH" >&2; exit 1; }
"$tests" --gtest_filter='Sandbox*:-SandboxDirect.PolicyWithoutNsjailFailsClosed' 2>&1 | tee "$log"
if grep -q '^\[  SKIPPED \]' "$log"; then
  echo "a sandbox test was skipped" >&2
  exit 1
fi
