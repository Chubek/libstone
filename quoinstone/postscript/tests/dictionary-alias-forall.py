"""Exercise forall with actual VM and execution services through CCAMR."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
code += "\nend)()\nlocal install = (function()\n"
code += (root / "Runtime/execution.lua").read_text() + "\nend)()\n"
code += (root / "tests/dictionary-alias-forall.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-dict-alias-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(code)
    command = [sys.argv[1], "forall", str(root / "Commands/forall.lua"), str(assertions)]
    subprocess.run(command, check=True)
    assertions.write_text("return false\n")
    if subprocess.run(command, capture_output=True).returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
