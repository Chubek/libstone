"""Exercise tangent operators with the actual CCAMR graphics service."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
project = root / "quoinstone/postscript"
service = (project / "Runtime/graphics.lua").read_text()
tests = r'''
local install = (function()
SERVICE
end)()
local vm = {stack = {}, limit = 100}
install(vm)
local g = vm.graphics
local function near(a,b) return math.abs(a-b) < 0.00001 end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false, 0, 0, 1, 1, false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and #vm.stack == 6)
vm.stack = {0, 0, 1, 1, 1}
ok, err = op.apply(vm)
assert(not ok and err == "nocurrentpoint" and #vm.stack == 5)
vm.stack = {0, 0}
assert(g.path_command("moveto"))
vm.stack = {false, 1, 0, 1, 1, 0.5}
assert(op.apply(vm))
assert(vm.stack[1] == false)
if op.name == "arcto" then
  assert(#vm.stack == 5 and near(vm.stack[2], 0.5) and near(vm.stack[3], 0))
  assert(near(vm.stack[4], 1) and near(vm.stack[5], 0.5))
else assert(#vm.stack == 1) end
assert(#g.current.path == 3 and g.current.path[2].op == "lineto")
assert(near(g.current.point[1], 1) and near(g.current.point[2], 0.5))
assert(g.path_command("newpath"))
vm.stack = {0, 0}; assert(g.path_command("moveto"))
vm.stack = {1, 0, 2, 0, 1}; assert(op.apply(vm))
assert(near(g.current.point[1], 1) and near(g.current.point[2], 0))
assert(g.path_command("newpath"))
vm.stack = {0, 0}; assert(g.path_command("moveto"))
vm.stack = {0, 0, 2, 0, 1}; ok, err = op.apply(vm)
assert(not ok and err == "undefinedresult" and #vm.stack == 5 and #g.current.path == 1)
assert(g.path_command("newpath"))
g.current.ctm = {2, 0, 0, 3, 10, 20}
vm.stack = {0, 0}; assert(g.path_command("moveto"))
vm.stack = {1, 0, 1, 1, -1}; assert(op.apply(vm))
if op.name == "arcto" then
  assert(near(vm.stack[1], 2) and near(vm.stack[2], 0))
  assert(near(vm.stack[3], 1) and near(vm.stack[4], -1))
end
assert(near(g.current.point[1], 12) and near(g.current.point[2], 17))
g.current.ctm = {0, 0, 0, 0, 0, 0}
vm.stack = {1, 0, 1, 1, 1}; ok, err = op.apply(vm)
assert(not ok and err == "undefinedresult" and #vm.stack == 5)
return true
'''.replace("SERVICE", service)
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    tmp = Path(tmp)
    checker = tmp / "check"
    subprocess.run(["c++", "-std=c++17", "-I" + str(root / "headstone/CCAMR/include"),
                    str(root / ".opencode/skills/postscript-to-ccamr/scripts/check.cpp"),
                    "-o", str(checker)], check=True)
    test = tmp / "assertions.lua"
    test.write_text(tests)
    for name in ("arct", "arcto"):
        subprocess.run([str(checker), name, str(project / "Commands" / (name + ".lua")),
                        str(test)], check=True)
    test.write_text("return false\n")
    assert subprocess.run([str(checker), "arct", str(project / "Commands/arct.lua"),
                          str(test)], capture_output=True).returncode != 0
