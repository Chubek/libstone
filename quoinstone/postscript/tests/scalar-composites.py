"""Exercise executable scalar operands through the composite/dictionary modules."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = ("array", "string", "dict", "packedarray", "get", "put",
         "getinterval", "putinterval", "begin", "end", "def", "known",
         "load", "store", "undef", "where")
code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
code += "\nend)()\nlocal ops = {}\n"
for name in names:
    source = (root / "Commands" / (name + ".lua")).read_text()
    code += 'ops["' + name + '"] = (function()\n' + source + "\nend)()\n"
code += (root / "tests/scalar-composites.lua").read_text()
with tempfile.TemporaryDirectory(prefix="ps-scalar-composites-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(code)
    for name in names:
        subprocess.run([sys.argv[1], name, str(root / "Commands" / (name + ".lua")),
                        str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "array", str(root / "Commands/array.lua"),
                             str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
