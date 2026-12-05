import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile


def run(*args, **kwargs):
    try:
        return subprocess.run(args, check=True, **kwargs)
    except subprocess.CalledProcessError as error:
        if error.stdout:
            print(error.stdout, file=sys.stderr)
        if error.stderr:
            print(error.stderr, file=sys.stderr)
        raise


def main(generator, m4, profiles, cc, cxx):
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        grammar = work / "test.g"
        grammar.write_text(r"""%start root
%skip /[[:space:]]+/
root: /[0-9]+/ '2' | 'if' | /[a-z]+/ ;
""")
        document = work / "grammar.m4"
        run(generator, "--emit-m4", grammar, "-o", document)
        assert b"AUROCK_FORMAT_VERSION" in document.read_bytes()

        generated = {}
        for profile in ("C", "GLR-C", "C++", "Python", "Go", "Pascal"):
            explicit = run(m4, "-P", profiles / (profile + ".m4"), document,
                           capture_output=True).stdout
            actual = run(generator, "-P", profile, grammar, capture_output=True).stdout
            assert actual == explicit, profile
            assert b"AUROCK_TERM_COUNT" not in actual, profile
            generated[profile] = actual

        custom = work / "custom profiles"
        custom.mkdir()
        (custom / "Count.m4").write_text(
            "m4_changequote(`@@',`@@')m4_dnl\n"
            "m4_define(@@AUROCK_CALLBACK_PROFILE@@)m4_dnl\n"
            "m4_define(@@AUROCK_EMIT@@,@@AUROCK_RULE_COUNT@@)m4_dnl\n"
        )
        assert run(generator, "--profile=Count", "-I", custom, grammar,
                   capture_output=True).stdout == b"4"

        python = work / "generated.py"
        python.write_bytes(generated["Python"])
        parser = runpy.run_path(python)["Parser"](
            lambda rule, values: values[0] if values else 0,
            lambda term, text: int(text) if term == 0 else 0,
        )
        result = parser.parse(" \t12 ")
        assert result.ok and result.trees == 1 and result.value == 1
        result = parser.parse("if")
        assert result.ok and result.trees == 2 and result.ambiguous
        assert not parser.parse("1+").ok

        ambiguous = work / "ambiguous.g"
        ambiguous.write_text("%start expr\nexpr: expr '+' expr | /[[:digit:]]+/ ;\n")
        python.write_bytes(run(generator, "--backend", "liblr", "--algorithm", "slr1",
                               "-P", "Python", ambiguous, capture_output=True).stdout)
        result = runpy.run_path(python)["Parser"]().parse("1+2+3")
        assert result.ok and result.trees == 2 and result.ambiguous

        for profile, compiler, suffix, standard, driver in (
            ("GLR-C", cc, "c", "c99", """
int main(void) {
    AurockResult r = aurock_parse(NULL, " 12 ", 4);
    if (!r.ok || r.trees != 1) return 1;
    r = aurock_parse(NULL, "if", 2);
    return !(r.ok && r.trees == 2 && r.ambiguous);
}
"""),
            ("C++", cxx, "cpp", "c++11", """
int main() {
    aurocks::Parser parser;
    auto result = parser.parse(" 12 ");
    if (!result.ok || result.trees != 1) return 1;
    result = parser.parse("if");
    return !(result.ok && result.trees == 2 && result.ambiguous);
}
"""),
        ):
            source = work / ("parser." + suffix)
            source.write_bytes(generated[profile] + driver.encode())
            executable = work / ("test-" + suffix)
            run(compiler, "-std=" + standard, source, "-o", executable)
            run(executable)

        if go := shutil.which("go"):
            env = dict(os.environ, GO111MODULE="off")
            if Path("/usr/lib/go/pkg/tool").is_dir():
                root = run(go, "env", "GOROOT", text=True, capture_output=True).stdout.strip()
                if not (Path(root) / "pkg" / "tool").is_dir():
                    env["GOROOT"] = "/usr/lib/go"
            go_dir = work / "go"
            go_dir.mkdir()
            (go_dir / "parser.go").write_bytes(generated["Go"])
            (go_dir / "parser_test.go").write_text("""package aurocks
import "testing"
func TestParser(t *testing.T) {
    p := Parser{}
    if r := p.Parse([]byte(" 12 ")); !r.Ok || r.Trees != 1 { t.Fatal(r) }
    if r := p.Parse([]byte("if")); !r.Ok || r.Trees != 2 || !r.Ambiguous { t.Fatal(r) }
}
""")
            run(go, "test", cwd=go_dir, env=env)

        if fpc := shutil.which("fpc"):
            (work / "AurockParser.pas").write_bytes(generated["Pascal"])
            (work / "test_parser.pas").write_text("""program test_parser;
uses AurockParser;
var r: TAurockResult;
begin
    r := AurockParse(' 12 ');
    if not r.Ok or (r.Trees <> 1) then Halt(1);
    r := AurockParse('if');
    if not r.Ok or (r.Trees <> 2) or not r.Ambiguous then Halt(2);
end.
""")
            run(fpc, "test_parser.pas", cwd=work, capture_output=True)
            run(work / "test_parser")

        grammar.write_text("""%start root
root: %empty ;
""")
        python.write_bytes(run(generator, "-P", "Python", grammar, capture_output=True).stdout)
        assert runpy.run_path(python)["Parser"]().parse("").ok
        if fpc:
            (work / "AurockParser.pas").write_bytes(
                run(generator, "-P", "Pascal", grammar, capture_output=True).stdout
            )
            run(fpc, "-B", "AurockParser.pas", cwd=work, capture_output=True)

        grammar.write_text("""%{
#define AUROCK_EMIT() 7
%}
%start root
root: "x" { $$ = "@@ <@aurocks-open@> m4_m4exit(23) AUROCK_EMIT()"; };
%%
int macro_value(void) { return AUROCK_EMIT(); }""")
        for backend in ("portable", "liblr", "libglr"):
            options = ("--backend", backend, "-e", "parse_example")
            native = run(generator, *options, grammar, capture_output=True).stdout
            assert run(generator, *options, "-P", "C", grammar,
                       capture_output=True).stdout == native
        previous = work / "previous.py"
        previous.write_text("unchanged\n")
        incompatible = subprocess.run(
            [generator, "-P", "Python", grammar, "-o", previous], capture_output=True
        )
        assert incompatible.returncode == 1 and b"inline C" in incompatible.stderr
        assert previous.read_text() == "unchanged\n"

        grammar.write_text("%start root\nroot: /a$/ ;\n")
        assert run(generator, "-P", "C", grammar, capture_output=True).stdout
        incompatible = subprocess.run([generator, "-P", "Python", grammar], capture_output=True)
        assert incompatible.returncode == 1 and b"regex anchors" in incompatible.stderr


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], Path(sys.argv[3]), sys.argv[4], sys.argv[5])
