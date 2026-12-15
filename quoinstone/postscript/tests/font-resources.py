"""Run the standalone font/resource service assertions in CCAMR."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
code += "\nend)()\nlocal new_resources = (function()\n"
code += (root / "Runtime/font_resources.lua").read_text()
code += "\nend)()\n" + (root / "tests/font-resources.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-font-resources-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(code)
    dup = root / "Commands/dup.lua"
    subprocess.run([sys.argv[1], "dup", str(dup), str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "dup", str(dup), str(assertions)],
                            capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
