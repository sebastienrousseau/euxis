#!/usr/bin/env bash
# Build the pinned nsjail release from source into DEST (default
# build/nsjail). Ubuntu 24.04 does not package nsjail, nor do many
# desktops; CI's sandbox job and `make cpp-sandbox-test` both build it
# here, so the pin lives in one place. Rebuilds only when the pin moves.
#
# Needs git, make, a C++ compiler, autoconf, bison, flex, libtool,
# pkg-config, protobuf (compiler and headers) and libnl-route-3.
# NSJAIL_JOBS sets make's parallelism (default 2).
set -euo pipefail

# nsjail 3.6, by commit so a moved tag cannot change what is built.
readonly NSJAIL_SHA=f78475530b46d0186111a9096b30725f816b55fe
dest=${1:-build/nsjail}

if [[ -x "$dest/nsjail" && "$(cat "$dest/.sha" 2>/dev/null)" == "$NSJAIL_SHA" ]]; then
  echo "nsjail ${NSJAIL_SHA:0:8} already in $dest"
  exit 0
fi

src=$(mktemp -d)
trap 'rm -rf "$src"' EXIT
git -C "$src" init -q
git -C "$src" remote add origin https://github.com/google/nsjail.git
git -C "$src" fetch -q --depth 1 origin "$NSJAIL_SHA"
git -C "$src" checkout -q FETCH_HEAD
git -C "$src" submodule update -q --init --depth 1
make -C "$src" -j"${NSJAIL_JOBS:-2}" >/dev/null

mkdir -p "$dest"
install -m 0755 "$src/nsjail" "$dest/nsjail"
printf '%s\n' "$NSJAIL_SHA" > "$dest/.sha"
if ! "$dest/nsjail" --help >/dev/null 2>&1; then
  echo "nsjail in $dest is not usable" >&2
  exit 1
fi
echo "nsjail ${NSJAIL_SHA:0:8} installed in $dest"
