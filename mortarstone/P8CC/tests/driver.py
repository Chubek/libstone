"""Exercise the unified command line against the real P8CC tools."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("driver", type=Path)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()

    def drive(*command, expected=0, tool="p8cc", stdin=None):
        result = subprocess.run(
            [sys.executable, args.driver.with_name(tool), "--build-dir", args.build_dir, *command],
            input=stdin, capture_output=True, text=True, timeout=30)
        if result.returncode != expected:
            raise AssertionError(f"{command}: {result.returncode}\n{result.stdout}{result.stderr}")
        return result

    with tempfile.TemporaryDirectory(prefix="p8cc-driver-test-") as work:
        root = Path(work)
        source = root / "example input.p8pas"
        source.write_text("program p: integer; begin return 6 * 7 end.", encoding="utf-8")
        object_file = root / "example object.p8"
        diagnostics = drive("compile", "-O", "--trace-pipeline", "--diagnostics=json",
                            source, "-o", object_file)
        stages = json.loads(diagnostics.stderr)["stages"]
        assert "asdl-rewrite" in stages
        assert stages[-1] == "emit-p8code"
        assert drive("verify", object_file).stdout == "verified\n"
        assert drive("run", object_file).stdout == "42\n"
        assert drive("interpret", object_file).stdout == "42\n"
        assert drive("run", source, "-O").stdout == "42\n"

        warning = root / "warning.p8pas"
        warning.write_text("program p: integer; begin return 6 div 0 end.", encoding="utf-8")
        lint = drive("--diagnostics=json", "--trace-pipeline", warning, tool="p8lint")
        lint_report = json.loads(lint.stderr)
        assert any("division-by-zero" in item["code"] for item in lint_report["diagnostics"])
        assert lint_report["stages"][-1] == "wetstone-analysis"
        assert lint.stdout == ""

        assembly = root / "example bytecode.p8a"
        assembly.write_text(drive("disassemble", object_file).stdout, encoding="utf-8")
        roundtrip = root / "roundtrip.p8"
        drive("assemble", assembly, roundtrip)
        assert roundtrip.read_bytes() == object_file.read_bytes()
        drive("optimize", source, roundtrip)
        assert roundtrip.read_bytes() == object_file.read_bytes()
        json.loads(drive("normalize", object_file, "0").stdout)

        word = root / "word.p8pas"
        word.write_text("program wordtest: i16; const a: i16 = 6; b: i16 = 7; "
                        "begin return a * b end.", encoding="utf-8")
        unoptimized = drive("disassemble", word).stdout
        rewritten = drive("disassemble", "--rewrite", word).stdout
        assert "MUL" in unoptimized and "MUL" not in rewritten
        assert drive("interpret", "--rewrite", word).stdout == "42\n"

        library = args.driver.parent.parent / "stdlib"
        for fragment in ("base", "os"):
            expanded = root / f"{fragment}.p8pas"
            expanded.write_text(subprocess.check_output(
                [sys.executable, library / "expand.py", library / "examples" / expanded.name],
                text=True, timeout=30), encoding="utf-8")
        assert drive("interpret", root / "base.p8pas").stdout == "42\n"
        hosted = root / "os.p8pas"
        hosted_object = root / "os.p8"
        drive("compile", "-O", hosted, "-o", hosted_object)
        for target in (hosted, hosted_object):
            denied = drive("interpret", target, expected=1, stdin="A")
            assert "host intrinsic capability not granted" in denied.stderr
            assert drive("interpret", "--host-intrinsics", target, stdin="A").stdout == "65\n"
        assert drive("interpret", "--host-intrinsics", hosted_object, stdin="").stdout == ""

        if args.native:
            output = root / "example native.s"
            drive("native", "-O", source, "-o", output)
            assert "pascalp8_entry" in output.read_text(encoding="utf-8")
            assert drive("native", assembly).stdout == output.read_text(encoding="utf-8")

        missing_period = "program repair: integer; begin return 42 end"
        source.write_text(missing_period, encoding="utf-8")
        invalid_output = root / "invalid.p8"
        drive("compile", "-O", source, "-o", invalid_output, expected=1)
        assert not invalid_output.exists()
        drive(source, tool="p8lint", expected=1)
        lint = drive("--repair", "--diagnostics=json", source, tool="p8lint")
        assert json.loads(lint.stderr)["repaired"]
        assert drive("run", source, "--repair").stdout == "42\n"
        assert source.read_text(encoding="utf-8") == missing_period


if __name__ == "__main__":
    main()
