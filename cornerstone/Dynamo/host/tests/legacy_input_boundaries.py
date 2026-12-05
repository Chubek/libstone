#!/usr/bin/env python3
"""Exercise bounded stdin and the legacy JSON readers it dispatches to."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


CONTRACT_BYTES = 1 << 20
REQUEST_BYTES = 16 << 20


def project_request(project, name, kind, facets):
    def source(stem):
        path = project / "facets" / f"{stem}.{name}.lua"
        return {"path": str(path), "text": path.read_text(encoding="utf-8")}

    return {
        "protocol": "dynamo.host/v1",
        "name": name,
        "kind": kind,
        "control": source("ir"),
        "facets": [{"kind": facet, "source": source(facet)} for facet in facets],
    }


def malformed_documents(document, limit):
    # Apply the same structural cases to each contract parser and to stdin.
    return (
        (document[:-1], "[malformed-json]"),
        (document + "{}", "[trailing-input]"),
        ('{"marker":1,"\\u006darker":2,' + document[1:], "[duplicate-field]"),
        ('{"depth":' + "[" * 64 + "0" + "]" * 64 + "," + document[1:], "[too-deep]"),
        ('{"marker":"\\ud800\\u1234",' + document[1:], "[malformed-json]"),
        ('{"marker":"\\udc00",' + document[1:], "[malformed-json]"),
        ('{"marker":01,' + document[1:], "[lossy-round-trip]"),
        ('{"marker":1.,' + document[1:], "[malformed-json]"),
        (document.ljust(limit + 1), "[too-large]"),
        ("[]", "[invalid-root]"),
        ("/*comment*/" + document, "invalid JSON:"),
    )


def test(host, driver, validator, examples):
    checks = 0

    def request(command, payload, *diagnostics):
        nonlocal checks
        if isinstance(payload, dict):
            payload = json.dumps(payload)
        if isinstance(payload, str):
            payload = payload.encode("utf-8")
        proc = subprocess.run([host, *command], input=payload,
                              capture_output=True, timeout=15)
        if diagnostics:
            assert proc.returncode == 1 and not proc.stdout, (command, proc)
            for diagnostic in diagnostics:
                assert diagnostic in proc.stderr.decode("utf-8"), (command, diagnostic, proc.stderr)
        else:
            assert proc.returncode == 0 and not proc.stderr and proc.stdout, (command, proc)
        checks += 1
        return proc.stdout

    linear = examples / "01-linear-3ac"
    graph = examples / "02-graphical-ssa"
    linear_request = project_request(linear, "threeaddr", "linear",
                                     ("analysis", "rewrite", "proof", "synthesis"))
    linear_request["project_root"] = str(linear)
    graph_request = project_request(graph, "gssa", "graphical", ("rewrite", "proof"))
    graph_request["program"] = (graph / "contracts/ssa.diamond.json").read_text()

    raw_request = json.dumps(linear_request)
    build = ("build",)
    expected = request(build, raw_request)
    assert request(build, raw_request.ljust(REQUEST_BYTES)) == expected
    assert request(build, r'{"extra":"\ud83d\ude80", "value":1.0e-3,' + raw_request[1:]) == expected
    assert request(build, '{"depth":' + "[" * 63 + "0" + "]" * 63 + "," + raw_request[1:]) == expected
    for bad, code in malformed_documents(raw_request, REQUEST_BYTES):
        request(build, bad, "invalid driver request:", code)
    request(build, raw_request + "\0", "invalid driver request:", "[malformed-json]")
    request(build, b'{"extra":"\xff",' + raw_request[1:].encode("utf-8"),
            "invalid driver request:", "invalid UTF-8")
    request(build, '{"extra":[' + '0,' * 65536 + '0],' + raw_request[1:],
            "invalid driver request:", "JSON record budget")
    request(build, {**linear_request, "contract": {}, "contract_json": "{}"},
            "invalid driver request: contract_json")
    request(build, {**linear_request, "project_root": "/valid\0suffix"},
            "project_root must be an absolute path")

    cases = (
        ("analysis", linear, "constants.json", linear_request, "contract_json", "invalid facts contract:"),
        ("rewrite", linear, "rewrites.json", linear_request, "contract_json", "invalid rewrite contract JSON:"),
        ("proof", linear, "obligation.json", linear_request, "contract_json", "proof contract is not valid JSON:"),
        ("synthesis", linear, "grammar.json", linear_request, "contract_json", "synthesis contract:"),
        ("invariants", graph, "invariants.diamond.json", graph_request, "invariants", "invariants:"),
    )
    for facet, project, filename, base, field, prefix in cases:
        command = ("verify-program",) if facet == "invariants" else ("run", facet)
        text = (project / "contracts" / filename).read_text().strip()
        good = request(command, {**base, field: text})
        assert request(command, {**base, field: text.ljust(CONTRACT_BYTES)}) == good
        if field == "contract_json":
            assert request(command, {**base, "contract": json.loads(text)}) == good
        for bad, code in malformed_documents(text, CONTRACT_BYTES):
            request(command, {**base, field: bad}, prefix, code)
        request(command, {**base, field: text + "\0"}, prefix, "[malformed-json]")

    request(("run", "analysis"), {**linear_request, "contract_json":
            '{"facts":[{"value":"x","kind":"constant","constant":1.5}]}'},
            "missing an integer value")
    request(("run", "analysis"), {**linear_request, "contract":
            {"facts": [{"value": "x", "kind": "top"}] * 4097}}, "too many fact entries")
    request(("run", "rewrite"), {**linear_request, "contract":
            {"program": [{"op": "add", "operands": [{"imm": 1}]}]}}, "wrong operand count")
    request(("run", "rewrite"), {**linear_request, "contract":
            {"program": [{"op": "ret", "operands": [{"imm": 1, "value": 2}]}]}}, "cannot contain both")
    request(("run", "rewrite"), {**linear_request, "contract":
            {"program": [{"op": "ret", "operands": [{"imm": 1}]}], "kernels": "a\0b"}},
            "'kernels' must be a path string without NUL")
    request(("run", "proof"), {**linear_request, "contract":
            {"protocol": "dynamo.obligation.v1", "smt": "(check-sat)", "bounds": {"max_variables": 65537}}},
            "proof obligation bounds.max_variables")
    grammar = json.loads((linear / "contracts/grammar.json").read_text())
    grammar["equivalence"]["bit_width"] = 4097
    request(("run", "synthesis"), {**linear_request, "contract": grammar}, "equivalence.bit_width")
    grammar["equivalence"].update(bit_width=8, source="x y")
    request(("run", "synthesis"), {**linear_request, "contract": grammar}, "exactly one SMT-LIB2 term")
    request(("verify-program",), {**graph_request, "invariants": json.dumps(
            {"protocol": "dynamo.invariants.v1", "ir": "gssa",
             "invariants": [{"kind": "future", "name": str(i)} for i in range(4097)]})},
            "invariants:", "[too-large]")

    # Exercise the actual Python-to-C++ handoff with the project validator.
    env = dict(os.environ, DYNAMO_HOST_BINARY=host, DYNAMO_CONTRACT_VALIDATOR=validator)
    for facet, _, filename, *_ in cases[:-1]:
        cmd = [sys.executable, driver, "facet", facet, "--run",
               "--contract", linear / "contracts" / filename, linear]
        proc = subprocess.run(cmd, env=env, capture_output=True, timeout=15)
        assert proc.returncode == 0 and not proc.stderr and json.loads(proc.stdout), (cmd, proc)
        checks += 1

    with tempfile.TemporaryDirectory(prefix="dynamo-boundaries-") as scratch:
        project = Path(scratch) / "linear"
        shutil.copytree(linear, project)
        path = project / "contracts/constants.json"
        text = path.read_text().strip()
        cmd = [sys.executable, driver, "facet", "analysis", "--run", "--contract", path, project]
        path.write_text(text.ljust(CONTRACT_BYTES + 1))
        proc = subprocess.run(cmd, env=env, capture_output=True, timeout=15)
        assert proc.returncode == 1 and not proc.stdout and b"--contract exceeds the limit" in proc.stderr, proc
        checks += 1
        path.write_text(text)

        # The validator sees files other than the selected contract before
        # adapter invocation and must impose the same limits on them.
        unrelated = project / "contracts/rewrites.json"
        unrelated.write_text("[" * 65 + "0" + "]" * 65)
        proc = subprocess.run([validator, "--project", project], capture_output=True, timeout=15)
        assert proc.returncode != 0 and b"[too-deep]" in proc.stdout + proc.stderr, proc
        checks += 1
    print(f"PASS={checks}")


if __name__ == "__main__":
    test(*map(lambda path: str(Path(path).resolve()), sys.argv[1:4]),
         Path(sys.argv[4]).resolve())
