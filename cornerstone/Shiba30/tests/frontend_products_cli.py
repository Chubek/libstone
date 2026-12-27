"""Integration regressions for the universal frontend command line."""
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

exe, language_x, *interop = sys.argv[1:]
def run(*args, source="", want=0):
    p = subprocess.run([exe, *args], input=source, text=True, capture_output=True, timeout=30)
    assert (p.returncode == 0) == (want == 0), (args, p.returncode, p.stdout, p.stderr)
    return p

caps = run("--capabilities").stdout
assert "language.c23: yes" in caps and "script.lua: yes" in caps
checked = run("--profile", "c23", "--require-checked", "--semantic-status", source="int f(void){return 1;}")
assert "semantic-status: checked" in checked.stderr
bad = run("--profile", "c23", "--analyze", "--diagnostics", "json", "--repairs",
          source="int f(void){return undeclared;}", want=1)
assert json.loads(bad.stderr)
ls = run("--profile","c23","--analyze","--diagnostics","lsp",
         source="int f(void){return undeclared;}",want=1)
assert json.loads(ls.stderr)
assert run("--profile","scheme","--restricted",source="(+ 1 2)").stdout

if "parser.external: yes" in caps:
    profiles = set(run("--list-profiles").stdout.splitlines())
    assert {"c23", "python", "typescript", "lua", "standardml"} <= profiles, profiles
    if sys.version_info >= (3, 12):
        python = ("--profile", "python")
        checked = run(*python, "--require-checked", "--semantic-status",
                      source='match "é":\n    case "é":\n        raise RuntimeError("never executed")\n')
        assert "Match" in checked.stdout and "semantic-status: checked" in checked.stderr
        parse_error = run(*python, "--diagnostics", "json", source="x =\n", want=1)
        diagnostic = json.loads(parse_error.stderr)["diagnostics"][0]["record"]
        assert diagnostic["code"] == "shiba.provider.parse" and diagnostic["physical"]["begin"] == 3
        assert run(*python, "--syntax-only", source="break\n").stdout
        check_error = run(*python, "--diagnostics", "json", source="break\n", want=1)
        assert json.loads(check_error.stderr)["diagnostics"][0]["record"]["code"] == "shiba.provider.check"
        restricted = run(*python, "--restricted", source="pass\n", want=1)
        assert "policy" in restricted.stderr.lower()

with tempfile.TemporaryDirectory() as path:
    root = pathlib.Path(path)
    def write(name, data):
        file = root/name
        file.write_text(data)
        return str(file)

    manifest = write("grammar.yaml", """schema_version: 1
provider_abi: 1
requires: [parser.tria]
language: test_grammar
syntax:
  parser: tria
  grammar_root: ext
  start: program
  grammar_modules:
    - name: base
      source: "number = [0-9]+; expr = number;"
    - name: ext
      imports: [base]
      overrides: [expr]
      source: "expr = number ('+' number)*; program = ' ' expr ' ';"
semantic: false
""")
    out = run("--manifest",manifest,"--target","cst",source=" 1+2 ").stdout
    assert "number" in out
    wrong = write("missing.yaml","language: missing\nrequires: [unavailable.capability]\n")
    assert "capability" in run("--manifest",wrong, "--list-profiles",want=1).stderr
    wrong = write("version.yaml","language: bad\nschema_version: 999\n")
    assert "version" in run("--manifest",wrong,"--list-profiles",want=1).stderr

    target = root/"LanguageX"
    shutil.copytree(language_x,target)
    lang = str(target/"LanguageX.yaml")
    src = str(target/"example.txt")
    normal = json.loads(run("--manifest",lang,"--target","graph",src).stdout)
    assert normal["semantic_status"] == "checked", normal
    model = target/"model.lua"
    original = model.read_text()
    model.write_text(original.replace('"checked"','"incomplete"'))
    fail = run("--manifest",lang,"--target","graph",src,want=1)
    assert "semantic" in fail.stderr.lower(), fail.stderr
    # Structural output remains possible when explicitly requested.
    config = target/"LanguageX.yaml"
    config.write_text(config.read_text().replace("frontend_ir:\n","frontend_ir:\n  verification: structural\n"))
    graph = json.loads(run("--manifest",lang,"--target","graph",src).stdout)
    assert graph["semantic_status"] == "incomplete", graph
    syntax = json.loads(run("--manifest",lang,"--target","graph","--syntax-only",src).stdout)
    assert syntax["semantic_status"] in ("not-run","not_run"), syntax
    fail = run("--manifest",lang,"--restricted",src,want=1)
    assert "policy" in fail.stderr.lower() or "disabled" in fail.stderr.lower(), fail.stderr
    model.write_text("lshiba30.write('{\"status\":\"invalid\",\"status\":\"checked\"}')")
    fail = run("--manifest",lang,src,want=1)
    assert "duplicate JSON key" in fail.stderr, fail.stderr
    # Pipeline CLI must stop before an invalid semantic model is ever invoked.
    model.write_text("error('must not run')")
    stop = run("--manifest",lang,"--relinquish-after","parse","--trace-pipeline",src)
    assert stop.returncode == 0
    assert "relinquished after parse" in stop.stderr
    assert "stage analyze" not in stop.stderr
    # The normal parse-only handoff is an owning artifact, not a later graph.
    assert "language_x.assign" not in stop.stdout
    # Inherited manifest interleave uses the actual Lua stage provider.
    stage = write("stage.yaml", """language: staged
extends: test_grammar
pipeline:
  stages:
    - name: audit
      artifact: parsed
      engine: lua
      source: 'lshiba30.write("audit")'
      after: parse
  relinquish_after: audit
""")
    staged = run("--manifest",manifest,"--manifest",stage,"--trace-pipeline",source=" 1+2 ")
    assert "stage audit" in staged.stderr and "relinquished after audit" in staged.stderr
    assert "stage analyze" not in staged.stderr
    if interop:
        native = write("native.yaml", """language: native
preprocessing: none
interop:
  modules:
    - name: fixture
      language: C
      library: """+json.dumps(interop[0])+"""
      allow_execution: true
      exports:
        - symbol: fixture_parse
          kind: handler
        - symbol: fixture_semantic
          kind: semantic
        - symbol: fixture_pass
          kind: pass
  services:
    - name: fixture.parser
      kind: handler
      module: fixture
      symbol: fixture_parse
      hook: language
      hook_name: foreign
    - name: fixture.semantic
      kind: semantic
      module: fixture
      symbol: fixture_semantic
      model: foreign
    - name: fixture.transform
      kind: pass
      module: fixture
      symbol: fixture_pass
      phase: transform
    - name: fixture.stage
      kind: stage
      module: fixture
      symbol: fixture_pass
      stage: foreign-stage
      artifact: transformed
      anchor: transform
      after: true
      dependencies: [fixture.transform]
""")
        out = run("--manifest",native,"--semantic-status","--trace-pipeline",source="4")
        assert "semantic-status: checked" in out.stderr
        assert "rewritten-by-foreign-pass" in out.stdout
        assert "stage foreign-stage" in out.stderr
        deny = run("--manifest",native,"--restricted",source="4",want=1)
        assert "policy" in deny.stderr.lower()


print("grammar, semantic export contracts, policy, diagnostics and pipeline CLI passed")
