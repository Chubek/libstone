"""Exercise the actual native executable, not the SDK's subset parser."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

tool = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "SDK"))
from am8sdk import load_amir


def run(*args, expected=0):
    p = subprocess.run([str(tool), *map(str, args)], capture_output=True, text=True)
    assert p.returncode == expected, (args, p.returncode, p.stderr)
    return p


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    dep = root / "dep.am8"
    dep.write_text('(module Dep (export base) (fn int base () (return 40)))\n')
    src = root / "Export.am8"
    src.write_text(
        '(library Export (import "dep.am8" D) (include "stdint.h")\n'
        ' (stage (quote (fn int staged () (return 2))))\n'
        ' (fn int answer () (return (+ (call D.base) (call staged)))))\n'
    )
    out = src.with_suffix(".amir.json")
    run("--emit-amir", src)
    before = out.read_bytes()
    checked = load_amir(json.loads(before))
    assert checked["source_semantics"] == "am8-c"
    assert checked["dependencies"][0]["header"] == "stdint.h"
    functions = [d for d in checked["declarations"] if d["kind"] == "function"]
    assert {d["name"] for d in functions} >= {"staged", "answer"}
    assert any(d["span"]["file"].endswith("dep.am8") for d in functions)
    assert functions[-1]["body"]["expressions"][0]["kind"] == "binary"
    run("--emit-amir", src)
    assert out.read_bytes() == before
    run(src)
    assert src.with_suffix(".hpp").is_file()
    run("--emit-amir", "--cli", src, expected=1)
    assert out.read_bytes() == before
    src.write_text('(library Bad (fn int x () (return ()) ))\n')
    run("--emit-amir", src, expected=1)
    assert out.read_bytes() == before
    src.write_text('(library Raw (c "/* \\"quoted\\" */") (cli "return 0;"))\n')
    run("--emit-amir", "--cli", src)
    raw = load_amir(json.loads(out.read_bytes()))
    assert raw["entry_raw"] is True and raw["entry"] == "return 0;"
    assert raw["declarations"][0]["raw"] == '/* "quoted" */'
