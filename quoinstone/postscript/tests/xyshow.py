"""Exercise xyshow against the CCAMR checker and the real driver."""
from pathlib import Path
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
checker, cli = sys.argv[1:]
runtime = project / "Runtime"
prefix = ""
for name, filename in (("new", "vm.lua"), ("install", "graphics.lua"),
                       ("new_resources", "font_resources.lua")):
    prefix += "local " + name + " = (function()\n"
    prefix += (runtime / filename).read_text() + "\nend)()\n"
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    assertions.write_text(prefix + (project / "tests/xyshow-check.lua").read_text())
    command = [checker, "xyshow", str(project / "Commands/xyshow.lua"), str(assertions)]
    subprocess.run(command, check=True)
    assertions.write_text("return false\n")
    if subprocess.run(command, capture_output=True).returncode == 0:
        raise SystemExit("checker accepted a deliberately wrong result")

font = ("/Box << /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 4 4] "
        "/Encoding [] /BuildChar {pop pop 5 0 setcharwidth} >> "
        "definefont setfont ")
for text, numbers, expected in (
    ("(A)", "[3 4 false]", "false 13.0 24.0\n"),
    ("()", "[false]", "false 10.0 20.0\n"),
    ("(AB)", "[1 2 3 4 /ignored]", "false 14.0 26.0\n"),
):
    source = font + "false 10 20 moveto " + text + " " + numbers + " xyshow currentpoint"
    result = subprocess.run([cli], input=source, text=True, capture_output=True, timeout=60)
    assert (result.returncode, result.stdout, result.stderr) == (0, expected, ""), result
print("xyshow checker and driver passed; checker rejected deliberately wrong result")
