# SPDX-License-Identifier: AGPL-3.0-or-later
"""Unit tests for scripts/release/build_sbom.py."""
from __future__ import annotations

import importlib.util
import json
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
_SPEC = importlib.util.spec_from_file_location(
    "build_sbom", REPO_ROOT / "scripts" / "release" / "build_sbom.py")
bs = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(bs)


def git(cwd: Path, *args: str) -> str:
    return subprocess.run(
        ["git", "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false",
         *args], cwd=cwd, check=True, capture_output=True, text=True,
    ).stdout.strip()


def fake_dep(deps: Path, name: str, url: str, tag: str | None) -> str:
    src = deps / f"{name}-src"
    src.mkdir(parents=True)
    git(src, "init", "-q")
    git(src, "config", "user.email", "t@e")
    git(src, "config", "user.name", "T")
    (src / "f").write_text(name)
    git(src, "add", ".")
    git(src, "commit", "-q", "-m", "x")
    git(src, "remote", "add", "origin", url)
    if tag:
        git(src, "tag", tag)
    return git(src, "rev-parse", "HEAD")


class ParsePackages(unittest.TestCase):
    def test_apk_lines(self) -> None:
        got = bs.parse_system_packages(
            "openssl-libs-static-3.5.4-r0\nmusl-dev-1.2.5-r10\n\n", "apk")
        self.assertEqual(got, [("openssl-libs-static", "3.5.4-r0"),
                               ("musl-dev", "1.2.5-r10")])

    def test_brew_lines(self) -> None:
        got = bs.parse_system_packages("openssl@4 4.0.1\nlibsodium 1.0.20\n",
                                       "brew")
        self.assertEqual(got, [("openssl@4", "4.0.1"),
                               ("libsodium", "1.0.20")])

    def test_malformed_line_fails(self) -> None:
        with self.assertRaises(bs.SbomError):
            bs.parse_system_packages("nodashes\n", "apk")
        with self.assertRaises(bs.SbomError):
            bs.parse_system_packages("onlyname\n", "brew")


class Build(unittest.TestCase):
    def setUp(self) -> None:
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.tmp = Path(td.name)
        self.build = self.tmp / "build"
        deps = self.build / "_deps"
        self.json_sha = fake_dep(deps, "nlohmann_json",
                                 "https://github.com/nlohmann/json.git",
                                 "v3.11.3")
        fake_dep(deps, "googletest",
                 "https://github.com/google/googletest.git", "v1.14.0")
        self.untagged = fake_dep(deps, "thing", "https://example.org/t.git",
                                 None)
        self.artifact = self.tmp / "euxis-v0.0.19-linux-amd64.tar.gz"
        self.artifact.write_bytes(b"archive")
        self.pkgs = self.tmp / "system-packages.txt"
        self.pkgs.write_text("sqlite-static-3.49.2-r1\n")

    def make(self) -> dict:
        return bs.build_sbom(
            build_dir=self.build, version="v0.0.19", target="linux-amd64",
            artifact=self.artifact, packages=self.pkgs, packages_format="apk",
            timestamp="2026-11-29T00:00:00Z")

    def test_shape_and_components(self) -> None:
        doc = self.make()
        self.assertEqual(doc["bomFormat"], "CycloneDX")
        self.assertEqual(doc["specVersion"], "1.6")
        main = doc["metadata"]["component"]
        self.assertEqual(main["purl"],
                         "pkg:github/sebastienrousseau/euxis@v0.0.19")
        self.assertEqual(main["hashes"][0]["alg"], "SHA-256")
        by_name = {c["name"]: c for c in doc["components"]}
        js = by_name["nlohmann_json"]
        self.assertEqual(js["version"], "v3.11.3")
        self.assertEqual(js["purl"], "pkg:github/nlohmann/json@v3.11.3")
        self.assertIn({"name": "euxis:git-commit", "value": self.json_sha},
                      js["properties"])
        self.assertEqual(js["scope"], "required")
        # Test-only dependencies are listed but marked as not shipped.
        self.assertEqual(by_name["googletest"]["scope"], "excluded")
        # No tag: the commit is the version, and the purl is generic.
        thing = by_name["thing"]
        self.assertEqual(thing["version"], self.untagged)
        self.assertTrue(thing["purl"].startswith("pkg:generic/thing@"))
        sq = by_name["sqlite-static"]
        self.assertEqual(sq["purl"], "pkg:apk/alpine/sqlite-static@3.49.2-r1")

    def test_deterministic(self) -> None:
        a = json.dumps(self.make(), sort_keys=True)
        b = json.dumps(self.make(), sort_keys=True)
        self.assertEqual(a, b)

    def test_no_dependencies_fails(self) -> None:
        with self.assertRaises(bs.SbomError):
            bs.build_sbom(build_dir=self.tmp / "empty", version="v0.0.19",
                          target="linux-amd64", artifact=self.artifact,
                          packages=None, packages_format="apk",
                          timestamp="2026-11-29T00:00:00Z")


if __name__ == "__main__":
    unittest.main()
