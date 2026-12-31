"""Compile, replay, and execute JS hatches without executing at compile time."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]
CLI=Path(os.environ.get("JYML_TEST_COMPILER",ROOT/"build/jymlc")).resolve()
PROGRAM=r'''
let reset = js { globalThis.jymlCount = 0; };;
let add = (js { return a => b => a + b; } : int -> int -> int);;
let answer = add 20 22;;
let literal = (js {
    const obj = {a: "}", b: /[{}]/};
    // } not an end
    /* { another misleading brace } */
    return `hello ${obj.b.test(obj.a) ? `nested ${obj.a}` : "bad"}`;
} : string);;
let effect = let ignored = js { globalThis.jymlCount++; } in
    (js { return BigInt(globalThis.jymlCount); } : int);;
let skipped = if false then (js { throw new Error("unreachable"); } : int) else 7;;
let divide = (js { return 12n / 3n; } : int);;
let capture x = (js { return n => n * 2n; } : int -> int) x;;
let captured = capture 21;;
'''
with tempfile.TemporaryDirectory() as tmp:
    work=Path(tmp);source=work/"main.jyml";out=work/"main.mjs"
    source.write_text(PROGRAM)
    for flags in ([],["-O2"]):
        subprocess.run([CLI,*flags,source,"-o",out],check=True,cwd=work)
        subprocess.run(["node","--input-type=module","-e",
                        'import * as p from "./main.mjs"; import assert from "node:assert/strict";'
                        'assert.equal(p.answer,42n);assert.equal(p.literal,"hello nested }");'
                        'assert.equal(p.effect,1n);assert.equal(p.skipped,7n);assert.equal(p.divide,4n);'
                        'assert.equal(p.captured,42n);assert.equal(globalThis.jymlCount,1);'],
                       cwd=work,check=True)
    subprocess.run([CLI,"--html",source,"-o",work/"page.html"],check=True,cwd=work)
    assert 'data:text/javascript;base64,' in (work/"page.html").read_text()
    subprocess.run([CLI,"--emit-amir",source,"-o",work/"unit.json"],check=True,cwd=work)
    assert 'data:text/javascript;base64,' in (work/"unit.json").read_text()
    for bad in (
        'let x = (js { return 1n; } : bool) + 2;;',
        'let x = (js { return function( ; } : int);;',
        'let x = (js { return "unterminated } : string);;',
        'let x = (js { return 1n; } : \'a);;',
        'external x : unit -> unit = "jyml:js:return 1;" "hatch";;',
    ):
        source.write_text(bad)
        result=subprocess.run([CLI,"--check",source],capture_output=True,cwd=work)
        assert result.returncode, bad
    source.write_text('let x = (js { return 42; } : int);;')
    subprocess.run([CLI,source,"-o",out],check=True,cwd=work)
    result=subprocess.run(["node",out],capture_output=True,cwd=work)
    assert result.returncode and b"JyML hatch: expected int" in result.stderr,result.stderr
print("JavaScript hatch tests passed")
