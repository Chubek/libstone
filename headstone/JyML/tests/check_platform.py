#!/usr/bin/env python3
"""Exercise the platform libraries, bundled output and Jyfile project driver."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / "build/jymlc"
BUILD = ROOT / "build/jybuild"


def run(*args, cwd=ROOT, **kwargs):
    return subprocess.run(args, cwd=cwd, check=True, **kwargs)


def reject(*args, cwd=ROOT):
    result = subprocess.run(args, cwd=cwd, capture_output=True)
    assert result.returncode != 0, result
    return result.stderr.decode()


def main():
    for package in sorted((ROOT / "stdlib").iterdir()):
        run(BUILD, "-f", package / "Jyfile", "check")
    with tempfile.TemporaryDirectory(prefix="jyml-platform-") as directory:
        work = Path(directory)
        source = work / "main.jyml"
        source.write_text('''
import "std:Basis";;
import "std:Core";;
import "std:Prelude" as P;;
import "std:Unicode";;
import "std:Hash";;
import "std:JSON" as J;;
import "std:Hashtable" as H;;
import "std:Channel" as C;;
import "std:WebGPU" as GPU;;
import "std:TOML";;
import "std:YAML";;
import "std:SExpr";;
module Json = J.Api;;
module Table = H.Api;;
module Channel = C.Api;;
let answer = P.list_sum (P.list_filter (fun n -> n > 10) [1;20;22]);;
let parsed = match Basis.Int.parse "42" with Ok n -> n | Error _ -> 0;;
let unicode = match Unicode.decode (Unicode.encode "سلام") with Ok text -> text | Error _ -> "";;
let hash = Hash.hex (Unicode.encode "AB");;
let json = match Json.parse "{\\\"x\\\":42}" with
  | Ok doc -> (match Json.get doc "x" with Some child -> (match Json.as_int child with Some n -> n | None -> 0) | None -> 0)
  | Error _ -> 0;;
let tab = Table.create ();;
let () = Table.set tab "key" "value";;
let found = match Table.get tab "key" with Some text -> text | None -> "";;
let () = Table.release tab;;
let rejected_utf8 = match Unicode.decode (Basis.Bytes.from_array [|255|]) with Error _ -> true | Ok _ -> false;;
let rejected_yaml = match YAML.parse_flat "a: 1\\na: 2" with Error _ -> true | Ok _ -> false;;
let toml = match TOML.parse_flat "a = 42" with Ok value -> value | Error _ -> "";;
let sexpr = match SExpr.parse " (a   (b c)) " with Ok value -> value | Error _ -> "";;
let channel = Channel.create ();;
let pending = Channel.receive channel;;
let () = Channel.send channel "hello";;
let received = Promise.then (fun x -> match x with Some value -> value | None -> "") pending;;
let () = Channel.close channel;;
let closed = Promise.then (fun x -> match x with None -> true | Some _ -> false) (Channel.receive channel);;
let () = Channel.release channel;;
let gpu_available = GPU.Api.available ();;
''', encoding="utf-8")
        for optimize in ([], ["-O2"]):
            output = work / "main.mjs"
            run(CLI, *optimize, source, "-o", output, cwd=work)
            run("node", "--input-type=module", "-e", '''
import assert from "node:assert/strict";
import * as p from "./main.mjs";
for (const name of ["answer","parsed","json"]) assert.equal(p[name],42n,name);
assert.equal(p.unicode,"سلام");
assert.equal(p.hash,"4142");
assert.equal(p.found,"value");
assert.equal(p.rejected_utf8,true);
assert.equal(p.rejected_yaml,true);
assert.equal(p.toml,'{"a":42}');
assert.equal(p.sexpr,"(a (b c))");
assert.equal(await p.received,"hello");
assert.equal(await p.closed,true);
assert.equal(typeof p.gpu_available,"boolean");
''', cwd=work)
        run(CLI, "--html", source, "-o", work / "main.html", cwd=work)
        assert "data:text/javascript;base64," in (work / "main.html").read_text()
        wasm = work / "wasm.mjs"
        run(CLI, ROOT / "examples/platform/main.jyml", "-o", wasm, cwd=work)
        run("node", "--input-type=module", "-e",
            'import assert from "node:assert/strict"; import {answer} from "./wasm.mjs"; assert.equal(answer,42n);', cwd=work)
        # Type checker must preserve opaque handle identity and reject bad imports.
        bad = work / "bad.jyml"
        bad.write_text('import "std:WebAssembly" as W;; let bad = W.Api.release 1;;')
        assert "bad.jyml" in reject(CLI, "--check", bad)
        bad.write_text('import "std:../Core" as C;;')
        assert "invalid standard library import" in reject(CLI, "--check", bad)

        manifest = work / "Jyfile"
        manifest.write_text(json.dumps({"name": "checks", "targets": {
            "app": {"entry": "main.jyml", "output": "build/app.mjs", "kind": "test"},
            "page": {"entry": "main.jyml", "output": "build/page.html", "kind": "html"}
        }}))
        run(BUILD, "-j2", "check", cwd=work)
        assert not (work / "build").exists()
        run(BUILD, "-j2", "build", cwd=work)
        run(BUILD, "test", cwd=work)
        run(BUILD, "clean", cwd=work)
        assert not (work / "build/app.mjs").exists()
        manifest.write_text('{"name":"bad","targets":{"x":{"entry":"main.jyml","output":"../escape.mjs"}}}')
        assert "escapes project" in reject(BUILD, "build", cwd=work)

    run("node", ROOT / "tests/platform_runtime.mjs")
    print("JyML platform checks passed")


if __name__ == "__main__":
    main()
