#!/usr/bin/env python3
"""Regression tests for the SynthML front end.

The suite is intentionally standard-library only.  It skips when the
translator or the LLSynth driver is unavailable; once either tool is found,
a failure is a real failure, not a skip.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


HERE = Path(__file__).resolve()
LLSYNTH_ROOT = HERE.parents[2]
REPO_ROOT = HERE.parents[4]
DEFAULT_DRIVER = LLSYNTH_ROOT / "scripts" / "llsynth.pl"


def _executable(path: Path) -> bool:
    return path.is_file() and os.access(path, os.X_OK)


def find_synthml(explicit: str | None) -> Path | None:
    if explicit:
        candidate = Path(explicit)
        if _executable(candidate):
            return candidate
        cause = f"--synthml={explicit} is not an executable file"
        raise unittest.SkipTest(cause)
    env = os.environ.get("SYNTHML")
    if env:
        candidate = Path(env)
        if _executable(candidate):
            return candidate
        raise unittest.SkipTest(f"SYNTHML={env} is not an executable file")
    candidates = [
        REPO_ROOT / "build" / "llsynth-alt" / "synthml",
        REPO_ROOT / "build" / "altsyn" / "synthml",
        REPO_ROOT / "build" / "asdl-synthml" / "synthml",
        REPO_ROOT / "build" / "synthml" / "synthml",
    ]
    for pattern in ("build/*/synthml", "build/*/bin/synthml",
                    "build/*/altsyn/synthml", "build/*/altsyn/bin/synthml"):
        candidates.extend(sorted(REPO_ROOT.glob(pattern)))
    for candidate in candidates:
        if _executable(candidate):
            return candidate
    found = shutil.which("synthml")
    return Path(found) if found else None


class SynthMLTests(unittest.TestCase):
    synthml: Path | None = None
    driver: Path = DEFAULT_DRIVER
    build_dir: Path | None = None
    perl: str | None = None

    @classmethod
    def setUpClass(cls):
        cls.synthml = find_synthml(getattr(cls, "synthml_arg", None))
        if cls.synthml is None:
            raise unittest.SkipTest(
                "synthml is not built; run cmake -S cornerstone/LLSynth/altsyn "
                "-B build/llsynth-alt && cmake --build build/llsynth-alt --parallel"
            )
        if not cls.driver.is_file():
            raise unittest.SkipTest(f"LLSynth driver not found at {cls.driver}")
        cls.perl = shutil.which("perl")
        if cls.perl is None:
            raise unittest.SkipTest("perl is required to run the LLSynth driver")
        os.environ["SYNTHML"] = str(cls.synthml)
        cls.build_dir = Path(tempfile.mkdtemp(prefix="synthml-tests-"))

    @classmethod
    def tearDownClass(cls):
        if cls.build_dir is not None:
            shutil.rmtree(cls.build_dir, ignore_errors=True)

    def setUp(self):
        self.work = Path(tempfile.mkdtemp(prefix="synthml-case-", dir=self.build_dir))

    def run_command(self, *command, input_text=None, cwd=None, code=0):
        result = subprocess.run(
            [str(part) for part in command],
            input=input_text,
            text=True,
            capture_output=True,
            timeout=60,
            cwd=cwd or self.work,
        )
        self.assertEqual(
            result.returncode,
            code,
            f"command {command!r} exited {result.returncode}\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}",
        )
        return result

    def translate(self, source: Path, output: Path | None = None) -> Path:
        output = output or source.with_suffix(".llsynth")
        self.run_command(self.synthml, "--emit-llsynth", output, source)
        self.assertTrue(output.is_file(), f"{output} was not written")
        return output

    def build_tool(self, spec: Path, output: Path | None = None) -> Path:
        output = output or self.work / "tool.py"
        self.run_command(
            self.perl,
            self.driver,
            "--mode=interpret",
            "-T",
            "python3",
            "-o",
            output,
            spec,
        )
        self.assertTrue(output.is_file(), f"{output} was not written")
        return output

    def run_tool(self, tool: Path, input_text: str, code: int = 0) -> subprocess.CompletedProcess:
        return self.run_command(sys.executable, tool, input_text=input_text, code=code)

    def test_tiny_calculator(self):
        source = self.work / "calc.synthml"
        source.write_text(
            r'''
language "Calc" {
  summary "Add two integers";
  start Start;
  skip /[ \t\n]+/;
  token NUMBER: Int = /[0-9]+/;
  literal PLUS = "+";

  rule Start {
    syntax: left:NUMBER PLUS right:NUMBER EOF;
    semantics { return $left + $right; }
  }
}
''',
            encoding="utf-8",
        )
        check = self.run_command(self.synthml, "--check", source)
        self.assertIn("OK:", check.stderr)
        translated = self.translate(source)
        text = translated.read_text(encoding="utf-8")
        self.assertIn('.language "Calc"', text)
        self.assertIn(".literal PLUS = \"+\"", text)
        tool = self.build_tool(translated)
        result = self.run_tool(tool, "20+22\n")
        self.assertEqual(result.stdout, "42\n")

    def test_imports_and_typed_library(self):
        numbers = self.work / "Numbers.synthml"
        numbers.write_text(
            r'''
library "Numbers" {
  summary "A parsed integer or an empty input";

  prodtype %Number { value: %Int }
  sumtype %Parsed { Present: %Number; Empty: %Unit }

  function foldNumber(parsed: %Parsed, fallback: %Int, visit: %Callable[%Int -> %Int]) -> %Int {
    if %Parsed.is_Present(parsed) {
      return visit(%Number.value(%Parsed.get_Present(parsed)));
    }
    return fallback;
  }
}
''',
            encoding="utf-8",
        )
        self.translate(numbers)

        source = self.work / "Double.synthml"
        source.write_text(
            r'''
language "Double" {
  import "Numbers" as N;
  raw { .alias %N__Number %Box }

  skip /[ \t\n]+/;
  token INTEGER: Int = /[0-9]+/;

  rule Start {
    syntax: result:Present | result:Empty;
    semantics {
      return N__foldNumber($result, 0, fn(x: %Int) -> %Int { return x + x; });
    }
  }

  rule Present {
    syntax: n:INTEGER EOF;
    semantics { return %N__Parsed.Present(%Box($n)); }
  }

  rule Empty {
    syntax: EOF;
    semantics { return %N__Parsed.Empty(%Unit()); }
  }
}
''',
            encoding="utf-8",
        )
        translated = self.translate(source)
        text = translated.read_text(encoding="utf-8")
        self.assertIn(".library", (self.work / "Numbers.llsynth").read_text(encoding="utf-8"))
        self.assertIn("prodtype %Number", (self.work / "Numbers.llsynth").read_text(encoding="utf-8"))
        tool = self.build_tool(translated)
        self.assertEqual(self.run_tool(tool, "21\n").stdout, "42\n")
        self.assertEqual(self.run_tool(tool, "\n").stdout, "0\n")

    def test_state_and_exception(self):
        source = self.work / "state.synthml"
        source.write_text(
            r'''
language "Stateful" {
  state @count: Int = 0;
  exception !Bad(value: Int) "bad {value}";

  skip /[ \t\n]+/;
  token NUMBER: Int = /[0-9]+/;

  function bump(x: Int) -> Int {
    @count = @count + 1;
    return x + @count;
  }

  rule Start {
    syntax: value:NUMBER EOF;
    semantics {
      require $value != 0 else Throw(!Bad, $value);
      return bump($value);
    }
  }
}
''',
            encoding="utf-8",
        )
        translated = self.translate(source)
        text = translated.read_text(encoding="utf-8")
        self.assertIn(".state @count: Int = 0", text)
        self.assertIn('.exception !Bad(value: Int) "bad {value}"', text)
        tool = self.build_tool(translated)
        self.assertEqual(self.run_tool(tool, "5\n").stdout, "6\n")
        failure = self.run_tool(tool, "0\n", code=1)
        self.assertIn("!Bad: bad 0", failure.stderr)

    def test_rule_facets_are_preserved(self):
        source = self.work / "facets.synthml"
        source.write_text(
            r'''
language "Facets" {
  skip /[ \t\n]+/;
  token NUMBER: Int = /[0-9]+/;
  rule Start {
    syntax: n:NUMBER EOF;
    semantics {
      if ($n > 0) { return $n; }
      return 0;
    }
    lower { return 0; }
    analyze { return 0; }
    emit { return 0; }
  }
}
''',
            encoding="utf-8",
        )
        translated = self.translate(source)
        text = translated.read_text(encoding="utf-8")
        for marker in ("'syntax:", "'semantics:", "'lower:", "'analyze:", "'emit:"):
            self.assertIn(marker, text)
        # LLSynth parses every facet even when the entry mode is interpret.
        self.run_command(self.perl, self.driver, "--check", "--mode=interpret", translated)

    def test_raw_escape_hatch(self):
        source = self.work / "raw.synthml"
        source.write_text(
            r'''
language "Raw" {
  skip /[ \t\n]+/;
  token NUMBER: Int = /[0-9]+/;
  rule Start {
    syntax: n:NUMBER EOF;
    semantics { return $n; }
  }
  raw {
.rule Extra
'syntax: EOF
'semantics: return 99;
.end
  }
}
''',
            encoding="utf-8",
        )
        translated = self.translate(source)
        text = translated.read_text(encoding="utf-8")
        self.assertIn(".rule Extra", text)
        self.assertIn("'semantics: return 99;", text)
        self.run_command(self.perl, self.driver, "--check", "--mode=interpret", translated)

    def test_driver_altsyn_end_to_end(self):
        source = self.work / "direct.synthml"
        source.write_text(
            r'''
language "Direct" {
  skip /[ \t\n]+/;
  token NUMBER: Int = /[0-9]+/;
  rule Start {
    syntax: n:NUMBER EOF;
    semantics { return $n * 2; }
  }
}
''',
            encoding="utf-8",
        )
        output = self.work / "direct.py"
        self.run_command(
            self.perl,
            self.driver,
            "--altsyn",
            "--mode=interpret",
            "-T",
            "python3",
            "-o",
            output,
            source,
        )
        self.assertEqual(self.run_tool(output, "21\n").stdout, "42\n")

    def test_translation_diagnostics(self):
        source = self.work / "broken.synthml"
        source.write_text(
            'language "Broken" {\n  rule Start {\n    syntax: EOF\n    semantics { return 1; }\n  }\n}\n',
            encoding="utf-8",
        )
        result = self.run_command(self.synthml, "--check", source, code=1)
        self.assertRegex(result.stderr, r"^.*?:\d+:\d+: ")
        self.assertIn("parse error", result.stderr)
        missing = self.work / "missing.synthml"
        result = self.run_command(self.synthml, "--check", missing, code=1)
        self.assertIn("cannot read input file", result.stderr)
        result = self.run_command(self.synthml, "--not-an-option", source, code=2)
        self.assertIn("unknown option", result.stderr)

    def test_unknown_rule_facet_is_rejected(self):
        source = self.work / "facet-error.synthml"
        source.write_text(
            'language "BadFacet" {\n  rule Start {\n    syntax: EOF;\n    nonsense { return 0; }\n  }\n}\n',
            encoding="utf-8",
        )
        result = self.run_command(self.synthml, "--check", source, code=1)
        self.assertIn("unknown rule facet 'nonsense'", result.stderr)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--synthml")
    parser.add_argument("--driver", default=str(DEFAULT_DRIVER))
    parser.add_argument("--work-dir")
    parsed, remaining = parser.parse_known_args(argv)
    SynthMLTests.synthml_arg = parsed.synthml
    SynthMLTests.driver = Path(parsed.driver).resolve()
    if parsed.work_dir:
        Path(parsed.work_dir).mkdir(parents=True, exist_ok=True)
    unittest.main(argv=[sys.argv[0], *remaining], verbosity=2)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
