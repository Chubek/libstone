"""Exercise path modules in CCAMR with the actual graphics service."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
project = root / "quoinstone/postscript"
service = (project / "Runtime/graphics.lua").read_text()
names = ("moveto", "lineto", "rmoveto", "rlineto", "curveto",
         "rcurveto", "closepath", "newpath")
assertions = r'''
local install = (function()
SERVICE
end)()
local vm = {stack = {}, limit = 100}
install(vm)
local g = vm.graphics
local name = op.name
local n = 2
if name == "curveto" or name == "rcurveto" then n = 6 end
if name == "newpath" or name == "closepath" then n = 0 end
if n > 0 then
  local ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow")
  vm.stack = {false}
  for i = 1, n do vm.stack[i + 1] = 1 end
  vm.stack[n + 1] = false
  ok, err = op.apply(vm)
  assert(not ok and err == "typecheck" and #vm.stack == n + 1 and vm.stack[1] == false)
  vm.stack[n + 1] = 1
  if name ~= "moveto" then
    ok, err = op.apply(vm)
    assert(not ok and err == "nocurrentpoint" and #vm.stack == n + 1)
  end
end
vm.stack = {2, 3}
assert(g.path_command("moveto"))
g.current.ctm = {2, 0, 0, 3, 10, 20}
vm.stack = {false}
for i = 1, n do vm.stack[i + 1] = i end
assert(op.apply(vm))
assert(#vm.stack == 1 and vm.stack[1] == false)
if name == "newpath" then
  assert(#g.current.path == 0 and not g.current.point)
elseif name == "closepath" then
  assert(g.current.path[2].op == "closepath")
  assert(g.current.point[1] == 2 and g.current.point[2] == 3)
else
  local p = g.current.path[2]
  local relative = string.sub(name, 1, 1) == "r"
  local x, y = 12, 26
  if relative then x, y = 4, 9 end
  assert(p.points[1] == x and p.points[2] == y)
  if n == 6 then
    if relative then x, y = 12, 21 else x, y = 20, 38 end
    assert(g.current.point[1] == x and g.current.point[2] == y)
  end
end
vm.stack = {1, 2}
assert(g.path_command("moveto"))
assert(g.save())
vm.stack = {3, 4}
assert(g.path_command("lineto"))
assert(g.restore())
assert(g.current.point[1] == 12 and g.current.point[2] == 26)
assert(g.path_command("closepath"))
local before = #g.current.path
assert(g.path_command("closepath") and #g.current.path == before)
vm.stack = {1, 1}
assert(g.path_command("rlineto"))
assert(g.current.path[before + 1].op == "moveto")
assert(g.current.path[before + 2].op == "lineto")
return true
'''.replace("SERVICE", service)
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    tmp = Path(tmp)
    checker = tmp / "check"
    subprocess.run(["c++", "-std=c++17", "-I" + str(root / "headstone/CCAMR/include"),
                    str(root / ".opencode/skills/postscript-to-ccamr/scripts/check.cpp"),
                    "-o", str(checker)], check=True)
    test = tmp / "assertions.lua"
    test.write_text(assertions)
    for name in names:
        subprocess.run([str(checker), name, str(project / "Commands" / (name + ".lua")),
                        str(test)], check=True)
    test.write_text("return false\n")
    result = subprocess.run([str(checker), "moveto",
                             str(project / "Commands/moveto.lua"), str(test)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    assert result.returncode != 0, "checker accepted a wrong result"
