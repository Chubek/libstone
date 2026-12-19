"""Exercise pathbbox against the real graphics service and bundled driver."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[3]
project = root / "quoinstone/postscript"
service = (project / "Runtime/graphics.lua").read_text()
test_source = r'''
local install = (function()
SERVICE
end)()
local vm = {stack = {}, limit = 100}
install(vm)
local g = vm.graphics
local ok, err = op.apply(vm)
assert(not ok and err == "nocurrentpoint" and #vm.stack == 0)
local function command(name, args)
  vm.stack = args
  assert(g.path_command(name))
end
command("moveto", {1, 2})
vm.stack = {false}
assert(op.apply(vm))
assert(vm.stack[1] == false and vm.stack[2] == 1 and vm.stack[3] == 2
  and vm.stack[4] == 1 and vm.stack[5] == 2)
command("curveto", {-5, 10, 8, -4, 3, 4})
command("moveto", {100, 200})
vm.stack = {false}
assert(op.apply(vm))
assert(vm.stack[2] == -5 and vm.stack[3] == -4
  and vm.stack[4] == 8 and vm.stack[5] == 10)
vm.stack = {false}
vm.limit = 4
ok, err = op.apply(vm)
assert(not ok and err == "stackoverflow" and #vm.stack == 1 and vm.stack[1] == false)
vm.limit = 100
g.current.ctm = {1, 1, 0, 1, 0, 0}
assert(op.apply(vm))
assert(vm.stack[2] == -5 and vm.stack[3] == -12
  and vm.stack[4] == 8 and vm.stack[5] == 15)
vm.stack = {false}
g.current.ctm = {0, 0, 0, 0, 0, 0}
ok, err = op.apply(vm)
assert(not ok and err == "undefinedresult" and #vm.stack == 1 and vm.stack[1] == false)
g.current.ctm = {1, 0, 0, 1, 0, 0}
command("newpath", {})
command("moveto", {1, 2})
command("moveto", {3, 4})
vm.stack = {}
assert(op.apply(vm))
assert(vm.stack[1] == 3 and vm.stack[2] == 4 and vm.stack[3] == 3 and vm.stack[4] == 4)
return true
'''.replace("SERVICE", service)
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    tmp = Path(tmp)
    checker = tmp / "check"
    subprocess.run(["c++", "-std=c++17", "-I" + str(root / "headstone/CCAMR/include"),
                    str(root / ".opencode/skills/postscript-to-ccamr/scripts/check.cpp"),
                    "-o", str(checker)], check=True)
    test = tmp / "test.lua"
    test.write_text(test_source)
    command = [str(checker), "pathbbox", str(project / "Commands/pathbbox.lua"), str(test)]
    subprocess.run(command, check=True)
    test.write_text("return false\n")
    assert subprocess.run(command, capture_output=True).returncode != 0

if len(sys.argv) > 1:
    source = "1 2 moveto -5 10 8 -4 3 4 curveto 100 200 moveto pathbbox"
    result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
    assert result.returncode == 0, result.stderr
    assert [float(x) for x in result.stdout.split()] == [-5, -4, 8, 10], result.stdout
    print("pathbbox driver passed")
