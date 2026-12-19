"""Exercise binary tokens through the real scanner and execution reader."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
code = ""
for var, filename in (("new", "vm"), ("scan", "scanner"),
                      ("install_execution", "execution"), ("numeric", "numeric")):
    code += "local " + var + " = (function()\n" + (root / "Runtime" / (filename + ".lua")).read_text() + "\nend)()\n"
code += (root / "tests/binary-tokens.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-binary-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(code)
    command = [sys.argv[1], "dup", str(root / "Commands/dup.lua"), str(assertions)]
    subprocess.run(command, check=True)
    assertions.write_text("return false\n")
    if subprocess.run(command, capture_output=True).returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
