"""Black-box translation tests. No external preprocessor is used by Shiba30."""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

EXE = Path(sys.argv[1]).resolve()
BASE = Path(__file__).resolve().parents[1]


def run(src, *args, fail=False, cwd=None):
    p = subprocess.run([EXE, *args], input=src.encode(), capture_output=True, timeout=15, cwd=cwd)
    assert p.returncode == int(fail), (args, src[:200], p.returncode, p.stderr, p.stdout[:300])
    return p.stderr if fail else p.stdout


def pp(src, *args):
    return run(src, "-E", *args).decode().strip()


def document(src, *args):
    return json.loads(run(src, *args))


def preprocessing(tmp):
    # Test the installed executable even when no other programs are in PATH.
    path = os.environ.get("PATH", "")
    os.environ["PATH"] = ""
    try:
        assert pp("#define ID(x) x\nID(7)") == "7"
    finally:
        os.environ["PATH"] = path
    assert pp(r"""
#define A(X) X+X
#define B A
#define CAT(a,b) a##b
#define LOG(x,...) x __VA_OPT__(, __VA_ARGS__)
#define S(x) #x
#define X Y
#define Y X
B(1) CAT(12,3) CAT(,a) CAT(a,) LOG(2) LOG(2, 4,5) S( a   + "b" ) X
""") == r'1 + 1 123 a a 2 2 , 4 , 5 "a + \"b\"" X'
    assert pp("#define F(x) x\nF(F(1))\nF(\n  42\n)") == "1\n42"
    assert pp("#define X 3\\\n4\nX/**/X // skip") == "34 34"
    assert pp("%:define CAT(a,b) a %:%: b\nCAT(he,llo)") == "hello"
    assert pp("""
#if defined(FLAG) && FLAG == 2 && !defined NONE && __has_c_attribute(nodiscard)
#if (0b11 << 1) == 6 && (1 ? 'A' == 65 : 1/0) && (0 && 1/0 || true)
ok
#endif
#else
#error bad
#endif
#undef FLAG
#ifdef FLAG
x
#elifndef FLAG
y
#elifdef OTHER
z
#endif
""", "-DFLAG=2") == "ok\ny"
    assert pp('#line 203 "mapped.c"\n__FILE__ __LINE__') == '"mapped.c" 203'
    assert pp("#define ID(x) x\n#define ID(x) x\nID(ok)") == "ok"
    assert pp("#define SELF() SELF\n#define CAT(a,b) a##b\n"
              "#define APPLY(a) CAT(a,)()\nAPPLY(SELF())") == "SELF ( )"
    assert pp("#define Z bar\n#define T(a, ...) a##__VA_OPT__(__VA_ARGS__)\nT(Y, Z)") == "Ybar"
    assert pp("#if (1 ? -1 : (1u / 0)) > 0 && (1 || (1 << -1))\nok\n#endif") == "ok"
    assert pp("#if defined(__has_feature) && !__has_feature(modules) && "
              "!__building_module(_Builtin_stddef)\nok\n#endif") == "ok"
    run("#define A 1\n#define A 2", "-E", fail=True)
    run("#define X 3\nconst char *s = \\\";", "-E", fail=True)
    assert pp("#if 0\n#import \"x\"\n#begin(Lua)\nerror('bad')\n#end(Lua)\n#endif") == ""
    assert b"disabled" in run('#import "absent"', "-E", fail=True)
    (tmp / "local.h").write_text("#pragma once\n#define N 42\nint a;")
    (tmp / "imp.h").write_text("int imported;")
    (tmp / "payload").write_bytes(b"\x00\x7f\xff")
    (tmp / "empty").write_bytes(b"")
    src = tmp / "main.c"
    src.write_text("""
#define HEADER "local.h"
#if __has_include(HEADER) && __has_embed("payload") == __STDC_EMBED_FOUND__
#include HEADER
#include "local.h"
int bytes[] = {
#embed "payload" limit(2) prefix(N,) suffix(, 99)
};
#if __has_embed("empty") == __STDC_EMBED_EMPTY__
int b[] = {
#embed "empty" if_empty(7)
};
#endif
#endif
""")
    text = pp("", src)
    assert text.count("int a") == 1 and "42 , 0,127 , 99" in text and "\n7\n" in text, text
    document("", src)
    assert pp("#import <imp.h>\n#import <imp.h>", "--allow-import", "-I", tmp) == "int imported ;"
    assert pp("#if __has_include(<stdio.h>)\nno\n#endif", "-nostdinc") == ""
    doc = document('#pragma pack(push,1)\n_Pragma("alpha beta")\nint x;')
    assert [p["name"] for p in doc["pragmas"]] == ["pack", "alpha"]
    for s in ("#if 1 / 0\n#endif", "#if 1 << -1\n#endif", "#endif", "#if 0", "#error stop",
              "#define M(x) x\nM(1,2)", "#pragma shiba error bad", "/*", "#begin(Lua)\n#end(Tcl)",
              "#define P(x) x##+\nP(.)", "#embed \"missing\"", "#define A(x,x) x"):
        run(s, "-E", fail=True)


def parsing(tmp):
    assert b"virtual.c:61:" in run('#line 61 "virtual.c"\nint x=;', fail=True)
    document(r"int quote = '\'';")
    run("int empty = '';", fail=True)
    raw = (BASE / "tests/c23.c").read_text()
    d = document(raw)
    kinds = {n["kind"] for n in d["nodes"]}
    assert {"function", "generic", "enum", "compound-literal", "attribute", "typedef",
            "struct", "initializer", "for", "switch", "label", "conditional"} <= kinds
    for s in ("int x=;", "int f(){if(1) }", "int f(void) {", "void x[;", "struct {int a;}",
              "int x=0x1.0;", "static_assert(,);", "int n=09;", "int x=1foo;", "#unknown",
              "_Atomic(1) x;", "int x = (static int) 3;", "enum E : unsigned e;",
              "int (*handler)(void) {}"):
        run(s, fail=True)
    document("typedef int T; T (*fn[3])(T, ...); int f(int n, int a[static n]) {return a[0];}")
    document("typedef int T; int (*f(int x))(int T) { T y = 0; return 0; }")
    document("typeof(1, 2) x; [[if::switch]] int attr; "
             "enum E : unsigned { A }; struct S { enum E : 1; int x; };")
    document("int main(void)<% int a<:1:> = {}; return a<:0:>; %>")
    document("int α = 0x1.fp-2; unsigned _BitInt(9) x=0b1'0000uwb;")
    document(r"int \u{3B1}; int \u03B2;")
    assert pp(r"#define \u{3B1} 42" "\n" r"\u{3B1}") == "42"
    run(r"int \u{};", fail=True)
    document("#include <stddef.h>\n#include <stdio.h>\n#include <stdint.h>\nint main(void){puts(\"ok\");}")
    src = " /* preserved */\nint value = 42; // tail\n"
    cst = document(src, "--no-preprocess", "--target", "cst")
    assert "".join(n["text"] for n in cst["nodes"] if not n["children"]) == src
    assert run(src, "-E", "--no-preprocess") == src.encode()
    assert pp("#define A 42\nA", "--no-preprocess") == "#define A 42\nA"
    run("#define A 42\nint x=A;", "--no-preprocess", fail=True)
    defer = BASE / "examples/defer.c"
    run("", defer, fail=True)
    ext = document("", "--atx", "statement", "defer", BASE / "examples/defer.ebnf", defer)
    assert any(n["kind"] == "defer" for n in ext["nodes"])
    grammar = tmp / "custom.ebnf"
    grammar.write_text("S = 'constval' '@number';")
    d = document("int v=constval 3;", "--atx", "primary", "custom", grammar)
    assert any(n["kind"] == "custom" for n in d["nodes"])


def contracts(tmp):
    folder = BASE / "examples/contracts"
    rules = []
    for slot, name in (("declaration", "port"), ("statement", "send"), ("primary", "receive")):
        rules.extend(["--atx-keyword", slot, name, name, folder / (name + ".ebnf")])
    hooks = []
    for name in ("require", "scale", "port"):
        hooks.extend(["--lua", "directive", "sh_" + name, BASE / "directives" / (name + ".lua")])
    check = ["--lua-stage", "analyze", folder / "check.lua"]
    for filename in ("messages.c", "generated.c"):
        doc = document("", *rules, *hooks, *check, "--child", "send", "1", "identifier",
                       folder / filename)
        assert {"port", "send", "receive"} <= {n["kind"] for n in doc["nodes"]}
    assert b"unknown port" in run('void f(){send bad, "x";}', *rules, *check, fail=True)
    assert b"duplicate port" in run("port a:1; port a:2;", *rules, *check, fail=True)
    assert b"expected ATX send" in run("void f(){send(1);}", *rules, fail=True)
    assert b"expected kind number" in run("", *rules, "--child", "send", "1", "number",
                                          folder / "messages.c", fail=True)
    assert b"invalid child index" in run("", "--child", "send", "-1", "number", fail=True)
    assert b"missing required macro" in run("#sh_require MISSING\n", *hooks, fail=True)
    assert b"positive decimal" in run("#sh_scale bad -3\n", *hooks, fail=True)
    assert b"positive decimal" in run("#sh_port x 0\n", *hooks, fail=True)
    assert "1024" in pp("#define K 1024\n#sh_scale KiB K\n#undef K\nKiB(2)", *hooks)
    pipeline = tmp / "contracts.mull"
    pipeline.write_text("val registered <- FS:Shiba:Extensions();\n" +
                        (BASE / "src/pipeline.mull").read_text())
    document("", *rules, "--pipeline", pipeline, folder / "messages.c")


def scripts(tmp):
    sample = BASE / "examples/blocks.c"
    t = pp("", sample)
    assert '"specifier"' in t and "next_nodes" in t and "#begin" not in t
    document("", sample)
    assert b"disabled" in run("", "--no-scripts", sample, fail=True)
    tree = document("bool test = true;", "--pipeline", BASE / "examples/normalize.mull")
    assert any(n["kind"] == "number" and n["text"] == "1" for n in tree["nodes"])
    assert pp("#begin(Lua, Sink=STDOU)\n// generate a definition\nprint('#define Y 42')\n#end(Lua)\nY") == "42"
    run("#begin(Lua)\nerror('stop')\n#end(Lua)", fail=True)
    run("#begin(Tcl)\nunknown\n#end(Tcl)", fail=True)
    s = tmp / "hook.tcl"
    s.write_text('puts "int $shiba_argument;"')
    assert pp("#declare foo", "--tcl", "directive", "declare", s) == "int foo ;"
    s.write_text("print(shiba.kind(shiba.count-1))")
    assert run("int x;", "--format", "kind", "--lua", "format", "kind", s) == b"translation-unit\n"
    # Run generated Lua via CCAMR by using its result from an embedded block.
    code = run("int x;", "--target", "lua").decode()
    generated = "#begin(Lua)\nlocal t=(function()\n" + code + "\nend)()\nprint(t.nodes[0].text)\n#end(Lua)"
    assert pp(generated) == "int"
    code = run('const char *s = "$[test]";', "--target", "tcl").decode()
    if shutil.which("tclsh"):
        script = "proc loadtree {} {\n" + code + "\n}\nputs [dict get [loadtree] root]"
        result = subprocess.run(["tclsh"], input=script, text=True, capture_output=True, check=True)
        assert result.stdout.strip().isdigit() and not result.stderr, result
    assert "dict create root" in code
    bad = tmp / "bad.mull"
    bad.write_text("FS:Shiba:Parse();")
    run("int x;", "--pipeline", bad, fail=True)
    assert document("int x;", "--pipeline", BASE / "src/pipeline.mull")["target"] == "ast"


def output(tmp):
    src = 'const char *s = "<&>";'
    for name in ("json", "sexpr", "yaml", "bson"):
        b = run(src, "--format", name)
        for sink in ("file", "mmap"):
            path = tmp / "out"
            assert not run(src, "--format", name, "--sink", sink, "-o", path)
            assert path.read_bytes() == b
        if name == "bson":
            assert struct.unpack_from("<i", b)[0] == len(b) and b[-1] == 0
        if name == "yaml":
            assert json.loads(b.split(b"\n", 1)[1].rsplit(b"...", 1)[0]) == document(src)
        if name == "sexpr":
            assert b.startswith(b"((") and b"translation-unit" in b
    assert run(src, "--sink", "memory") == b""
    path.write_text("original")
    run("int a=;", "-o", path, fail=True)
    assert path.read_text() == "original"
    run("", "-E", "--sink", "mmap", "-o", path)
    assert path.stat().st_size == 0
    run(src, "--sink", "missing", fail=True)
    run(src, "--format", "missing", fail=True)
    tree = ET.fromstring(run(src, "--target", "xml"))
    assert tree.tag == "tree" and tree.findall("node")
    events = document(src, "--target", "xtas")["events"]
    assert events[0]["event"] == "enter" and events[-1]["event"] == "leave"
    assert any(e["value"] == '"<&>"' for e in events)
    graph = document(src, "--target", "graph")
    assert len(graph["edges"]) + 1 == len(graph["instructions"])
    assert graph["instructions"] == document(src, "--target", "linear")["instructions"]
    for target in ("c-ast", "c-cst"):
        out = run(src, "--target", target)
        subprocess.run([sys.argv[2], "-std=c99", "-I", BASE / "include", "-x", "c", "-fsyntax-only", "-"],
                       input=out, check=True)


def lua_pipeline(tmp):
    source = "int x = 7;"
    stage = tmp / "stage.lua"
    stage.write_text("""
        local root = lshiba30.root()
        local node = lshiba30.node(root)
        assert(node.kind == "translation-unit" and #node.children > 0)
        lshiba30.rewrite(root, "lua-unit", node.text)
    """)
    args = ("--lua-stage", "transform", stage)
    tree = document(source, *args)
    assert tree["nodes"][tree["root"]]["kind"] == "lua-unit"
    run(source, *args, "--no-scripts", fail=True)
    run(source, "--lua-stage", "analyze", stage, fail=True)
    grammar = tmp / "ret.ebnf"
    grammar.write_text("R = 'ret' '@number' ';';")
    ret = tmp / "ret.lua"
    ret.write_text("""
        for id = 0, lshiba30.count() - 1 do
            local n = lshiba30.node(id)
            if n.kind == "return_number" then
                lshiba30.replace(id, "return", "", n.children[2])
            end
        end
    """)
    ext = ("--atx-keyword", "statement", "return_number", "ret", grammar)
    run("int f(void) { return 1; }", *ext, "--analyze")
    assert b"unlowered ATX node" in run("int f(void) { ret 42; }", *ext, "--analyze", fail=True)
    desugar = (*ext, "--lua-stage", "desugar", ret, "--analyze")
    tree = document("int f(void) { ret 42; }", *desugar)
    assert any(n["kind"] == "return" for n in tree["nodes"])
    assert b"void function cannot return" in run("void f(void) { ret 42; }", *desugar, fail=True)
    run("int f(void) { ret 42; }", *desugar, "--no-scripts", fail=True)
    lower = tmp / "lower.lua"
    lower.write_text("""
        lshiba30.clear_ir()
        local lhs = lshiba30.emit("load", "x", lshiba30.root())
        local rhs = lshiba30.emit("constant", "7", nil)
        lshiba30.connect(lhs, rhs, "initializer")
    """)
    formatter = tmp / "formatter.lua"
    formatter.write_text("""
        assert(lshiba30.argument == "graph")
        assert(lshiba30.instruction_count() == 2 and lshiba30.edge_count() == 1)
        local edge = lshiba30.edge(0)
        lshiba30.write(lshiba30.instruction(edge.from).op .. ":" .. edge.relation)
    """)
    graph = ("--target", "graph", "--lua-stage", "adapt", lower,
             "--lua", "format", "summary", formatter, "--format", "summary")
    assert run(source, *graph) == b"load:initializer"

    program = tmp / "sink.lua"
    program.write_text('lshiba30.write("frame:")\nlshiba30.write(lshiba30.data)')
    sink = ("--lua", "sink", "frame", program, "--sink", "frame")
    binary = run(source, "--format", "bson")
    assert run(source, "--format", "bson", *sink) == b"frame:" + binary
    path = tmp / "framed-output"
    assert run(source, "--format", "bson", *sink, "-o", path) == b""
    assert path.read_bytes() == b"frame:" + binary
    program.write_text('lshiba30.write("discard")\nerror("sink failed")')
    assert b"sink failed" in run(source, *sink, "-o", path, fail=True)
    assert path.read_bytes() == b"frame:" + binary

    stages = BASE / "stages"
    graph_doc = document("_Bool f(int x) { for (;;) if (((x))) return x; }",
                         "--target", "graph", "--lua-stage", "analyze", stages / "verify.lua",
                         "--lua-stage", "transform", stages / "canonicalize.lua",
                         "--lua-stage", "transform", stages / "elaborate.lua",
                         "--lua-stage", "adapt", stages / "lower.lua")
    ops = {(item["op"], item["text"]) for item in graph_doc["instructions"]}
    assert ("literal.number", "1") in ops
    assert any(edge["relation"] == "test" for edge in graph_doc["edges"])

    dot = BASE / "formats/dot.lua"
    listing = BASE / "formats/listing.lua"
    assert b" -> " in run(source, "--target", "graph", "--lua", "format", "dot", dot,
                           "--format", "dot")
    assert run(source, "--target", "linear", "--lua", "format", "listing", listing,
               "--format", "listing").startswith(b"id\torigin\top\ttext\n")
    for name, expected in (("frame", str(len(binary)).encode() + b"\n" + binary),
                           ("hex", binary.hex().encode() + b"\n")):
        assert run(source, "--format", "bson", "--lua", "sink", name, BASE / f"sinks/{name}.lua",
                   "--sink", name) == expected


def lua_preprocessing(tmp, library):
    directive = BASE / "directives/default.lua"
    pragma = BASE / "pragmas/feature.lua"
    config = ("--lua", "directive", "sh_default", directive, "--lua", "pragma", "sh_feature", pragma)
    assert pp("#sh_default A 5\n#pragma sh_feature B\n#if B\nA\n#endif", *config) == "5"
    assert pp("#define A 7\n#sh_default A 5\nA", *config) == "7"
    assert pp("#if 0\n#sh_default A 5\n#endif\nA", *config) == "A"
    run("#sh_default A 5", "-E", *config, "--no-scripts", fail=True)

    custom = tmp / "pragma.lua"
    custom.write_text("""
        lshiba30pp.define_function("TWICE", "x", "x + x")
        lshiba30pp.define_function("FIRST", "x, ...", "x")
        assert(lshiba30pp.defined("FIRST"))
        assert(lshiba30pp.expand("FIRST(3, 5)") == "3")
        lshiba30pp.write("int n = TWICE(3);")
    """)
    assert pp('#pragma custom', "--lua", "pragma", "custom", custom) == "int n = 3 + 3 ;"
    assert pp('_Pragma("custom")', "--lua", "pragma", "custom", custom) == "int n = 3 + 3 ;"
    assert pp('_Pragma("sh_feature ENABLED") ENABLED', *config) == "1"

    path = json.dumps(str(library))
    custom.write_text(f"""
        local plugin = lshiba30pp.load_library({path})
        local replacement = lshiba30pp.call(plugin, "copy", "42")
        lshiba30pp.define_object("ANSWER", replacement)
    """)
    assert pp("#plugin\nANSWER", "--lua", "directive", "plugin", custom) == "42"
    custom.write_text(f"""
        local plugin = lshiba30.load_library({path})
        lshiba30.write(lshiba30.call(plugin, "copy", "x\\0y"))
    """)
    assert run("int x;", "--lua", "format", "plugin", custom, "--format", "plugin") == b"x\0y"
    custom.write_text(f"""
        local plugin = lshiba30.load_library({path})
        local root = lshiba30.root()
        lshiba30.rewrite(root, lshiba30.call(plugin, "copy", "plugin-unit"), "")
    """)
    tree = document("int x;", "--lua-stage", "transform", custom)
    assert tree["nodes"][tree["root"]]["kind"] == "plugin-unit"


def build_plugin(tmp):
    fixture = tmp / "plugin.c"
    fixture.write_text("""
        #include "shiba30_plugin.h"
        #include <string.h>
        int shiba30_lua_plugin_v1(const char *op, const void *data, size_t size,
                                 sh_write write, void *writer) {
            return !strcmp(op, "copy") && write(writer, data, size);
        }
    """)
    library = tmp / "plugin.so"
    subprocess.run([sys.argv[2], "-shared", "-fPIC", "-I", BASE / "include",
                    fixture, "-o", library], check=True)
    return library


def manifest(tmp, library):
    project = tmp / "manifest project"
    project.mkdir()
    config = project / "Shiba30.yaml"
    (project / "declare.tcl").write_text('puts "int $shiba_argument;"')
    (project / "override.lua").write_text('print("int override;")')
    config.write_text(f"""
        plugins:
          copy: ../{library.name}
        hooks:
          - {{kind: directive, name: declare, language: tcl, file: declare.tcl}}
          - kind: directive
            name: native
            language: lua
            source: |
              local p = lshiba30pp.load_plugin("copy")
              lshiba30pp.write(lshiba30pp.call(p, "copy", "int native;"))
          - kind: sink
            name: wrap
            language: lua
            source: lshiba30.write("wrapped " .. lshiba30.data)
        atx:
          - slot: statement
            kind: defer
            source: "Defer = 'defer' '@id' '(' ')' ';';"
        lua_stages:
          - phase: transform
            source: |
              local p = lshiba30.load_plugin("copy")
              lshiba30.rewrite(lshiba30.root(), lshiba30.call(p, "copy", "configured-unit"), "")
    """)
    src = "#declare x\n#native\n"
    expected = b"int x ;\nint native ;\n"
    assert run(src, "-E", cwd=project) == expected
    assert run(src, "-E", "--config", config, cwd=tmp) == expected
    assert b"unregistered extension: declare" in run(src, "-E", "--no-config", fail=True, cwd=project)
    assert b"disabled" in run(src, "-E", "--no-scripts", fail=True, cwd=project)
    assert b"disabled" in run("int x;", "--no-scripts", fail=True, cwd=project)
    dst = project / "out"
    assert run(src, "-E", "--sink", "wrap", cwd=project) == b"wrapped " + expected
    assert not run(src, "-E", "--sink", "wrap", "-o", dst, cwd=project)
    assert dst.read_bytes() == b"wrapped " + expected
    assert run("#declare x", "-E", "--lua", "directive", "declare", "override.lua",
               cwd=project) == b"int override ;\n"

    tree = json.loads(run("void f(void) { defer cleanup(); }", cwd=project))
    assert tree["nodes"][tree["root"]]["kind"] == "configured-unit"
    assert any(node["kind"] == "defer" for node in tree["nodes"])
    assert b"missing.yaml" in run("int x;", "--config", "missing.yaml", fail=True, cwd=project)

    shutil.copyfile(BASE / "examples/normalize.mull", project / "normalize.mull")
    config.write_text("pipeline: normalize.mull")
    tree = json.loads(run("bool flag = true;", cwd=project))
    assert any(node["kind"] == "number" and node["text"] == "1" for node in tree["nodes"])

    for text, message in (
        ("hooks: [", b"Shiba30.yaml:"),
        ("hooks: []\nhooks: []", b"duplicate field: hooks"),
        ("hooks: {}", b"expected a sequence for hooks"),
        ("atx: [{slot: statement, kind: defer}]", b"exactly one of file or source"),
        ("hooks: [{kind: directive, name: x, language: lua, file: missing.lua}]", b"missing.lua"),
        ("unexpected: []", b"unknown field: unexpected"),
        ("{}\n---\n{}", b"expected a single YAML document"),
    ):
        config.write_text(text)
        assert message in run("int x;", fail=True, cwd=project)
    assert run("", "--help", cwd=project).startswith(b"shiba ")


with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    for test in (preprocessing, parsing, contracts, scripts, output, lua_pipeline):
        test(tmp)
    plugin = build_plugin(tmp)
    lua_preprocessing(tmp, plugin)
    manifest(tmp, plugin)
