"""Verify path operators in the CCAMR checker and bundled interpreter."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[3]
project = root / "quoinstone/postscript"

assertions = r'''
local vm = {stack = {false}, limit = 100, execution = {},
  is_procedure = function(p) return type(p) == "table" and p.executable end,
  composite_can_execute = function(p) return p.access end}
install(vm)
local g, name = vm.graphics, op.name
local function path(name, args)
  local saved = vm.stack
  vm.stack = args
  assert(g.path_command(name))
  vm.stack = saved
end
local function fails(error)
  local n = #vm.stack
  local ok, err = op.apply(vm)
  assert(not ok and err == error and #vm.stack == n and vm.stack[1] == false)
end

if name == "flattenpath" then
  local empty = g.current.path
  assert(op.apply(vm) and empty == g.current.path and #vm.stack == 1)
  path("moveto", {1, 0})
  path("curveto", {100, 0, -100, 0, 2, 0})
  path("lineto", {20, 0})
  path("closepath", {})
  local before = g.current.path
  g.current.ctm = {0, 0, 0, 0, 0, 0}
  assert(op.apply(vm) and #g.current.path > #before)
  local flat, overshot = g.current.path, false
  for i = 2, #flat - 1 do
    assert(flat[i].op == "lineto")
    if flat[i].points[1] < 0 then overshot = true end
  end
  assert(overshot and flat[1] == before[1] and flat[#flat - 1] == before[3])
  assert(flat[#flat] == before[4] and g.current.point[1] == 1 and g.current.subpath[1] == 1)
  assert(op.apply(vm) and g.current.path == flat)
  g.current.ctm = {1, 0, 0, 1, 0, 0}
  path("curveto", {0, 1e20, 1e20, 1e20, 1e20, 0})
  fails("limitcheck")
  assert(g.current.path == flat and flat[#flat].op == "curveto")
elseif name == "initclip" then
  path("moveto", {10, 20})
  assert(g.intersect_clip("nonzero") and g.save())
  local state = g.current
  local clip_stack, current_path, matrix = state.clip_stack, state.path, state.ctm
  assert(op.apply(vm))
  assert(#state.clip == 0 and state.clip_stack == clip_stack and state.path == current_path)
  assert(state.ctm == matrix and vm.stack[1] == false and #vm.stack == 1)
  assert(g.restore() and #g.current.clip == 1)
  assert(g.use_null_device() and g.intersect_clip("evenodd") and op.apply(vm))
  assert(#g.current.clip == 1 and g.current.clip[1].path[1].op == "moveto")
elseif name == "pathforall" then
  local p = {executable = true, access = true}
  local q = {executable = true, access = true}
  local denied = {executable = true, access = false}
  fails("stackunderflow")
  vm.stack = {false, denied, p, p, false}
  fails("typecheck")
  vm.stack[5] = p
  fails("invalidaccess")
  vm.stack[2] = p
  assert(op.apply(vm) and #vm.stack == 1 and #vm.execution == 0)
  path("moveto", {100, 100})
  path("moveto", {2, 4})
  path("lineto", {4, 8})
  g.current.ctm = {2, 0, 0, 4, 0, 0}
  vm.stack = {false, p, q, p, p}
  assert(op.apply(vm) and #vm.stack == 1 and #vm.execution == 1)
  local frame = vm.execution[1]
  path("newpath", {})
  local xy = frame.next(frame)
  assert(frame.kind == "loop" and frame.proc == p and xy[1] == 1 and xy[2] == 1)
  xy = frame.next(frame)
  assert(frame.proc == q and xy[1] == 2 and xy[2] == 2 and frame.next(frame) == nil)
elseif name == "currentflat" then
  vm.limit = 1
  fails("stackoverflow")
  vm.limit = 2
  assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == 0.25)
elseif name == "setflat" then
  vm.stack = {}
  local ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow")
  vm.stack = {false, false}
  fails("typecheck")
  vm.stack[2] = -1
  assert(op.apply(vm) and #vm.stack == 1 and g.current.flatness == 0.2)
  vm.stack[2] = 1000
  assert(op.apply(vm) and g.current.flatness == 100)
elseif name == "setbbox" then
  fails("stackunderflow")
  vm.stack = {false, 0, true, 10, 10}
  fails("typecheck")
  vm.stack = {false, 0, 0, -1, 10}
  fails("rangecheck")
  vm.stack = {false, 0, 0, math.huge, 10}
  fails("rangecheck")
  assert(g.current.path_box == nil)
  vm.stack = {false, 0, 0, 10, 10}
  assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
  assert(g.current.point == nil and #g.current.path == 0)
  local box = g.current.path_box
  vm.stack = {false, 0, 2, 10, -1}
  fails("rangecheck")
  assert(g.current.path_box == box)
  path("moveto", {1, 1})
  local point = g.current.point
  vm.stack = {false, 1, 20, 2, 2, 3, 3}
  local ok, err = g.path_command("curveto")
  assert(not ok and err == "rangecheck" and #vm.stack == 7 and vm.stack[3] == 20)
  assert(g.current.point == point and #g.current.path == 1)
  local glyph = {{op = "moveto", points = {3, 4}}, {op = "lineto", points = {12, 4}}}
  ok, err = g.append_text_path(glyph, {2, 2})
  assert(not ok and err == "rangecheck" and g.current.point == point and #g.current.path == 1)
  ok, err = g.append_text_path(nil, {22, 2})
  assert(not ok and err == "rangecheck" and g.current.point == point and #g.current.path == 1)
  glyph[2].points[1] = 4
  assert(g.append_text_path(glyph, {2, 2}) and #g.current.path == 4 and g.current.point[1] == 2)
end
return true
'''

if "--driver-only" not in sys.argv[2:]:
    with tempfile.TemporaryDirectory() as tmp:
        test = Path(tmp) / "assertions.lua"
        graphics = (project / "Runtime/graphics.lua").read_text()
        test.write_text("local install = (function()\n" + graphics + "\nend)()\n" + assertions)
        checker = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(tmp) / "check"
        if len(sys.argv) <= 2:
            subprocess.run(["c++", "-std=c++17", "-I" + str(root / "headstone/CCAMR/include"),
                            str(root / ".opencode/skills/postscript-to-ccamr/scripts/check.cpp"),
                            "-o", str(checker)], check=True)
        for name in ("flattenpath", "initclip", "pathforall", "currentflat", "setflat", "setbbox"):
            command = [str(checker), name, str(project / "Commands" / (name + ".lua")), str(test)]
            subprocess.run(command, check=True)
        test.write_text("return false\n")
        assert subprocess.run(command, capture_output=True).returncode != 0


def run(source):
    result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True, timeout=30)
    assert result.returncode == 0 and not result.stderr, (source, result)
    return result.stdout.split()


def fails_with(source, error):
    result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True, timeout=30)
    assert result.returncode == 1 and result.stderr.startswith(error), (source, result)


assert run("""
false 99 99 moveto 10 20 moveto 20 24 lineto
22 26 24 28 26 30 curveto closepath 2 4 scale
{1 newpath 2 2 scale} {2} {3} {4} pathforall currentflat
""") == ["false", "5.0", "5.0", "1", "10.0", "6.0", "2",
         "11.0", "6.5", "12.0", "7.0", "13.0", "7.5", "3", "4", "0.25"]

assert run("1 2 moveto 3 4 lineto {exit} {99} {} {} pathforall 5") == ["1.0", "2.0", "5"]
assert run("1 2 moveto {{pop pop stop} {} {} {} pathforall 99} stopped 5") == ["true", "5"]
assert run("1 2 moveto {pop pop 8} executeonly {} {} {} pathforall") == ["8"]
assert run("{ {} noaccess {} {} {} pathforall } stopped")[-1] == "true"
assert run("0 0 10 0 90 arc {pop pop} {} {6 {pop} repeat 7} {} pathforall") == ["7"]

overflow = subprocess.run([sys.argv[1]],
                          input="0 0 moveto 1 1 2 2 3 3 curveto "
                                "1020 array aload pop {pop pop} {} {} {} pathforall",
                          text=True, capture_output=True, timeout=30)
assert overflow.returncode == 1 and overflow.stderr.startswith("stackoverflow"), overflow

fine, coarse = map(int, run("""
/curve {newpath 0 0 moveto 0 100 100 100 100 0 curveto} def
/lines {0 {pop pop} {pop pop 1 add} {badcurve} {} pathforall} def
curve .2 setflat flattenpath lines
curve 30 setflat flattenpath lines
"""))
assert fine > coarse > 0, (fine, coarse)
assert run("3 setflat gsave 10 setflat grestore showpage currentflat") == ["3.0"]

assert list(map(float, run("""
<< /PageSize [80 120] >> setpagedevice
0 0 9 10 rectclip 3 4 moveto
gsave 2 2 scale initclip currentpoint clippath pathbbox
grestore clippath pathbbox
"""))) == [1.5, 2, 0, 0, 40, 60, 0, 0, 9, 10]
assert list(map(float, run("nulldevice 4 5 6 7 rectclip initclip clippath pathbbox"))) == [0] * 4

# setbbox records a device-space rectangle independently of the current
# point, and successive declarations union their device bounds.
assert list(map(float, run("1 2 3 4 setbbox pathbbox"))) == [1, 2, 3, 4]
fails_with("1 2 3 4 setbbox currentpoint", "nocurrentpoint")
assert list(map(float, run("""
0 0 10 10 setbbox 2 2 moveto
gsave 20 -1 30 1 setbbox 15 0 lineto pathbbox grestore pathbbox
"""))) == [0, -1, 30, 10, 0, 0, 10, 10]
assert list(map(float, run("""
[1 1 -1 1 0 0] setmatrix 0 0 10 10 setbbox
-4 5 moveto matrix setmatrix 10 20 lineto pathbbox
"""))) == [-10, 0, 10, 20]
fails_with("0 0 10 10 setbbox 2 2 scale 6 2 moveto", "rangecheck")
fails_with("0 0 10 10 setbbox 1 1 moveto 10 0 rlineto", "rangecheck")
fails_with("0 0 10 10 setbbox 1 1 moveto 10 0 2 2 3 3 rcurveto", "rangecheck")
fails_with("0 0 10 10 setbbox 1 1 moveto 2 2 11 2 3 3 curveto", "rangecheck")
fails_with("-10 0 10 10 setbbox 45 rotate 0 0 10 0 90 arc", "rangecheck")
fails_with("-10 0 10 10 setbbox 45 rotate 0 0 10 90 0 arcn", "rangecheck")
fails_with("0 0 5 5 setbbox 0 0 moveto 10 0 10 10 1 arct", "rangecheck")
fails_with("0 0 5 5 setbbox 0 0 moveto 10 0 10 10 1 arcto", "rangecheck")
assert list(map(float, run("0 0 10 10 setbbox 0 0 10 0 90 arc currentpoint"))) == [0, 10]
assert run("-10 0 10 10 setbbox 0 0 10 45 135 arc") == []
assert list(map(float, run("""
0 0 10 10 setbbox 1 1 moveto 2 2 3 3 4 4 curveto closepath
flattenpath clip pathbbox fill 20 30 moveto pathbbox
"""))) == [0, 0, 10, 10, 20, 30, 20, 30]
assert list(map(float, run("""
0 0 10 10 setbbox 1 1 moveto 2 1 lineto 10 setlinewidth
strokepath 20 30 moveto currentpoint
"""))) == [20, 30]
for clear in ("newpath", "rectclip", "clippath", "showpage"):
    operands = "0 0 2 2 " if clear == "rectclip" else ""
    assert list(map(float, run(
        f"0 0 10 10 setbbox {operands}{clear} 20 30 moveto currentpoint"))) == [20, 30]

# Ordinary and encoded user paths use their own box, independent of the
# ambient current path. A sheared CTM may admit points outside the user box.
assert list(map(float, run("""
0 0 1 1 setbbox [1 1 -1 1 0 0] setmatrix
{0 0 10 10 setbbox -4 5 moveto 1 1 lineto} ufill
[[0 0 10 10 -4 5 1 1] <000103>] ueofill matrix setmatrix pathbbox
"""))) == [0, 0, 1, 1]
fails_with("{0 0 10 10 setbbox 1 1 moveto 2 2 15 2 3 3 curveto} ufill", "rangecheck")
fails_with("[[0 0 10 10 0 0 11 11] <000103>] ueofill", "rangecheck")
fails_with("{0 0 10 10 setbbox 0 0 moveto 20 20 lineto} ustroke", "rangecheck")
fails_with("{0 0 10 10 setbbox 0 0 moveto 20 20 lineto} ustrokepath", "rangecheck")
fails_with("{0 0 10 10 setbbox 0 0 20 20 setbbox} ufill", "typecheck")

font = (
    "/Box << /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 12 4] "
    "/Encoding [/A] /BuildChar {pop pop 3 0 setcharwidth "
    "newpath 0 0 moveto 12 0 lineto 0 4 lineto closepath fill} >> definefont setfont "
)
# A paint-only glyph can extend past the box; an appended outline cannot.
assert list(map(float, run(font + "0 0 10 10 setbbox 0 0 moveto (A) show currentpoint"))) == [3, 0]
assert list(map(float, run(
    font + "0 0 12 10 setbbox 0 0 moveto (A) false charpath currentpoint"))) == [3, 0]
fails_with(font + "0 0 10 10 setbbox 0 0 moveto (A) false charpath", "rangecheck")
assert list(map(float, run(font + """
0 0 10 10 setbbox 0 0 moveto {(A) false charpath} stopped clear
0 {pop pop} {pop pop 1 add} {} {} pathforall currentpoint
"""))) == [0, 0, 0]
fails_with(font + "0 0 1 10 setbbox 0 0 moveto (A) show", "rangecheck")
assert list(map(float, run(
    font + "0 0 1 10 setbbox 0 0 moveto (A) stringwidth currentpoint"))) == [3, 0, 0, 0]
stroke_font = font.replace("0 0 moveto 12 0 lineto 0 4 lineto closepath fill",
                           "1 1 moveto 9 1 lineto 4 setlinewidth stroke")
assert list(map(float, run(
    stroke_font + "0 0 10 10 setbbox 0 0 moveto (A) false charpath currentpoint"))) == [3, 0]
fails_with(stroke_font + "0 0 10 10 setbbox 0 0 moveto (A) true charpath", "rangecheck")
print("path operators driver passed")
