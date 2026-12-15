"""Check arc construction and recording-device paint operations in CCAMR."""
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
local function near(a, b) return math.abs(a - b) < 0.000001 end
if op.name == "arc" or op.name == "arcn" then
  local ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow")
  vm.stack = {false, 0, 0, 1, 0, false}
  ok, err = op.apply(vm)
  assert(not ok and err == "typecheck" and #vm.stack == 6 and vm.stack[1] == false)
  vm.stack = {false, 0, 0, 1, 0, 90}
  if op.name == "arcn" then vm.stack[6] = -90 end
  assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
  assert(#g.current.path == 2 and g.current.path[1].op == "moveto")
  local p = g.current.path[2]
  assert(p.op == "curveto" and near(p.points[5], 0))
  local sign = 1
  if op.name == "arcn" then sign = -1 end
  assert(near(p.points[6], sign) and near(p.points[2], sign * 0.5522847498))
  g.current.ctm = {2, 0, 0, 3, 10, 20}
  vm.stack = {0, 0, 1, 0, 450}
  if op.name == "arcn" then vm.stack[5] = -450 end
  assert(op.apply(vm))
  assert(#g.current.path == 8 and g.current.path[3].op == "lineto")
  assert(near(g.current.point[1], 10) and near(g.current.point[2], 20 + sign * 3))
  local size = #g.current.path
  vm.stack = {0, 0, 1, 0, 400000}
  if op.name == "arcn" then vm.stack[5] = -400000 end
  ok, err = op.apply(vm)
  assert(not ok and err == "limitcheck" and #g.current.path == size and #vm.stack == 5)
  assert(g.path_command("newpath"))
  vm.stack = {0, 0, -2, 0, 0}
  assert(op.apply(vm))
  assert(#g.current.path == 2 and near(g.current.path[1].points[1], 6))
  assert(g.path_command("newpath"))
  vm.stack = {0, 0, 1, 0, -90}
  if op.name == "arcn" then vm.stack[5] = 90 end
  assert(op.apply(vm))
  assert(#g.current.path == 4 and near(g.current.point[2], 20 - sign * 3))
else
  vm.stack = {2, 3}
  assert(g.path_command("moveto"))
  vm.stack = {4, 5}
  assert(g.path_command("lineto"))
  g.current.color = {0.4}
  g.current.linewidth = 7
  assert(g.save())
  vm.stack = {false}
  assert(op.apply(vm) and vm.stack[1] == false)
  local mark = g.device.marks[1]
  assert(mark.operation == op.name and #mark.state.path == 2)
  assert(mark.state.linewidth == 7 and mark.state.color[1] == 0.4)
  assert(#g.current.path == 0 and not g.current.point)
  g.current.color[1] = 0.8
  assert(mark.state.color[1] == 0.4)
  assert(g.restore() and #g.current.path == 2)
  assert(op.apply(vm) and #g.device.marks == 2)
  assert(g.device.marks[1].state.device == nil)
end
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
    for name in ("arc", "arcn", "fill", "eofill", "stroke"):
        subprocess.run([str(checker), name, str(project / "Commands" / (name + ".lua")),
                        str(test)], check=True)
    test.write_text("return false\n")
    assert subprocess.run([str(checker), "arc", str(project / "Commands/arc.lua"),
                           str(test)], capture_output=True).returncode != 0
