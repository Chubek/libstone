import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("cli", type=Path)
    parser.add_argument("scripts", type=Path)
    parser.add_argument("--ccamr", action="store_true")
    parser.add_argument("--xtl", action="store_true")
    parser.add_argument("--lazuli", action="store_true")
    args = parser.parse_args()

    environment = os.environ.copy()
    for key in ("SKML_STD_PATH", "SKEMATA_SPECS_PATH", "SKEMATA_EXTN1_PATH", "SKEMATA_PLUGINS_PATH"):
        environment.pop(key, None)

    with tempfile.TemporaryDirectory(prefix="skemata-test-", dir=Path.cwd()) as temp:
        work = Path(temp)

        def cli(*command, data=b"", success=True, env=environment):
            result = subprocess.run(
                [args.cli, *command], input=data, capture_output=True, env=env, cwd=work
            )
            if (result.returncode == 0) != success:
                raise AssertionError(f"{command}: {result.returncode}: {result.stderr!r}")
            return result

        payload = b"abc\0\xff"
        assert cli("serialize", "raw_octets", data=payload).stdout == payload
        assert cli("serialize", "netstring", data=payload).stdout == b"5:" + payload + b","
        assert cli("deserialize", "netstring", data=b"5:" + payload + b",").stdout == payload
        assert cli("validate", "netstring", data=b"0:,").stdout == b""
        assert b"netstring" in cli("validate", "netstring", data=b"00:,", success=False).stderr
        assert b"UTF-8" in cli("validate", "utf8_text", data=b"\xc0\x80", success=False).stderr
        text = b"a" * 257 + "日本語".encode()
        assert cli("deserialize", "utf8_text", data=text).stdout == text
        assert b"UTF-8" in cli("validate", "utf8_text", data=text + b"\xff", success=False).stderr
        assert b"skemata_netstring_serialize" in cli("generate", "netstring").stdout

        overrides = work / "specs"
        overrides.mkdir()
        (overrides / "netstring.skml").write_text('format alternate { schema = "custom"; }\n')
        env = dict(environment, SKEMATA_SPECS_PATH=str(overrides))
        ir = json.loads(cli("ir", "netstring", env=env).stdout)
        assert ir["name"] == "alternate"
        assert {"op": "schema", "operands": ["custom"]} in ir["operations"]
        cli("--plugin-path", overrides, "check", "raw_octets")

        def script_test(filename, spec_name, wire):
            extension = work / filename
            extension.write_bytes((args.scripts / filename).read_bytes())
            spec = args.scripts / spec_name
            opts = ("--extension-path", work)
            assert cli(*opts, "serialize", spec, data=payload).stdout == wire
            assert cli(*opts, "deserialize", spec, data=wire).stdout == payload
            assert cli(*opts, "validate", spec, data=wire).stdout == b""
            extension.unlink()

        if args.ccamr:
            script_test("netstring.lua", "script_netstring.skml", b"5:" + payload + b",")
        if args.xtl:
            script_test("frame32.tcl", "script_frame32.skml", b"\0\0\0\5" + payload)
        if args.lazuli:
            script_test("tagged_octets.rb", "script_tagged_octets.skml", b"OCT:" + payload)


if __name__ == "__main__":
    main()
