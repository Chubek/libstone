"""Check clipping intersections and graphics-state snapshots in CCAMR."""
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
local rule = "nonzero"
if op.name == "eoclip" then rule = "evenodd" end
-- Unbounded device clip; a path remains current and the operand stack is untouched.
assert(#g.current.clip == 0)
vm.stack = {1, 2}; assert(g.path_command("moveto"))
vm.stack = {3, 4}; assert(g.path_command("lineto"))
vm.stack = {false}
assert(op.apply(vm))
assert(#vm.stack == 1 and vm.stack[1] == false)
assert(#g.current.path == 2 and g.current.point[1] == 3)
local entry = g.current.clip[1]
assert(entry.rule == rule and #entry.path == 2)
assert(entry.path[1].points[1] == 1 and entry.path[2].points[2] == 4)
-- The clip is independent of later current-path changes.
g.current.path[1].points[1] = 99
assert(entry.path[1].points[1] == 1)
assert(g.save())
assert(g.path_command("newpath"))
-- Empty path is an empty region, not the unbounded initial clip.
assert(op.apply(vm))
assert(#g.current.clip == 2 and #g.current.clip[2].path == 0)
assert(g.paint("fill"))
assert(#g.device.marks[1].state.clip == 2)
assert(#g.device.marks[1].state.clip[2].path == 0)
assert(g.restore())
assert(#g.current.clip == 1 and #g.current.path == 2)
assert(g.current.path[1].points[1] == 99)
assert(#g.device.marks[1].state.clip == 2)
-- The two fill rules coexist; neither reinterprets an earlier clip.
assert(g.intersect_clip("evenodd"))
assert(g.current.clip[1].rule == rule and g.current.clip[2].rule == "evenodd")
assert(g.paint("stroke"))
assert(#g.device.marks[2].state.clip == 2)
g.current.clip[1].path[1].points[1] = 7
assert(g.device.marks[2].state.clip[1].path[1].points[1] == 1)
-- Capacity errors leave the clipping region and current path untouched.
g.limit = 2
local ok, err = op.apply(vm)
assert(not ok and err == "limitcheck" and #g.current.clip == 2)
assert(#g.current.path == 0 and #vm.stack == 1 and vm.stack[1] == false)
-- Interpret recorded straight-edged paths using both filling rules. Two
-- overlapping, same-direction contours distinguish nonzero from even-odd.
local function winding(path, x, y)
  local w, first, last = 0, nil, nil
  local function edge(a, b)
    if not a or not b then return end
    local side = (b[1]-a[1])*(y-a[2]) - (x-a[1])*(b[2]-a[2])
    if a[2] <= y and b[2] > y and side > 0 then w = w + 1 end
    if a[2] > y and b[2] <= y and side < 0 then w = w - 1 end
  end
  for i = 1, #path do
    local seg = path[i]
    if seg.op == "moveto" then
      edge(last, first); first, last = seg.points, seg.points
    elseif seg.op == "lineto" then
      edge(last, seg.points); last = seg.points
    elseif seg.op == "closepath" then
      edge(last, first); last = first
    else error("unexpected segment") end
  end
  edge(last, first)
  return w
end
local function inside(clip, x, y)
  for i = 1, #clip do
    local item = clip[i]
    local w = winding(item.path, x, y)
    if item.rule == "nonzero" then
      if w == 0 then return false end
    elseif w % 2 == 0 then return false end
  end
  return true
end
local function rectangle(x0, y0, x1, y1)
  vm.stack = {x0,y0}; assert(g.path_command("moveto"))
  vm.stack = {x1,y0}; assert(g.path_command("lineto"))
  vm.stack = {x1,y1}; assert(g.path_command("lineto"))
  vm.stack = {x0,y1}; assert(g.path_command("lineto"))
  assert(g.path_command("closepath"))
end
install(vm); g = vm.graphics
rectangle(0,0,10,10); rectangle(0,0,10,10)
assert(op.apply(vm))
assert(inside(g.current.clip, 5, 5) == (rule == "nonzero"))
assert(not inside(g.current.clip, 15, 5))
assert(g.path_command("newpath"))
rectangle(5,0,15,10)
assert(g.intersect_clip("nonzero"))
assert(not inside(g.current.clip, 2, 5))
assert(inside(g.current.clip, 7, 5) == (rule == "nonzero"))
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
    for name in ("clip", "eoclip"):
        subprocess.run([str(checker), name, str(project / "Commands" / (name + ".lua")),
                        str(test)], check=True)
    test.write_text("return false\n")
    assert subprocess.run([str(checker), "clip", str(project / "Commands/clip.lua"),
                          str(test)], capture_output=True).returncode != 0
