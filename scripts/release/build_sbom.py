#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Write a CycloneDX 1.6 SBOM for one release archive.

    build_sbom.py --build-dir cmake-build --version v0.0.19 \\
        --target linux-amd64 --artifact dist/euxis-...tar.gz \\
        [--packages cmake-build/system-packages.txt --packages-format apk] \\
        --output dist/euxis-...cdx.json

Components are what the build used, not what CMakeLists.txt asks for:
each FetchContent checkout under <build-dir>/_deps/*-src (tag or commit,
origin URL) and, from --packages, the system libraries linked statically
(first fields of `apk list --installed` on Alpine, `brew list --versions`
lines on macOS).
Test-only dependencies stay listed with scope "excluded". The output is
deterministic: the serial number derives from the archive digest and the
timestamp from SOURCE_DATE_EPOCH or the commit time.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import uuid
from datetime import datetime, timezone
from pathlib import Path

REPO = "sebastienrousseau/euxis"
# Fetched at configure time but never linked into euxis-cli.
TEST_ONLY = {"googletest", "benchmark", "googlebenchmark",
             "doxygen-awesome-css", "doxygen_awesome_css"}
GITHUB_URL = re.compile(r"^https://github\.com/([^/]+)/([^/]+?)(?:\.git)?/?$")
APK_LINE = re.compile(r"^(.+)-([^-]+-r\d+)$")


class SbomError(Exception):
    """The SBOM cannot be built from the inputs."""


def _git(src: Path, *args: str) -> str:
    out = subprocess.run(["git", "-C", str(src), *args],
                         capture_output=True, text=True, check=False)
    return out.stdout.strip() if out.returncode == 0 else ""


def parse_system_packages(text: str, fmt: str) -> list[tuple[str, str]]:
    """Return (name, version) pairs from apk or brew listing lines."""
    pairs = []
    for line in filter(None, (raw.strip() for raw in text.splitlines())):
        if fmt == "apk":
            match = APK_LINE.match(line)
            if not match:
                raise SbomError(f"not an Alpine <name>-<version>-r<n> line: {line!r}")
            pairs.append((match.group(1), match.group(2)))
        else:
            parts = line.split()
            if len(parts) < 2:
                raise SbomError(f"not a `brew list --versions` line: {line!r}")
            pairs.append((parts[0], parts[-1]))
    return pairs


def _purl(url: str, name: str, version: str) -> str:
    match = GITHUB_URL.match(url)
    if match:
        return f"pkg:github/{match.group(1).lower()}/{match.group(2).lower()}@{version}"
    return f"pkg:generic/{name}@{version}"


def fetched_components(build_dir: Path) -> list[dict]:
    """One component per FetchContent git checkout, sorted by name."""
    comps = []
    for src in sorted((build_dir / "_deps").glob("*-src")):
        commit = _git(src, "rev-parse", "HEAD")
        if not commit:
            continue
        name = src.name.removesuffix("-src")
        url = _git(src, "config", "--get", "remote.origin.url")
        version = _git(src, "describe", "--tags", "--exact-match") or commit
        comp = {
            "type": "library",
            "bom-ref": f"fetchcontent:{name}",
            "name": name,
            "version": version,
            "scope": "excluded" if name in TEST_ONLY else "required",
            "purl": _purl(url, name, version),
            "properties": [{"name": "euxis:git-commit", "value": commit}],
        }
        if url:
            comp["externalReferences"] = [{"type": "vcs", "url": url}]
        comps.append(comp)
    return comps


def system_components(pairs: list[tuple[str, str]], fmt: str) -> list[dict]:
    prefix = "pkg:apk/alpine" if fmt == "apk" else "pkg:generic/homebrew"
    return [{
        "type": "library",
        "bom-ref": f"{fmt}:{name}",
        "name": name,
        "version": version,
        "scope": "required",
        "purl": f"{prefix}/{name}@{version}",
    } for name, version in pairs]


def default_timestamp() -> str:
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    if not epoch:
        epoch = _git(Path.cwd(), "log", "-1", "--format=%ct") or "0"
    stamp = datetime.fromtimestamp(int(epoch), tz=timezone.utc)
    return stamp.strftime("%Y-%m-%dT%H:%M:%SZ")


def build_sbom(*, build_dir: Path, version: str, target: str, artifact: Path,
               packages: Path | None, packages_format: str,
               timestamp: str) -> dict:
    components = fetched_components(build_dir)
    if not components:
        raise SbomError(f"no FetchContent checkouts under {build_dir}/_deps")
    if packages is not None:
        pairs = parse_system_packages(packages.read_text(encoding="utf-8"),
                                      packages_format)
        components += system_components(pairs, packages_format)
    digest = hashlib.sha256(artifact.read_bytes()).hexdigest()
    serial = uuid.uuid5(uuid.NAMESPACE_URL,
                        f"https://github.com/{REPO}/{version}/{target}/{digest}")
    return {
        "bomFormat": "CycloneDX",
        "specVersion": "1.6",
        "serialNumber": f"urn:uuid:{serial}",
        "version": 1,
        "metadata": {
            "timestamp": timestamp,
            "tools": {"components": [{
                "type": "application", "name": "build_sbom.py",
                "version": version}]},
            "component": {
                "type": "application",
                "bom-ref": "euxis",
                "name": "euxis",
                "version": version,
                "purl": f"pkg:github/{REPO}@{version}",
                "hashes": [{"alg": "SHA-256", "content": digest}],
                "properties": [
                    {"name": "euxis:target", "value": target},
                    {"name": "euxis:artifact", "value": artifact.name},
                ],
            },
        },
        "components": components,
        "dependencies": [{
            "ref": "euxis",
            "dependsOn": [c["bom-ref"] for c in components
                          if c["scope"] == "required"],
        }],
    }


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--target", required=True)
    parser.add_argument("--artifact", type=Path, required=True)
    parser.add_argument("--packages", type=Path)
    parser.add_argument("--packages-format", choices=("apk", "brew"),
                        default="apk")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        doc = build_sbom(build_dir=args.build_dir, version=args.version,
                         target=args.target, artifact=args.artifact,
                         packages=args.packages,
                         packages_format=args.packages_format,
                         timestamp=default_timestamp())
    except (SbomError, OSError) as err:
        print(f"build_sbom: {err}", file=sys.stderr)
        return 1
    args.output.write_text(json.dumps(doc, indent=2, sort_keys=True) + "\n",
                           encoding="utf-8")
    print(f"{args.output}: {len(doc['components'])} components")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
