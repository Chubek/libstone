"""Check scalar operands against the real VM and the CCAMR operator checker."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = ("cvs", "setglobal", "setpacking", "srand")
code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
code += "\nend)()\nlocal ops = {}\n"
for name in names:
    code += 'ops["' + name + '"] = (function()\n'
    code += (root / "Commands" / (name + ".lua")).read_text() + "\nend)()\n"
code += (root / "tests/scalar-state-check.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-scalar-state-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(code)
    for name in names:
        subprocess.run([sys.argv[1], name, str(root / "Commands" / (name + ".lua")),
                        str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "cvs", str(root / "Commands/cvs.lua"),
                             str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
