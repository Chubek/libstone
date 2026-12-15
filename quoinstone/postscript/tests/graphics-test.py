"""Run graphics service and command contracts with the CCAMR skill checker."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[3]
project = root / "quoinstone/postscript"
checker = Path(sys.argv[1]).resolve()
service = (project / "Runtime/graphics.lua").read_text()
cases = [("gsave", "graphics-check.lua"), ("grestore", "grestore-check.lua"),
         ("grestoreall", "grestore-check.lua"), ("setlinewidth", "linewidth-check.lua"),
         ("currentlinewidth", "currentlinewidth-check.lua"),
         ("currentmatrix", "currentmatrix-check.lua"),
         ("defaultmatrix", "currentmatrix-check.lua"),
         ("setmatrix", "setmatrix-check.lua"), ("initmatrix", "initmatrix-check.lua"),
         ("setgray", "setgray-check.lua"), ("currentgray", "currentgray-check.lua")]
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    for name, test in cases:
        assertions = Path(tmp) / test
        expected = "local expected, depth = 2, 1\n"
        if name == "grestoreall":
            expected = "local expected, depth = 1, 0\n"
        assertions.write_text("local install = (function()\n" + service +
                              "\nend)()\n" + expected +
                              (project / "tests" / test).read_text())
        subprocess.run([checker, name, project / "Commands" / (name + ".lua"),
                        assertions], check=True)
