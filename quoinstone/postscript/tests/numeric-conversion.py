"""Check numeric conversion operators against the real VM and reader."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = ("cvi", "cvr")
with tempfile.TemporaryDirectory(prefix="ps-numeric-conv-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    code = ""
    for var, filename in (("new", "vm"), ("scan", "scanner"),
                          ("install_execution", "execution"), ("numeric", "numeric")):
        code += "local " + var + " = (function()\n" + (root / "Runtime" / (filename + ".lua")).read_text() + "\nend)()\n"
    code += "local ops = {}\n"
    for name in names:
        code += 'ops["' + name + '"] = (function()\n' + (root / "Commands" / (name + ".lua")).read_text() + "\nend)()\n"
    assertions.write_text(code + (root / "tests/numeric-conversion.lua").read_text())
    for name in names:
        subprocess.run([sys.argv[1], name, str(root / "Commands" / (name + ".lua")), str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "cvi", str(root / "Commands/cvi.lua"), str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
