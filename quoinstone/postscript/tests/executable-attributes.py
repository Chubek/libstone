"""Check executable attribute operators against the bundled VM."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = ("cvlit", "xcheck")
with tempfile.TemporaryDirectory(prefix="ps-attributes-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    code = "local new = (function()\n" + (root / "Runtime/vm.lua").read_text()
    code += "\nend)()\nlocal ops = {}\n"
    for name in names:
        code += 'ops["' + name + '"] = (function()\n'
        code += (root / "Commands" / (name + ".lua")).read_text() + "\nend)()\n"
    assertions.write_text(code + (root / "tests/executable-attributes.lua").read_text())
    for name in names:
        subprocess.run([sys.argv[1], name, str(root / "Commands" / (name + ".lua")),
                        str(assertions)], check=True)
    assertions.write_text("return false\n")
    result = subprocess.run([sys.argv[1], "xcheck", str(root / "Commands/xcheck.lua"),
                            str(assertions)], capture_output=True)
    if result.returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")
    print("checker rejected deliberately wrong result")
