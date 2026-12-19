"""Check procedure operators through quoin-ps or the CCAMR module checker."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def run_checker(checker):
    root = Path(__file__).resolve().parents[1]
    vm = (root / "Runtime/vm.lua").read_text()
    code = "local new = (function()\n" + vm + "\nend)()\nlocal ops = {}\n"
    for name in ("bind", "currentpacking", "setpacking"):
        command = (root / "Commands" / f"{name}.lua").read_text()
        code += f"ops.{name} = (function()\n{command}\nend)()\n"
    code += "ops[op.name] = op\n"
    code += (root / "tests/procedure-operators-check.lua").read_text()
    with tempfile.TemporaryDirectory(prefix="ps-procedure-", dir="/tmp/opencode") as tmp:
        assertions = Path(tmp) / "assertions.lua"
        assertions.write_text(code)
        for name in ("bind", "currentpacking"):
            subprocess.run([checker, name, root / "Commands" / f"{name}.lua", assertions],
                           check=True)
        assertions.write_text(code.replace("wrapped[3] == false", "wrapped[3] == true", 1))
        wrong = subprocess.run([checker, "currentpacking", root / "Commands/currentpacking.lua",
                                assertions], capture_output=True)
        assert wrong.returncode != 0, "checker accepted the wrong initial packing state"


def run_driver(cli, ghostscript):
    # Each successful program prints its results and leaves no operands.
    cases = (
        ("currentpacking == true setpacking currentpacking == {1} type == "
         "false setpacking currentpacking == {1} type ==",
         "false\ntrue\npackedarraytype\nfalse\narraytype\n"),
        ("save true setpacking currentpacking == restore currentpacking ==", "true\nfalse\n"),
        ("/early {2 3 add} bind def /late {2 3 add} def /add {pop pop 99} def early == late ==",
         "5\n99\n"),
        ("1 dict begin /add {pop pop 9} def /p {2 3 add} bind def "
         "/p load 2 get type == p == end",
         "nametype\n9\n"),
        ("{ /add unknown 1 false } bind dup 0 get xcheck == dup 1 get type == "
         "3 get type ==",
         "false\nnametype\nnametype\n"),
        ("{add {mul}} bind dup wcheck == dup 0 get type == "
         "1 get dup wcheck == 0 get type ==",
         "true\noperatortype\nfalse\noperatortype\n"),
        ("{add {mul}} readonly bind 1 get 0 get type ==",
         "nametype\n"),
        ("/inside [ /add cvx ] def { //inside } bind 0 get dup xcheck == 0 get type ==",
         "false\nnametype\n"),
        ("true setpacking /p {2 3 add} noaccess bind def /p load rcheck == "
         "false setpacking {2 3 add} executeonly bind exec ==",
         "false\n5\n"),
        ("true setpacking {2 3 add} executeonly bind "
         "/execPacked exch def /add {pop pop 99} def execPacked ==",
         "5\n"),
        ("/p {add} def /p load executeonly bind pop /p load 0 get type ==",
         "nametype\n"),
        ("/p {add} def save /p load bind pop /p load 0 get type == "
         "restore /p load 0 get type ==",
         "operatortype\nnametype\n"),
    )
    for source, output in cases:
        child = subprocess.run([cli], input=source, capture_output=True, text=True, timeout=30)
        assert (child.returncode, child.stdout, child.stderr) == (0, output, ""), (
            source, child)
        if ghostscript:
            reference = subprocess.run([ghostscript, "-q", "-dNODISPLAY", "-dBATCH", "-c",
                                        source], capture_output=True, text=True, timeout=30)
            assert (reference.returncode, reference.stdout, reference.stderr) == (0, output, ""), (
                source, reference)

    for source, error in (("bind", "stackunderflow at byte 0\n"),
                          ("42 bind", "typecheck at byte 3\n"),
                          ("[] bind", "typecheck at byte 3\n")):
        child = subprocess.run([cli], input=source, capture_output=True, text=True, timeout=30)
        assert (child.returncode, child.stdout, child.stderr) == (1, "", error), (source, child)


parser = argparse.ArgumentParser(description=__doc__)
mode = parser.add_mutually_exclusive_group(required=True)
mode.add_argument("--driver")
mode.add_argument("--checker")
parser.add_argument("--ghostscript")
args = parser.parse_args()
if args.driver:
    run_driver(args.driver, args.ghostscript)
else:
    run_checker(args.checker)
