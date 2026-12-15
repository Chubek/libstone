"""Exercise font lookup commands with explicitly populated resource mappings."""
from pathlib import Path
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
prefix = "local new = (function()\n" + (project / "Runtime/vm.lua").read_text()
prefix += "\nend)()\nlocal new_resources = (function()\n"
prefix += (project / "Runtime/font_resources.lua").read_text() + "\nend)()\n"
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(prefix + (project / "tests/font-lookup.lua").read_text())
    for name in ("findfont", "undefinefont"):
        subprocess.run([sys.argv[1], name, project / "Commands" / (name + ".lua"),
                        assertions], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "findfont", project / "Commands/findfont.lua",
                             assertions], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("font lookup checks passed; checker rejected deliberately wrong result")
