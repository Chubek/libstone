"""Exercise color query modules and registration in the CCAMR driver."""
from pathlib import Path
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
checker, driver = map(Path, sys.argv[1:3])
names = ("currentrgbcolor", "currenthsbcolor", "currentcmykcolor", "currentgray")
vm = (project / "Runtime/vm.lua").read_text()
graphics = (project / "Runtime/graphics.lua").read_text()
test = (project / "tests/color-query.lua").read_text()
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    for selected in names:
        prefix = "local new = (function()\n" + vm + "\nend)()\n"
        prefix += "local install = (function()\n" + graphics + "\nend)()\nlocal ops = {}\n"
        for name in names:
            code = (project / "Commands" / (name + ".lua")).read_text()
            prefix += f'ops["{name}"] = op\n' if name == selected else (
                f'ops["{name}"] = (function()\n{code}\nend)()\n')
        assertions = Path(tmp) / "assertions.lua"
        assertions.write_text(prefix + test)
        subprocess.run([checker, selected, project / "Commands" / (selected + ".lua"),
                        assertions], check=True)
    assertions.write_text(prefix + test.replace("{1, 0, 0})", "{0, 0, 0})", 1))
    result = subprocess.run([checker, selected, project / "Commands" / (selected + ".lua"),
                             assertions], capture_output=True)
    assert result.returncode != 0, "checker accepted an incorrect result"

source = "1 0 0 setrgbcolor currentrgbcolor currenthsbcolor currentcmykcolor currentgray"
result = subprocess.run([driver], input=source, text=True, capture_output=True)
assert (result.returncode, result.stdout, result.stderr) == (
    0, "1 0 0 0.0 1.0 1 0.0 1.0 1.0 0.0 0.3\n", ""
), (result.returncode, result.stdout, result.stderr)
print("color query driver passed")
