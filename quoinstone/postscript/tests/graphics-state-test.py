"""Exercise each graphics state module in the actual CCAMR VM."""
from pathlib import Path
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
checker = Path(sys.argv[1]).resolve()
names = ["currentdash", "currentgstate", "currentlinecap", "currentlinejoin",
         "currentmiterlimit", "currentpoint", "gstate", "setdash", "setgstate",
         "setlinecap", "setlinejoin", "setmiterlimit", "copy"]
vm = (project / "Runtime/vm.lua").read_text()
graphics = (project / "Runtime/graphics.lua").read_text()
test = (project / "tests/graphics-state-check.lua").read_text()
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    for selected in names:
        prefix = "local new = (function()\n" + vm + "\nend)()\n"
        prefix += "local install = (function()\n" + graphics + "\nend)()\nlocal ops = {}\n"
        for name in names:
            if name == selected:
                prefix += f'ops["{name}"] = op\n'
            else:
                code = (project / "Commands" / (name + ".lua")).read_text()
                prefix += f'ops["{name}"] = (function()\n{code}\nend)()\n'
        assertions = Path(tmp) / (selected + ".lua")
        assertions.write_text(prefix + test)
        subprocess.run([checker, selected, project / "Commands" / (selected + ".lua"),
                        assertions], check=True)
    assertions.write_text(prefix + test.replace('vm.stack[2] == 5', 'vm.stack[2] == 999', 1))
    result = subprocess.run([checker, selected, project / "Commands" / (selected + ".lua"),
                             assertions], capture_output=True)
    assert result.returncode != 0, "checker accepted an incorrect result"
