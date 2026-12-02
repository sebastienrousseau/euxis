# SPDX-License-Identifier: AGPL-3.0-only
"""Tests for check_documented_flags.py against a fake euxis."""

from __future__ import annotations

import importlib.util
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

_SPEC = importlib.util.spec_from_file_location(
    "check_documented_flags", Path(__file__).resolve().parents[1] / "check_documented_flags.py")
gate = importlib.util.module_from_spec(_SPEC)
sys.modules["check_documented_flags"] = gate  # dataclasses resolve the module by name
_SPEC.loader.exec_module(gate)

# A stand-in CLI: `help` lists check, scan and lint; any other run fails
# on --bad or on a placeholder value.
FAKE_CLI = textwrap.dedent("""\
    #!/usr/bin/env python3
    import sys
    args = sys.argv[1:]
    if args == ["help"]:
        print("Core:\\n  check  Verify\\n  scan   Scan\\n  lint   Lint")
        sys.exit(0)
    if "--bad" in args or "placeholder" in args:
        print("unknown flag", file=sys.stderr)
        sys.exit(64)
    sys.exit(0)
    """)


class DocumentedFlags(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.cli = self.root / "euxis"
        self.cli.write_text(FAKE_CLI, encoding="utf-8")
        self.cli.chmod(0o755)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def write(self, rel: str, text: str) -> None:
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(textwrap.dedent(text), encoding="utf-8")

    def args(self) -> list[tuple[str, ...]]:
        return [inv.args for inv in gate.invocations(self.root)]

    def test_shell_blocks_and_inline_code_are_read(self) -> None:
        self.write("README.md", """\
            Run `euxis check .` first.

            ```bash
            euxis scan src \\
              --rules=r.yaml
            ```

            ```text
            euxis does not read prose blocks
            ```

            euxis in prose is not a command.
            """)
        self.assertEqual(sorted(self.args()),
                         [("check", "."), ("scan", "src", "--rules=r.yaml")])

    def test_pipes_and_comments_end_the_line(self) -> None:
        self.write("README.md", "```sh\n$ euxis check . --ci | jq .  # pretty\n```\n")
        self.assertEqual(self.args(), [("check", ".", "--ci")])

    def test_template_variables_become_values(self) -> None:
        self.write("templates/ci/job.yml",
                   '"$euxis" "$@" "$EUXIS_TARGET" --fail-on "$EUXIS_FAIL_ON"\n')
        self.assertEqual(self.args(), [("check", "placeholder", "--fail-on", "high")])

    def test_dated_records_are_not_read(self) -> None:
        self.write("docs/audits/old.md", "`euxis nonsense`\n")
        self.write("docs/reports/sprint.md", "`euxis nonsense`\n")
        self.assertEqual(self.args(), [])

    def test_unknown_command_fails(self) -> None:
        self.write("docs/guide.md", "`euxis reviewer \"look at this\"`\n")
        problems = gate.check(str(self.cli), self.root)
        self.assertEqual(len(problems), 1)
        self.assertIn("'reviewer' is not a euxis command", problems[0])

    def test_strict_command_with_unknown_flag_fails(self) -> None:
        self.write("docs/guide.md", "```bash\neuxis check . --bad\n```\n")
        problems = gate.check(str(self.cli), self.root)
        self.assertEqual(len(problems), 1)
        self.assertIn("does not parse (exit 64): unknown flag", problems[0])

    def test_inline_mentions_check_only_the_command(self) -> None:
        self.write("docs/guide.md", "Pass `euxis check --bad` a key; `euxis nope` fails.\n")
        problems = gate.check(str(self.cli), self.root)
        self.assertEqual(len(problems), 1)
        self.assertIn("'nope' is not a euxis command", problems[0])

    def test_synopsis_placeholders_are_dropped(self) -> None:
        self.write("docs/guide.md", "```bash\neuxis check [target] [options]\n```\n")
        self.assertEqual(self.args(), [("check",)])

    def test_script_era_names_fail_in_code(self) -> None:
        self.write("docs/guide.md", "```bash\neuxis-lint --fix\neuxis-core-cpp\n```\n\n`euxis-lint`\n")
        problems = gate.check(str(self.cli), self.root)
        self.assertEqual(len(problems), 1)
        self.assertIn("no euxis-lint binary: use 'euxis lint'", problems[0])

    def test_flags_of_other_commands_are_not_run(self) -> None:
        self.write("docs/guide.md", "`euxis lint --bad`\n")
        self.assertEqual(gate.check(str(self.cli), self.root), [])

    def test_aliases_and_valid_lines_pass(self) -> None:
        self.write("docs/guide.md", "`euxis quick .`\n\n`euxis check . --ci`\n")
        self.assertEqual(gate.check(str(self.cli), self.root), [])
        self.assertEqual(gate.main(["--cli", str(self.cli), "--root", str(self.root)]), 0)


if __name__ == "__main__":
    unittest.main()
