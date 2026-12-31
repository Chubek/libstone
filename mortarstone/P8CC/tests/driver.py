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

    def drive(*command, expected=0):
        result = subprocess.run(
            [sys.executable, args.driver, "--build-dir", args.build_dir, *command],
            capture_output=True, text=True, timeout=30)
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
        assert json.loads(diagnostics.stderr)["stages"][-1] == "emit-p8code"
        assert drive("verify", object_file).stdout == "verified\n"
        assert drive("run", object_file).stdout == "42\n"
        assert drive("run", source, "-O").stdout == "42\n"

        assembly = root / "example bytecode.p8a"
        assembly.write_text(drive("disassemble", object_file).stdout, encoding="utf-8")
        roundtrip = root / "roundtrip.p8"
        drive("assemble", assembly, roundtrip)
        assert roundtrip.read_bytes() == object_file.read_bytes()
        drive("optimize", source, roundtrip)
        assert roundtrip.read_bytes() == object_file.read_bytes()
        json.loads(drive("normalize", object_file, "0").stdout)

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
        assert drive("run", source, "--repair").stdout == "42\n"
        assert source.read_text(encoding="utf-8") == missing_period


if __name__ == "__main__":
    main()
