"""Exercise tagged scalar stack operations in the CCAMR VM."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = {"copy": "copy", "index": "index", "roll": "roll",
         "cleartomark": "cleartomark", "counttomark": "counttomark",
         "rbracket": "]", "dup": "dup", "exch": "exch", "pop": "pop"}
prefix = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
prefix += "\nend)()\nlocal ops = {}\n"
for filename, name in names.items():
    prefix += f'ops["{name}"] = (function()\n'
    prefix += (root / "Commands" / (filename + ".lua")).read_text() + "\nend)()\n"
test = (root / "tests/stack-cvx.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-stack-cvx-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(prefix + test)
    for filename, name in names.items():
        subprocess.run([sys.argv[1], name, root / "Commands" / (filename + ".lua"),
                        assertions], check=True)
    assertions.write_text(prefix + test.replace("vm.stack[5] == 1", "vm.stack[5] == 999"))
    result = subprocess.run([sys.argv[1], "copy", root / "Commands/copy.lua",
                             assertions], capture_output=True)
    assert result.returncode != 0, "checker accepted an incorrect result"
