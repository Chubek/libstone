"""Exercise composite copy, brackets and VM allocation operators in CCAMR."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = {"copy": "copy", "rbracket": "]", "setglobal": "setglobal",
         "currentglobal": "currentglobal"}
code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
code += "\nend)()\nlocal ops = {}\n"
for filename, name in names.items():
    source = (root / "Commands" / (filename + ".lua")).read_text()
    code += 'ops["' + name + '"] = (function()\n' + source + "\nend)()\n"
code += (root / "tests/copy-bracket.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-copy-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(code)
    for filename, name in names.items():
        subprocess.run([sys.argv[1], name, str(root / "Commands" / (filename + ".lua")),
                        str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "copy", str(root / "Commands/copy.lua"),
                             str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
