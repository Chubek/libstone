#!/usr/bin/env python3
"""C11 include/configuration and redeclaration regression, using real Shiba."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

kcc, kir = map(os.path.abspath, sys.argv[1:3])
cc = os.environ.get("CC", "cc")

def run(*args, ok=True):
    p = subprocess.run(args, text=True, capture_output=True)
    if (p.returncode == 0) != ok:
        raise AssertionError((args, p.returncode, p.stdout, p.stderr))
    return p

with tempfile.TemporaryDirectory(prefix="kerncc-frontend-") as tmp:
    d = Path(tmp)
    h, src, ir = d / "dep.h", d / "input.c", d / "out.json"
    h.write_text('''#if MODE == 1
__attribute__((visibility("default"))) int selected(int);
#else
int selected(int);
#endif
int included_only(int);
''')
    src.write_text('''#include "dep.h"
int selected(int x) { return x + MODE; }
''')
    for mode in (1, 2):
        run(cc, "-std=c11", "-Werror", "-fsyntax-only", "-I", tmp,
            f"-DMODE={mode}", str(src))
        run(kcc, "-I", tmp, "-D", f"MODE={mode}", str(src), "-o", str(ir))
        m = json.loads(ir.read_text())
        assert [x["name"] for x in m["exports"]] == ["selected"]
        assert m["exports"][0]["call_abi"] == ("unknown" if mode == 1 else "c-default")
        # Compare actual independently compiled C with the prepared C11 output.
        prepared = d / "prepared.c"
        run(kir, "emit", str(ir), "--target", "c11", "-o", str(prepared))
        driver = d / "driver.c"
        driver.write_text(f"int selected(int); int main(void) {{ return selected(40) != {40+mode}; }}\n")
        for unit in (src, prepared):
            exe = d / "test"
            args = [cc, "-std=c11", "-I", tmp, f"-DMODE={mode}", str(unit), str(driver), "-o", str(exe)]
            run(*args)
            run(str(exe))
    h.write_text('int selected(int) __asm__("alternate");\n')
    src.write_text('#include "dep.h"\nint selected(int x) { return x; }\n')
    run(cc, "-std=c11", "-Werror", "-fsyntax-only", "-I", tmp, str(src))
    p = run(kcc, "-I", tmp, str(src), "-o", str(ir), ok=False)
    assert "assembler symbol" in p.stderr and "selected" in p.stderr
    h.write_text('static int selected(int);\n')
    src.write_text('#include "dep.h"\ninline int selected(int x) { return x; }\n')
    run(cc, "-std=c11", "-Werror", "-fsyntax-only", "-I", tmp, str(src))
    run(kcc, "-I", tmp, str(src), "-o", str(ir))
    e = json.loads(ir.read_text())["exports"][0]
    assert e["local"] and e["symbol"] == "krn_export_selected"
    archive = d / "out.a"
    run(kir, "emit", str(ir), "--target", "archive", "--trusted-native", "-o", str(archive))
    driver = d / "driver.c"
    driver.write_text("int krn_export_selected(int); int main(void) { return krn_export_selected(42) != 42; }\n")
    exe = d / "test"
    run(cc, "-std=c11", str(driver), str(archive), "-o", str(exe))
    run(str(exe))
    src.write_text('#include "dep.h"\nint selected(int x) { return x; }\n')
    run(cc, "-std=c11", "-Werror", "-fsyntax-only", "-I", tmp, str(src))
    run(kcc, "-I", tmp, str(src), "-o", str(ir))
    assert not json.loads(ir.read_text())["exports"]
    run(kcc, "-I", tmp, "--export", "selected", str(src), "-o", str(ir))
    e = json.loads(ir.read_text())["exports"][0]
    assert e["local"] and e["symbol"] == "krn_export_selected"
    h.write_text("int selected(int);\n")
    src.write_text('#include "dep.h"\ndouble selected(int x) { return x; }\n')
    run(cc, "-std=c11", "-pedantic-errors", "-fsyntax-only", "-I", tmp, str(src), ok=False)
    p = run(kcc, "-I", tmp, str(src), "-o", str(ir), ok=False)
    assert "conflicting types" in p.stderr
    print("frontend includes: 2 configurations, 5 independent C executions, asm, linkage and conflict passed")
