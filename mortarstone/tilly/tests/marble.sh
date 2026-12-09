#!/bin/sh
set -eu
case $1 in /*) tilly=$1 ;; *) tilly=$PWD/$1 ;; esac
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/app"
cd "$tmp/app"

reject() {
    need=$1; shift
    if "$@" >"$tmp/out" 2>"$tmp/err"; then
        echo "Marble command unexpectedly succeeded: $*" >&2
        exit 1
    fi
    grep -F "$need" "$tmp/err" >/dev/null || { cat "$tmp/err" >&2; exit 1; }
}

"$tilly" marble init demo
reject 'a Marble manifest already exists' "$tilly" marble init demo
"$tilly" marble check
test ! -e Marble.lock
reject 'a regular Marble.lock is required' "$tilly" marble run
"$tilly" marble install
"$tilly" marble run >"$tmp/out"
grep -xF 42 "$tmp/out"

mkdir -p deps/math deps/core
cat >>Marble.toml <<'TOML'

authors = ["First Author", "Second Author"]
[dependencies.math]
path = "deps/math"
version = "1.2.0"
TOML
cat >deps/math/Marble.yaml <<'YAML'
$schema: Marble.schema.json@v1
name: math
version: "1.2.0"
modules:
  pkg.math: Maths.lua
dependencies:
  core:
    path: ../core
    version: "2.0.0"
YAML
cat >deps/core/Marble.json <<'JSON'
{
  "$schema": "Marble.schema.json@v1",
  "name": "core",
  "version": "2.0.0",
  "modules": {"pkg.core": "Core.lua"}
}
JSON
cat >deps/math/Maths.lua <<'LUA'
return {
  forms = { Number = true },
  lower = function(f)
    return function() return 20 end
  end
}
LUA
cat >deps/core/Core.lua <<'LUA'
return {
  forms = { Number = true },
  lower = function(f)
    return function() return 22 end
  end
}
LUA
cat >Main.tly <<'TILLY'
G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "Marble integration test"
};
G:Import(Math){pkg.math};
G:Import(Core){pkg.core};
Math:Number{};
Core:Number{};
TILLY
reject 'Marble.lock is stale' "$tilly" marble install --locked
"$tilly" marble check >"$tmp/out"
grep -xF 'OK (3 packages)' "$tmp/out"
"$tilly" marble install
cp Marble.lock "$tmp/locked"
"$tilly" marble install --locked
"$tilly" marble install
cmp Marble.lock "$tmp/locked"
"$tilly" marble run >"$tmp/out"
printf '%s\n' 20 22 >"$tmp/want"
cmp "$tmp/out" "$tmp/want"

# Switching serialization formats without changing the normalized manifest
# does not invalidate the lock.
mv deps/core/Marble.json "$tmp/core.json"
cat >deps/core/Marble.yml <<'YAML'
name: core
version: "2.0.0"
$schema: Marble.schema.json@v1
modules:
  pkg.core: Core.lua
YAML
"$tilly" marble install --locked
cp "$tmp/core.json" deps/core/Marble.json
reject 'multiple Marble manifests' "$tilly" marble check
rm deps/core/Marble.yml

cp deps/core/Core.lua "$tmp/core.lua"
printf '\n-- changed after locking\n' >>deps/core/Core.lua
reject 'Marble.lock is stale' "$tilly" marble run
mv "$tmp/core.lua" deps/core/Core.lua
cp Main.tly "$tmp/entrypoint.tly"
printf '\n-- changed after locking\n' >>Main.tly
reject 'Marble.lock is stale' "$tilly" marble run
mv "$tmp/entrypoint.tly" Main.tly
cp deps/math/Marble.yaml "$tmp/math.yaml"
sed 's/version: "2.0.0"/version: "2.0.1"/' "$tmp/math.yaml" >deps/math/Marble.yaml
reject 'expected version 2.0.1, got 2.0.0' "$tilly" marble check
cp "$tmp/math.yaml" deps/math/Marble.yaml
sed 's/pkg.math/pkg.core/' "$tmp/math.yaml" >deps/math/Marble.yaml
reject 'duplicate Tilly module: pkg.core' "$tilly" marble check
cp "$tmp/math.yaml" deps/math/Marble.yaml

cat >deps/core/Marble.json <<'JSON'
{
  "$schema": "Marble.schema.json@v1",
  "name": "core",
  "version": "2.0.0",
  "dependencies": {"demo": {"path": "../..", "version": "0.1.0"}}
}
JSON
reject 'dependency cycle through demo' "$tilly" marble check
printf '%s\n' '{"$schema":"Marble.schema.json@v1","name":"core","name":"core","version":"2.0.0"}' >deps/core/Marble.json
reject 'duplicate JSON key: name' "$tilly" marble check
printf '%s\n' '{"$schema":"Marble.schema.json@v2","name":"core","version":"2.0.0"}' >deps/core/Marble.json
reject 'Marble manifest' "$tilly" marble check
printf '%s\n' '{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","unexpected":true}' >deps/core/Marble.json
reject 'Marble manifest' "$tilly" marble check
rm deps/core/Marble.json
cat >deps/core/Marble.toml <<'TOML'
"$schema" = "Marble.schema.json@v1"
name = "core\u0000hidden"
version = "2.0.0"
TOML
reject 'TOML Unicode NUL is not allowed' "$tilly" marble check
awk 'BEGIN { printf "a = "; for (i=0; i<70; i++) printf "["; printf "0"; for (i=0; i<70; i++) printf "]"; print "" }' >deps/core/Marble.toml
reject 'TOML nesting limit exceeded' "$tilly" marble check
rm deps/core/Marble.toml
cp "$tmp/core.json" deps/core/Marble.json

mv deps/core/Core.lua "$tmp/escape.lua"
ln -s "$tmp/escape.lua" deps/core/Core.lua
reject 'package file escapes its directory' "$tilly" marble check
rm deps/core/Core.lua
mv "$tmp/escape.lua" deps/core/Core.lua
rm Marble.lock
printf '%s\n' untouched >"$tmp/outside"
ln -s "$tmp/outside" Marble.lock
reject 'refusing to overwrite' "$tilly" marble install
grep -xF untouched "$tmp/outside"
rm Marble.lock

# Installation describes and hashes a module but never evaluates it.
printf '%s\n' 'error("module executed")' >deps/core/Core.lua
"$tilly" marble install
"$tilly" marble check
reject 'module executed' "$tilly" marble run

# Adversarial parser, schema-policy and lock-determinism regressions. These
# run in a fresh project so they cannot disturb the graph checked above.
(
    cd "$tmp"
    rm -rf adversarial cases
    mkdir adversarial cases
    cd adversarial
    "$tilly" marble init demo >/dev/null

    case_reject() {
        ext=$1; need=$2; src=$3
        rm -f Marble.toml Marble.yaml Marble.yml Marble.json
        cp "$src" "Marble.$ext"
        reject "$need" "$tilly" marble check
    }
    case_accept() {
        ext=$1; src=$2
        rm -f Marble.toml Marble.yaml Marble.yml Marble.json
        cp "$src" "Marble.$ext"
        "$tilly" marble check >/dev/null
    }

    cat >"$tmp/cases/toml-dup-quote" <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
'name' = "evil"
version = "2.0.0"
EOF
    cat >"$tmp/cases/toml-dup-escape" <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
"n\u0061me" = "evil"
version = "2.0.0"
EOF
    cat >"$tmp/cases/json-dup-escape" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","n\u0061me":"evil","version":"2.0.0"}
EOF
    cat >"$tmp/cases/json-dup-schema-escape" <<'EOF'
{"$schema":"Marble.schema.json@v1","\u0024schema":"Marble.schema.json@v2","name":"core","version":"2.0.0"}
EOF
    cat >"$tmp/cases/yaml-duplicate" <<'EOF'
$schema: Marble.schema.json@v1
name: core
name: evil
version: "2.0.0"
EOF
    cat >"$tmp/cases/yaml-alias" <<'EOF'
$schema: Marble.schema.json@v1
name: &x core
version: *x
EOF
    cat >"$tmp/cases/yaml-merge" <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: "2.0.0"
<<: {description: hi}
EOF
    cat >"$tmp/cases/yaml-tag" <<'EOF'
$schema: Marble.schema.json@v1
name: !!str core
version: "2.0.0"
EOF
    cat >"$tmp/cases/yaml-custom-tag" <<'EOF'
$schema: Marble.schema.json@v1
name: !custom core
version: "2.0.0"
EOF
    cat >"$tmp/cases/yaml-directive" <<'EOF'
%YAML 1.2
---
$schema: Marble.schema.json@v1
name: core
version: "2.0.0"
EOF
    cat >"$tmp/cases/yaml-two-docs" <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: "2.0.0"
---
$schema: Marble.schema.json@v1
name: evil
version: "2.0.0"
EOF
    printf '{"$schema":"Marble.schema.json@v1","name":"\377core","version":"2.0.0"}\n' >"$tmp/cases/json-invalid-utf8"
    printf '$schema: Marble.schema.json@v1\nname: \377core\nversion: 2.0.0\n' >"$tmp/cases/yaml-invalid-utf8"
    printf '\377\376{\000}\000\n' >"$tmp/cases/json-utf16"
    printf '"$schema" = "Marble.schema.json@v1"\nname = "core"\nversion = "2.0.0"\ndescription = "\377bad"\n' >"$tmp/cases/toml-invalid-utf8"
    cat >"$tmp/cases/toml-control" <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
version = "2.0.0"
description = "a\u0001b"
EOF
    cat >"$tmp/cases/toml-nul" <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
version = "2.0.0"
description = "a\u0000b"
EOF
    cat >"$tmp/cases/json-missing-schema" <<'EOF'
{"name":"core","version":"2.0.0"}
EOF
    cat >"$tmp/cases/json-wrong-schema" <<'EOF'
{"$schema":"Marble.schema.json@v2","name":"core","version":"2.0.0"}
EOF
    cat >"$tmp/cases/json-wrong-schema-type" <<'EOF'
{"$schema":123,"name":"core","version":"2.0.0"}
EOF
    cat >"$tmp/cases/json-odd-key" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","__proto__":{}}
EOF
    cat >"$tmp/cases/json-numeric-key" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","123":true}
EOF
    cat >"$tmp/cases/json-nan" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","extra":NaN}
EOF
    cat >"$tmp/cases/json-duplicate-authors" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","authors":["A","A"]}
EOF
    cat >"$tmp/cases/json-reserved-module" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","modules":{"std.evil":"A.lua"}}
EOF
    cat >"$tmp/cases/json-absolute-entrypoint" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","entrypoint":"/abs/Main.tly"}
EOF
    cat >"$tmp/cases/json-colon-entrypoint" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":"2.0.0","entrypoint":"a:b"}
EOF
    cat >"$tmp/cases/json-numeric-version" <<'EOF'
{"$schema":"Marble.schema.json@v1","name":"core","version":1}
EOF
    cat >"$tmp/cases/yaml-numeric-version" <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: 1.2
EOF
    cat >"$tmp/cases/toml-float-version" <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
version = 1.2
EOF
    cat >"$tmp/cases/toml-int-version" <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
version = 1
EOF
    cat >"$tmp/cases/yaml-upper-hex" <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: 0X10
EOF
    cat >"$tmp/cases/yaml-binary" <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: 0b10
EOF
    cat >"$tmp/cases/yaml-plain-version" <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: 1.2.0
EOF

    case_reject toml 'key exists' "$tmp/cases/toml-dup-quote"
    case_reject toml 'key exists' "$tmp/cases/toml-dup-escape"
    case_reject json 'duplicate JSON key: name' "$tmp/cases/json-dup-escape"
    case_reject json 'duplicate JSON key: $schema' "$tmp/cases/json-dup-schema-escape"
    case_reject yaml 'duplicate key: name' "$tmp/cases/yaml-duplicate"
    case_reject yaml 'anchors are unsupported' "$tmp/cases/yaml-alias"
    case_reject yaml 'merge keys are unsupported' "$tmp/cases/yaml-merge"
    case_reject yaml 'explicit tags are unsupported' "$tmp/cases/yaml-tag"
    case_reject yaml 'explicit tags are unsupported' "$tmp/cases/yaml-custom-tag"
    case_reject yaml 'directives are unsupported' "$tmp/cases/yaml-directive"
    case_reject yaml 'single document' "$tmp/cases/yaml-two-docs"
    case_reject json 'ill-formed UTF-8' "$tmp/cases/json-invalid-utf8"
    case_reject yaml 'invalid leading UTF-8 octet' "$tmp/cases/yaml-invalid-utf8"
    case_reject json 'NUL in' "$tmp/cases/json-utf16"
    case_reject toml 'invalid UTF-8 at <root>' "$tmp/cases/toml-invalid-utf8"
    case_reject toml 'control character at <root>' "$tmp/cases/toml-control"
    case_reject toml 'TOML Unicode NUL is not allowed' "$tmp/cases/toml-nul"
    case_reject json 'requires $schema' "$tmp/cases/json-missing-schema"
    case_reject json 'requires $schema Marble.schema.json@v1' "$tmp/cases/json-wrong-schema"
    case_reject json 'requires $schema Marble.schema.json@v1' "$tmp/cases/json-wrong-schema-type"
    case_reject json 'Marble manifest' "$tmp/cases/json-odd-key"
    case_reject json 'Marble manifest' "$tmp/cases/json-numeric-key"
    case_reject json 'invalid literal' "$tmp/cases/json-nan"
    case_reject json 'violate uniqueness constraint' "$tmp/cases/json-duplicate-authors"
    case_reject json 'Marble manifest' "$tmp/cases/json-reserved-module"
    case_reject json "Failed to match regex specified by 'pattern' constraint." "$tmp/cases/json-absolute-entrypoint"
    case_reject json "Failed to match regex specified by 'pattern' constraint." "$tmp/cases/json-colon-entrypoint"
    case_reject json 'Value type not permitted' "$tmp/cases/json-numeric-version"
    case_reject yaml 'Value type not permitted' "$tmp/cases/yaml-numeric-version"
    case_reject toml 'supports strings, booleans, integers' "$tmp/cases/toml-float-version"
    case_reject toml 'Value type not permitted' "$tmp/cases/toml-int-version"
    case_reject yaml 'finite decimal numbers' "$tmp/cases/yaml-upper-hex"
    case_reject yaml 'finite decimal numbers' "$tmp/cases/yaml-binary"
    case_accept yaml "$tmp/cases/yaml-plain-version"

    rm -f Marble.toml Marble.yaml Marble.yml Marble.json Marble.lock
    cat >Marble.toml <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
version = "2.0.0"
description = "A"
entrypoint = "Main.tly"
EOF
    "$tilly" marble install >/dev/null
    cp Marble.lock "$tmp/lock_base"
    cat >Marble.toml <<'EOF'
description = "\u0041"
entrypoint = "Main.tly"
version = "2.0.0"
name = "core"
"$schema" = "Marble.schema.json@v1"
EOF
    "$tilly" marble install >/dev/null
    cmp Marble.lock "$tmp/lock_base"
    rm Marble.toml
    cat >Marble.json <<'EOF'
{"entrypoint":"Main.tly","description":"\u0041","version":"2.0.0","name":"core","$schema":"Marble.schema.json@v1"}
EOF
    "$tilly" marble install >/dev/null
    cmp Marble.lock "$tmp/lock_base"
    rm Marble.json
    cat >Marble.yaml <<'EOF'
$schema: Marble.schema.json@v1
name: core
version: "2.0.0"
description: "\u0041"
entrypoint: "Main.tly"
EOF
    "$tilly" marble install >/dev/null
    cmp Marble.lock "$tmp/lock_base"
    rm Marble.yaml
    cat >Marble.toml <<'EOF'
"$schema" = "Marble.schema.json@v1"
name = "core"
version = "2.0.0"
description = "B"
entrypoint = "Main.tly"
EOF
    reject 'Marble.lock is stale' "$tilly" marble install --locked
)

# Separate environments must keep their own verified bytes, without falling
# back to the working tree after an edit or a damaged installation.
(
    unset MARBLE_VENV
    mkdir "$tmp/venv-app" "$tmp/venv-dep"
    cd "$tmp/venv-app"
    "$tilly" marble init snapshots >/dev/null
    cat >>Marble.toml <<'TOML'
[dependencies.numbers]
path = "../venv-dep"
version = "1.0.0"
TOML
    cat >../venv-dep/Marble.toml <<'TOML'
"$schema" = "Marble.schema.json@v1"
name = "numbers"
version = "1.0.0"
[modules]
"pkg.number" = "Number.lua"
TOML
    cat >Main.tly <<'TILLY'
G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "Marble venv test"
};
G:Import(N){pkg.number};
N:Number{};
TILLY
    number() {
        printf 'return {forms = {Number = true}, lower = function() return function() return %s end end}\n' "$1" >../venv-dep/Number.lua
    }
    number 20
    second="second's env"
    "$tilly" marble venv
    "$tilly" marble venv "$second"
    reject 'venv path already exists' "$tilly" marble venv
    reject 'venv snapshot is required' "$tilly" marble run --venv .venv
    reject 'a regular Marble.lock is required' "$tilly" marble install --venv .venv
    "$tilly" marble install
    cp Marble.lock "$tmp/venv.lock"
    "$tilly" marble install --venv .venv
    cmp Marble.lock "$tmp/venv.lock"
    "$tilly" marble install --locked --venv .venv

    number 22
    reject 'Marble.lock is stale' "$tilly" marble install --venv .venv
    "$tilly" marble install
    reject 'Marble venv snapshot is stale' "$tilly" marble install --locked --venv .venv
    . "./$second/bin/activate"
    test "$MARBLE_VENV" = "$PWD/$second"
    "$tilly" marble install
    "$tilly" marble run >"$tmp/out"
    grep -xF 22 "$tmp/out"
    "$tilly" marble run --venv .venv >"$tmp/out"
    grep -xF 20 "$tmp/out"
    deactivate
    test -z "${MARBLE_VENV+x}"

    ln -s .venv linked
    reject 'not a Marble venv directory' "$tilly" marble run --venv linked/
    (
        cd "$tmp"
        reject 'belongs to another project' "$tilly" marble run --venv venv-app/.venv
    )

    mv ../venv-dep ../missing-dep
    rm Marble.lock Main.tly
    "$tilly" marble run --venv .venv -- >"$tmp/out"
    grep -xF 20 "$tmp/out"
    "$tilly" marble run --venv "$second" >"$tmp/out"
    grep -xF 22 "$tmp/out"
    # Change one byte of the entrypoint payload without updating its hash.
    sed 's/"entrypoint":"47/"entrypoint":"48/' .venv/snapshot.json >"$tmp/tampered"
    cmp -s .venv/snapshot.json "$tmp/tampered" && exit 1
    mv "$tmp/tampered" .venv/snapshot.json
    reject 'source hash mismatch' "$tilly" marble run --venv .venv
)
