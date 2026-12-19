"""Verify binary operator directives and contracts using the CCAMR checker."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(__file__).resolve().parents[1]
modules = {
    "new": "vm",
    "scan": "scanner",
    "install_execution": "execution",
    "install_streams": "streams",
}
runtime = "".join(
    f"local {name} = (function()\n{(root / 'Runtime' / (file + '.lua')).read_text()}\nend)()\n"
    for name, file in modules.items()
)
with tempfile.TemporaryDirectory(prefix="ps-binary-operators-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(runtime + (root / "tests/binary-operators.lua").read_text())
    for name in ("currentobjectformat", "setobjectformat", "writeobject"):
        command = [sys.argv[1], name, str(root / "Commands" / (name + ".lua")), str(assertions)]
        subprocess.run(command, check=True)
    assertions.write_text("return false\n")
    assert subprocess.run(command, capture_output=True).returncode != 0
