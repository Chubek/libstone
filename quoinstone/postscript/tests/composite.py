"""Run composite integration assertions in CCAMR and check each module's metadata."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
check = sys.argv[1]
names = ("array", "string", "packedarray", "aload", "astore", "getinterval",
         "putinterval", "search", "anchorsearch", "get", "put", "length")
runtime = (root / "Runtime/vm.lua").read_text()
tests = (root / "tests/composite.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-composite-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    code = "local new = (function()\n" + runtime + "\nend)()\nlocal ops = {}\n"
    for name in names:
        source = (root / "Commands" / (name + ".lua")).read_text()
        code += 'ops["' + name + '"] = (function()\n' + source + "\nend)()\n"
    assertions.write_text(code + tests)
    for name in names:
        subprocess.run([check, name, str(root / "Commands" / (name + ".lua")),
                        str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([check, "array", str(root / "Commands/array.lua"),
                             str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
