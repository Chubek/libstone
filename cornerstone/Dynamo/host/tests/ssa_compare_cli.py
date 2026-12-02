"""Exercise schema-gated SSA translation validation through the Dynamo driver."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def comparison_cli(driver, example, scratch):
    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    project = scratch / "copied graphical SSA project"
    shutil.copytree(example, project)
    cwd = scratch / "unrelated working directory"
    cwd.mkdir()
    contracts = project / "contracts"
    source = contracts / "ssa.compare-source.json"
    equivalent = contracts / "ssa.compare-equivalent.json"
    different = contracts / "ssa.compare-different.json"
    diamond = contracts / "ssa.diamond.json"
    invalid = contracts / "ssa.invalid-dominance.json"
    obligation = contracts / "obligation.json"

    def run(*args, status=0, errors=(), workdir=cwd):
        proc = subprocess.run([driver, "verify", *args], cwd=workdir, env=env,
                              capture_output=True, text=True, timeout=30)
        assert proc.returncode == status, proc
        if errors:
            assert not proc.stdout, proc
            for error in errors:
                assert error in proc.stderr, proc
        else:
            assert not proc.stderr, proc
        return proc.stdout

    def compare(first, second, **kwargs):
        return run("--program", first, "--against", second, project, **kwargs)

    def rewrite(path, *names, **kwargs):
        pipeline = ",".join(names) if names else "rooted-dce"
        return json.loads(run("--program", path, "--rewrite", pipeline, project, **kwargs))

    def diagnostics(entries, invalid_side):
        assert isinstance(entries, list), entries
        assert bool(entries) == invalid_side, entries
        for entry in entries:
            assert {"code", "message"} <= entry.keys() <= {
                "code", "message", "block", "instruction"
            }, entry
            for key in ("code", "message"):
                assert isinstance(entry[key], str) and entry[key], entry
            if "block" in entry:
                assert isinstance(entry["block"], str) and entry["block"], entry
            if "instruction" in entry:
                index = entry["instruction"]
                assert type(index) is int and index >= 0, entry
        if invalid_side:
            assert any(d["code"] == "dominance" and d.get("block") == "join"
                       and d.get("instruction") == 0 for d in entries), entries

    def report(output, verdict, *, invalid_source=False, invalid_candidate=False):
        data = json.loads(output)
        assert set(data) == {"kind", "name", "source_diagnostics",
                             "candidate_diagnostics", "result"}, data
        assert data["kind"] == "ssa-comparison" and data["name"] == "gssa", data
        diagnostics(data["source_diagnostics"], invalid_source)
        diagnostics(data["candidate_diagnostics"], invalid_candidate)
        result = data["result"]
        if verdict is None:
            assert result is None, data
            return
        assert set(result) == {"verdict", "discharge", "detail", "engine"}, data
        assert result["verdict"] == verdict, data
        for key in ("discharge", "detail", "engine"):
            assert isinstance(result[key], str), data
        detail = json.loads(result["detail"])
        assert detail["reason"], data
        if verdict in ("proved", "disproved"):
            assert result["engine"] == "headstone/SMTLIB2", data
            assert "QF_BV" in result["discharge"], data
        return detail

    report(compare(source, os.path.relpath(equivalent, cwd)), "proved")
    report(run("--program", source.relative_to(project), "--against",
               equivalent.relative_to(project), workdir=project), "proved")
    counterexample = report(compare(source, different, status=1), "disproved")
    assert "arg0" in counterexample["model"], counterexample

    dead_code = contracts / "ssa.dead-code.json"
    original_dead_code = dead_code.read_bytes()
    rewritten = rewrite(dead_code)
    assert rewritten["kind"] == "ssa-rewrite" and rewritten["rule"] == "rooted-dce", rewritten
    assert rewritten["status"] == "proved" and rewritten["result"]["verdict"] == "proved", rewritten
    assert rewritten["removed"] == 2 and not rewritten["source_diagnostics"], rewritten
    assert rewritten["passes"] == [{"pass": "rooted-dce", "changed": 2}], rewritten
    assert rewritten["candidate"]["blocks"][0]["instructions"] == [
        {"op": "ret", "args": ["x"]},
    ], rewritten
    assert dead_code.read_bytes() == original_dead_code
    candidate = contracts / "ssa.optimized.json"
    candidate.write_text(json.dumps(rewritten["candidate"]), encoding="utf-8")
    report(compare(dead_code, candidate), "proved")
    unchanged = rewrite(candidate)
    assert unchanged["status"] == "unchanged" and unchanged["candidate"] is None, unchanged
    assert unchanged["result"] is None and unchanged["removed"] == 0, unchanged
    candidate.unlink()

    # Compose the passes: fold constant arithmetic, propagate a copy, then
    # drop the definitions the first two passes leave unused.
    optimize = contracts / "ssa.optimize.json"
    pipelined = rewrite(optimize, "const-fold", "copy-prop", "rooted-dce")
    assert pipelined["kind"] == "ssa-rewrite", pipelined
    assert pipelined["rule"] == "const-fold,copy-prop,rooted-dce", pipelined
    assert pipelined["status"] == "proved" and pipelined["removed"] == 3, pipelined
    assert pipelined["passes"] == [
        {"pass": "const-fold", "changed": 1},
        {"pass": "copy-prop", "changed": 1},
        {"pass": "rooted-dce", "changed": 2},
    ], pipelined
    assert pipelined["candidate"]["blocks"][0]["instructions"] == [
        {"op": "const", "result": "five", "type": "i8",
         "args": [{"imm": 5, "type": "i8"}]},
        {"op": "add", "result": "sum", "type": "i8", "args": ["x", "five"]},
        {"op": "ret", "args": ["sum"]},
    ], pipelined
    optimized = contracts / "ssa.optimized-pipeline.json"
    optimized.write_text(json.dumps(pipelined["candidate"]), encoding="utf-8")
    report(compare(optimize, optimized), "proved")
    optimized.unlink()

    # A single pass reports only its own change and keeps the rest in place.
    folded = rewrite(optimize, "const-fold")
    assert folded["status"] == "proved" and folded["removed"] == 0, folded
    assert folded["passes"] == [{"pass": "const-fold", "changed": 1}], folded
    assert len(folded["candidate"]["blocks"][0]["instructions"]) == 6, folded

    catalogue = contracts / "ssa.catalogue.json"
    original_catalogue = catalogue.read_bytes()
    combined = rewrite(catalogue, "const-prop", "algebraic", "cse", "copy-prop", "rooted-dce")
    assert set(combined) == {"kind", "name", "rule", "status", "removed", "passes",
                             "source_diagnostics", "candidate_diagnostics", "result", "candidate"}, combined
    assert combined["rule"] == "const-prop,algebraic,cse,copy-prop,rooted-dce", combined
    assert combined["status"] == "proved" and combined["result"]["verdict"] == "proved", combined
    assert not combined["source_diagnostics"] and not combined["candidate_diagnostics"], combined
    assert combined["removed"] == 6 and combined["passes"] == [
        {"pass": "const-prop", "changed": 2},
        {"pass": "algebraic", "changed": 2},
        {"pass": "cse", "changed": 1},
        {"pass": "copy-prop", "changed": 3},
        {"pass": "rooted-dce", "changed": 2},
    ], combined
    assert combined["candidate"]["blocks"][0]["instructions"] == [
        {"op": "add", "result": "first", "type": "i8", "args": ["x", {"imm": 2, "type": "i8"}]},
        {"op": "add", "result": "sum", "type": "i8", "args": ["first", "first"]},
        {"op": "ret", "args": ["sum"]},
    ], combined
    assert catalogue.read_bytes() == original_catalogue
    combined_path = contracts / "ssa.catalogue-optimized.json"
    combined_path.write_text(json.dumps(combined["candidate"]), encoding="utf-8")
    report(compare(catalogue, combined_path), "proved")
    noop = rewrite(combined_path, "const-prop", "algebraic", "cse")
    assert noop["status"] == "unchanged" and noop["candidate"] is None, noop
    assert noop["result"] is None and noop["removed"] == 0 and noop["passes"] == [
        {"pass": "const-prop", "changed": 0},
        {"pass": "algebraic", "changed": 0},
        {"pass": "cse", "changed": 0},
    ], noop
    combined_path.unlink()

    # Applicable and inapplicable passes retain their requested positions.
    partial = rewrite(source, "const-prop", "algebraic", "cse", "const-fold")
    assert partial["status"] == "proved" and partial["result"]["verdict"] == "proved", partial
    assert partial["removed"] == 0 and partial["passes"] == [
        {"pass": "const-prop", "changed": 0},
        {"pass": "algebraic", "changed": 1},
        {"pass": "cse", "changed": 0},
        {"pass": "const-fold", "changed": 0},
    ], partial
    assert partial["candidate"]["blocks"][0]["instructions"][0]["op"] == "copy", partial

    # A supported program can exhaust the final proof's fixed work budget.
    # No proof settings or guards are changed to obtain this unknown verdict.
    proof_budget = contracts / "ssa.proof-budget.json"
    instructions = [
        {"op": "const", "result": "dead", "type": "i8", "args": [{"imm": 9, "type": "i8"}]},
        {"op": "add", "result": "v0", "type": "i8", "args": ["x", "y"]},
    ]
    for i in range(1, 51):
        instructions.append({"op": "add", "result": f"v{i}", "type": "i8",
                             "args": [f"v{i-1}", {"imm": 1, "type": "i8"}]})
    instructions.extend([
        {"op": "add", "result": "result", "type": "i8", "args": ["v50", {"imm": 0, "type": "i8"}]},
        {"op": "ret", "args": ["result"]},
    ])
    proof_budget.write_text(json.dumps({
        "protocol": "dynamo.ssa-program.v1", "ir": "gssa", "entry": "entry",
        "parameters": [{"id": "x", "type": "i8"}, {"id": "y", "type": "i8"}],
        "blocks": [{"id": "entry", "instructions": instructions}],
    }), encoding="utf-8")
    exhausted = rewrite(proof_budget, "const-prop", "algebraic", "cse", "copy-prop", "rooted-dce", status=1)
    assert exhausted["status"] == "rejected" and exhausted["candidate"] is None, exhausted
    assert exhausted["result"]["verdict"] == "unknown" and exhausted["removed"] == 0, exhausted
    assert exhausted["result"]["engine"] == "headstone/SMTLIB2", exhausted
    assert not exhausted["source_diagnostics"] and not exhausted["candidate_diagnostics"], exhausted
    assert exhausted["passes"] == [
        {"pass": "const-prop", "changed": 0},
        {"pass": "algebraic", "changed": 1},
        {"pass": "cse", "changed": 0},
        {"pass": "copy-prop", "changed": 1},
        {"pass": "rooted-dce", "changed": 1},
    ], exhausted
    proof_budget.unlink()

    # Loop rewriting has a separate checked structural result, never an SMT
    # proved verdict. The source and emitted candidate both remain contracts.
    loop = contracts / "ssa.loop-algebraic.json"
    original_loop = loop.read_bytes()
    loop_result = rewrite(loop, "loop-algebraic", "loop-algebraic")
    assert loop_result["status"] == "certified" and loop_result["result"] is None, loop_result
    assert loop_result["certificate"] == {"rule": "loop-algebraic.v1", "checked": 4}, loop_result
    assert loop_result["removed"] == 0 and loop_result["passes"] == [
        {"pass": "loop-algebraic", "changed": 4},
        {"pass": "loop-algebraic", "changed": 0},
    ], loop_result
    assert not loop_result["source_diagnostics"] and not loop_result["candidate_diagnostics"], loop_result
    loop_candidate = loop_result["candidate"]
    assert loop_candidate["blocks"][0]["instructions"][0]["op"] == "add", loop_result
    assert [i["op"] for i in loop_candidate["blocks"][2]["instructions"]] == [
        "copy", "sub", "copy", "const", "const", "jump"
    ], loop_result
    generated_loop = contracts / "ssa.loop-result.json"
    generated_loop.write_text(json.dumps(loop_candidate), encoding="utf-8")
    valid_loop = json.loads(run("--program", generated_loop, project))
    assert valid_loop["valid"], valid_loop
    report(compare(loop, generated_loop, status=1), "unknown")
    loop_noop = rewrite(generated_loop, "loop-algebraic")
    assert loop_noop["status"] == "unchanged" and loop_noop["candidate"] is None, loop_noop
    assert loop_noop["result"] is None and "certificate" not in loop_noop, loop_noop
    for pipeline in (("algebraic",), ("loop-algebraic", "copy-prop"),
                     ("rooted-dce", "loop-algebraic")):
        refused = rewrite(loop, *pipeline, status=1)
        assert refused["status"] == "rejected" and refused["result"]["verdict"] == "unknown", refused
        assert refused["candidate"] is None and refused["removed"] == 0, refused
        assert "certificate" not in refused, refused
    assert loop.read_bytes() == original_loop
    generated_loop.unlink()

    # Both the general usage and verify-specific help list every new pass.
    for args in (("--help",), ("verify", "--help")):
        help_result = subprocess.run([driver, *args], cwd=cwd, env=env,
                                     capture_output=True, text=True, timeout=30)
        assert help_result.returncode == 0, help_result
        for name in ("const-prop", "algebraic", "cse", "loop-algebraic"):
            assert name in help_result.stdout, help_result

    run("--program", optimize, "--rewrite", "const-fold,no-such-pass", project,
        status=2, errors=("no-such-pass",))
    run("--program", optimize, "--rewrite", "", project,
        status=2, errors=("comma-separated",))

    # Keep both phi dependencies and the branch condition; remove another
    # definition across the CFG and retain all block/terminator positions.
    diamond_dead = contracts / "ssa.diamond-dead.json"
    expected = json.loads(diamond.read_bytes())
    with_dead = json.loads(diamond.read_bytes())
    with_dead["blocks"][1]["instructions"].insert(1, {
        "op": "copy", "type": "i32", "result": "unused_left", "args": ["left_value"],
    })
    diamond_dead.write_text(json.dumps(with_dead), encoding="utf-8")
    rewritten = rewrite(diamond_dead)
    assert rewritten["status"] == "proved" and rewritten["removed"] == 1, rewritten
    assert rewritten["candidate"] == expected, rewritten
    diamond_dead.unlink()

    invalid_rewrite = rewrite(invalid, status=1)
    assert invalid_rewrite["status"] == "invalid" and invalid_rewrite["candidate"] is None, invalid_rewrite
    diagnostics(invalid_rewrite["source_diagnostics"], True)

    # Replace the diamond's phi and return with a return on each arm.
    split_returns = contracts / "ssa.split-returns.json"
    data = json.loads(diamond.read_bytes())
    join = data["blocks"].pop()
    incoming = {item["block"]: item["value"]
                for item in join["instructions"][0]["incoming"]}
    for block in data["blocks"][1:]:
        block["instructions"][-1] = {"op": "ret", "args": [incoming[block["id"]]]}
    split_returns.write_text(json.dumps(data), encoding="utf-8")
    report(compare(diamond, split_returns), "proved")

    straight_line = contracts / "ssa.straight-line.json"
    return_ten = {"op": "ret", "args": [{"imm": 10, "type": "i32"}]}
    data["blocks"] = [{"id": data["entry"], "instructions": [return_ten]}]
    straight_line.write_text(json.dumps(data), encoding="utf-8")
    counterexample = report(compare(straight_line, diamond, status=1), "disproved")
    assert "arg0" in counterexample["model"], counterexample
    report(compare(straight_line, source, status=1), "unknown")  # Signature mismatch.

    cycle = contracts / "ssa.cycle.json"
    data["blocks"] = [
        {"id": data["entry"], "instructions": [{"op": "jump", "targets": ["loop"]}]},
        {"id": "loop", "instructions": [
            {"op": "branch", "args": [data["parameters"][0]["id"]],
             "targets": ["loop", "exit"]}
        ]},
        {"id": "exit", "instructions": [return_ten]},
    ]
    cycle.write_text(json.dumps(data), encoding="utf-8")
    detail = report(compare(diamond, cycle, status=1), "unknown")
    assert "cycles" in detail["reason"], detail
    rejected = rewrite(cycle, status=1)
    assert rejected["status"] == "rejected" and rejected["candidate"] is None, rejected
    assert rejected["result"]["verdict"] == "unknown" and rejected["removed"] == 0, rejected
    for generated in (split_returns, straight_line, cycle):
        generated.unlink()

    report(compare(source, invalid, status=1), None, invalid_candidate=True)
    report(compare(invalid, equivalent, status=1), None, invalid_source=True)
    report(compare(invalid, invalid, status=1), None,
           invalid_source=True, invalid_candidate=True)

    run("--against", equivalent, project, status=2, errors=("--program", "--against"))
    run("--contract", obligation, "--against", equivalent, project, status=2,
        errors=("--program", "--against"))
    run("--program", source, "--against", equivalent, "--name", "proof.gssa", project,
        status=2, errors=("--name", "--program"))
    run("--program", source, project, "--against", status=2,
        errors=("--against", "expected one argument"))
    run("--program", source, "--against", equivalent, "--rewrite", "rooted-dce", project,
        status=2, errors=("--against", "--rewrite"))

    original = equivalent.read_bytes()
    malformed = json.loads(original)
    malformed["unexpected"] = True  # Valid JSON, invalid under the SSA schema.
    equivalent.write_text(json.dumps(malformed), encoding="utf-8")
    compare(source, equivalent, status=1, errors=("contract validator reported",))
    equivalent.write_bytes(original)
    compare(source, obligation, status=1, errors=("--against", "dynamo.ssa-program.v1"))

    external = cwd / equivalent.name
    external.write_bytes(original)
    scope_error = ("--against", "must select a JSON document")
    compare(source, external.relative_to(cwd), status=1, errors=scope_error)
    link = contracts / "ssa.external.json"
    link.symlink_to(external)
    compare(source, link, status=1, errors=scope_error)
    link.unlink()

    # Declare only the source: the second contract is in scope and schema-valid,
    # but must not be selectable unless data_plane.documents declares it too.
    manifest = project / "Dynamo.toml"
    contents = manifest.read_text(encoding="utf-8")
    declared = 'documents = "contracts/*"'
    assert declared in contents, contents
    manifest.write_text(contents.replace(declared, f'documents = "contracts/{source.name}"'),
                        encoding="utf-8")
    compare(source, equivalent, status=1,
            errors=("--against", "not declared by data_plane.documents"))


if __name__ == "__main__":
    # Keep the invoked path: the driver's build-tree symlink locates its companions.
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-ssa-compare-cli-") as temp:
        comparison_cli(driver, example, Path(temp))
