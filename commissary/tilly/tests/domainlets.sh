#!/bin/sh
# Test build-generated domainlets and the runtime domainlet search path.
set -eu
tilly=${1:-build/tilly}
root=${2:-.}
cd "$root"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

program() {
    name=$1
    body=$2
    {
        printf 'G:Declare(Program, type: CLI, specs: YAML)\n'
        printf '{\n  $schema: "CLISpecs.schema.json@v1"\n  name: "%s"\n};\n' "$name"
        printf '%s\n' "$body"
    } > "$tmp/$name.tly"
}

# 1. Build-generated domainlets are embedded and importable with an implicit
#    alias derived from the module path.
program Geo 'G:Import(){domainlets.geometry};
geometry:RectArea(width: 3, height: 4);'
"$tilly" check "$tmp/Geo.tly" > /dev/null
"$tilly" run "$tmp/Geo.tly" > "$tmp/got"
printf '12\n' > "$tmp/want"
cmp "$tmp/want" "$tmp/got"

# 2. Explicit aliases, constants and multiple forms.
program More 'G:Import(Geo){domainlets.geometry};
Geo:CircleArea(radius: 2);
Geo:Distance(x1: 0, y1: 0, x2: 3, y2: 4);'
"$tilly" run "$tmp/More.tly" > "$tmp/got"
python3 - "$tmp/got" <<'PY'
import sys
lines = [float(x) for x in open(sys.argv[1]).read().split()]
assert len(lines) == 2, lines
assert abs(lines[0] - 12.566370614359172) < 1e-9, lines[0]
assert abs(lines[1] - 5.0) < 1e-12, lines[1]
PY

# 3. Raw payload forms and string-argument forms.
program Text 'G:Import(){domainlets.text};
text:Upper{hello};
text:Repeat(count: 3){ab};
text:Join(left: "a", right: "b", separator: "-");'
"$tilly" run "$tmp/Text.tly" > "$tmp/got"
printf 'HELLO\nababab\na-b\n' > "$tmp/want"
cmp "$tmp/want" "$tmp/got"

# 4. Domainlet expressions resolve procedure bindings from the frame.
program Bind 'G:Import(Geo){domainlets.geometry};
G:Import(Proc){std.imperative.proc};
Proc:Define(name: area) {
  Proc:Param(name: w, type: Number);
  Proc:Returns(type: Number);
  Proc:Return{Geo:RectArea(width: w, height: 2)};
};'
"$tilly" run "$tmp/Bind.tly" area 5 > "$tmp/got"
printf '10\n' > "$tmp/want"
cmp "$tmp/want" "$tmp/got"

# 5. A domainlet found through TILLY_DOMAINLET_PATH from a directory list.
mkdir -p "$tmp/one" "$tmp/two"
cat > "$tmp/two/external.lua" <<'LUA'
return {
  forms = { Echo = true, Twice = true },
  options = { Echo = { value = "expression" }, Twice = { value = "expression" } },
  lower = function(f)
    if f.op == "Echo" then
      return function(env)
        local value = f.a.value
        if type(value) == "string" and env[value] ~= nil then value = env[value] end
        return value
      end
    end
    if f.op == "Twice" then
      return function(env)
        local value = f.a.value
        if type(value) == "string" and env[value] ~= nil then value = env[value] end
        return value * 2
      end
    end
    error("unknown external form")
  end,
}
LUA
program External 'G:Import(){domainlets.external};
external:Echo(value: "hello");
external:Twice(value: 21);'
TILLY_DOMAINLET_PATH="$tmp/one,$tmp/two" "$tilly" run "$tmp/External.tly" > "$tmp/got"
printf 'hello\n42\n' > "$tmp/want"
cmp "$tmp/want" "$tmp/got"

# 6. Missing domainlets fail closed and point at TILLY_DOMAINLET_PATH.
program Missing 'G:Import(){domainlets.absent};'
if env -u TILLY_DOMAINLET_PATH "$tilly" run "$tmp/Missing.tly" > "$tmp/out" 2> "$tmp/err"; then
    echo "expected a missing domainlet to fail" >&2
    exit 1
fi
grep -q "TILLY_DOMAINLET_PATH" "$tmp/err"

# 7. The generator is idempotent, discovers new specs, and removes stale ones.
src="$tmp/specs"
out="$tmp/generated"
mkdir -p "$src" "$out"
cat > "$src/alpha.domain" <<'JSON'
{"schema":1,"name":"alpha","forms":{"Answer":{"args":{},"result":"42"}}}
JSON
perl scripts/gen_domainlets.pl --source "$src" --output "$out" --quiet
test -f "$out/alpha.lua"
test -f "$out/index.json"
grep -q 'forms = {' "$out/alpha.lua"
cp "$out/index.json" "$tmp/index.first"
perl scripts/gen_domainlets.pl --source "$src" --output "$out" --quiet
cmp "$tmp/index.first" "$out/index.json"

cat > "$src/beta.domain" <<'JSON'
{"schema":1,"name":"beta","forms":{"Echo":{"raw":true,"result":"payload"}}}
JSON
perl scripts/gen_domainlets.pl --source "$src" --output "$out" --quiet
test -f "$out/beta.lua"
python3 - "$out/index.json" <<'PY'
import json, sys
data = json.load(open(sys.argv[1]))
assert [d["name"] for d in data["domainlets"]] == ["alpha", "beta"]
PY

rm -f "$src/alpha.domain"
perl scripts/gen_domainlets.pl --source "$src" --output "$out" --quiet
test ! -e "$out/alpha.lua"
python3 - "$out/index.json" <<'PY'
import json, sys
data = json.load(open(sys.argv[1]))
assert [d["name"] for d in data["domainlets"]] == ["beta"]
PY

# 8. Invalid specs are rejected, not half-written.
cat > "$src/broken.domain" <<'JSON'
{"schema":1,"name":"Not/Valid","forms":{}}
JSON
if perl scripts/gen_domainlets.pl --source "$src" --output "$out" --quiet 2> "$tmp/gerr"; then
    echo "expected an invalid domainlet spec to fail" >&2
    exit 1
fi
grep -q "invalid name" "$tmp/gerr"

# An in-place build retires generated native modules and their adapters.
rm "$src/broken.domain"
mkdir "$out/specs"
adapter=legacy-0123456789abcdef0123456789abcdef.so
printf '%s\n' '-- Generated by sscripts/kernel_domainlet.py 1.0 from legacy.h' > "$out/legacy.lua"
touch "$out/specs/legacy.domain" "$out/$adapter"
cat > "$out/index.json" <<JSON
{"domainlets":[{"name":"legacy","kind":"kernel","adapter":"domainlets/$adapter"}]}
JSON
perl scripts/gen_domainlets.pl --source "$src" --output "$out" --quiet
test ! -e "$out/legacy.lua"
test ! -e "$out/specs/legacy.domain"
test ! -e "$out/$adapter"
test -f "$out/beta.lua"

echo "domainlet tests passed"
