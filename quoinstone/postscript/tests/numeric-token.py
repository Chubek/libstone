"""Run the standalone numeric service inside the CCAMR VM."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="ps-numeric-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text("local parse = (function()\n" +
                          (root / "Runtime/numeric.lua").read_text() +
                          "\nend)().parse\n" +
                          (root / "tests/numeric-token.lua").read_text())
    subprocess.run([sys.argv[1], "rcheck", str(root / "Commands/rcheck.lua"),
                    str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "rcheck", str(root / "Commands/rcheck.lua"),
                             str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
