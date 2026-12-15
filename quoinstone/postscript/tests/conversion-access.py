"""Exercise access and conversion modules against the actual VM and metadata."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
check = sys.argv[1]
names = ("rcheck", "wcheck")
with tempfile.TemporaryDirectory(prefix="ps-conversion-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text() + "\nend)()\nlocal ops = {}\n"
    for name in names:
        code += 'ops["' + name + '"] = (function()\n' + (root / "Commands" / (name + ".lua")).read_text() + "\nend)()\n"
    assertions.write_text(code + (root / "tests/conversion-access.lua").read_text())
    for name in names:
        subprocess.run([check, name, str(root / "Commands" / (name + ".lua")), str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([check, "rcheck", str(root / "Commands/rcheck.lua"), str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
