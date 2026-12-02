"""Check explicit opt-in, schema enforcement and fail-closed Lua reports."""

import copy
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def test(driver, example, scratch):
    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    project = scratch / "graphical project"
    shutil.copytree(example, project)
    cwd = scratch / "unrelated directory"
    cwd.mkdir()
    contract = project / "contracts/invariants.lua.json"
    program = project / "contracts/ssa.diamond.json"
    fixture = json.loads(contract.read_text())
    original_program = program.read_bytes()

    def run(*args, status=0, error=None):
        proc = subprocess.run([driver, *map(str, args), project], cwd=cwd, env=env,
                              capture_output=True, text=True, timeout=30)
        assert proc.returncode == status, proc
        if error is not None:
            assert not proc.stdout and error in proc.stderr, proc
        else:
            assert not proc.stderr, proc
        return proc.stdout

    def verify(*flags, status=0):
        return json.loads(run("verify", "--program", os.path.relpath(program, cwd),
                              "--invariants", os.path.relpath(contract, cwd), *flags, status=status))

    def write(source):
        contract.write_text(json.dumps({"protocol": "dynamo.invariants.v1", "ir": "gssa",
                                       "invariants": [{"name": "project_shape", "kind": "lua_predicate",
                                                       "params": {"source": source}}]}))

    assert "PASS:" in run("check")  # Validation never evaluates source or grants opt-in.
    disabled = verify(status=1)["invariants"]
    assert [r["status"] for r in disabled] == ["unknown", "unknown", "satisfied"], disabled
    assert all("opt-in" in r["detail"] for r in disabled[:2]), disabled
    enabled = verify("--allow-lua-invariants")
    assert set(enabled) == {"kind", "name", "invariants"}, enabled
    for r in enabled["invariants"]:
        assert set(r) == {"name", "kind", "status", "detail"} and r["status"] == "satisfied", r
    write("return false")
    assert verify("--allow-lua-invariants", status=1)["invariants"][0]["status"] == "violated"

    # Unsupported code is inert, including inside short-circuited expressions.
    sentinel = cwd / "must not exist"
    for source in (
        f"return io.open({json.dumps(str(sentinel))}, 'w')",
        f"return os.execute({json.dumps('touch ' + str(sentinel))})",
        "return true or io.open('anything')", "return true or require('os')",
        "return true or _ENV", "return program.callback()",
        "program.entry = 'changed'; return true", "while true do end",
        "return (function() return true end)()", "return true or (1 + 1)",
        "return program.parameters[99].id == nil", "return program.missing == nil",
        "return 1", "return 'yes'", "return (",
        "return " + "(" * 200 + "true" + ")" * 200,
        "return true --" + "x" * 8192,
    ):
        write(source)
        result = verify("--allow-lua-invariants", status=1)["invariants"][0]
        assert result["status"] == "unknown" and result["detail"], result
        assert not sentinel.exists() and program.read_bytes() == original_program
    write("return true or program.parameters[99].id == nil")
    assert verify("--allow-lua-invariants")["invariants"][0]["status"] == "satisfied"

    # Project declarations map exactly to labels without enabling evaluation.
    profile = project / "facets/ir.gssa.lua"
    original_profile = profile.read_text()
    profile.write_text(original_profile.replace('"single_assignment",', '"single_assignment", "project_shape",'))
    assert verify(status=1)["invariants"][0]["status"] == "unknown"
    assert verify("--allow-lua-invariants")["invariants"][0]["status"] == "satisfied"
    write("return true")
    run("verify", "--program", project / "contracts/ssa.invalid-dominance.json",
        "--invariants", contract, "--allow-lua-invariants", status=1, error="SSA verification failed")
    profile.write_text(original_profile)

    # Contract shape is closed; source is legal only for lua_predicate.
    for entry in (
        {"name": "x", "kind": "lua_predicate"},
        {"name": "x", "kind": "lua_predicate", "params": {}},
        {"name": "x", "kind": "lua_predicate", "params": {"source": ""}},
        {"name": "x", "kind": "lua_predicate", "params": {"source": False}},
        {"name": "x", "kind": "lua_predicate", "params": {"source": "return true", "value": 0}},
        {"name": "x", "kind": "future", "params": {"source": "return true"}},
        {"name": "x", "kind": "max_blocks", "params": {"source": "return true", "value": 4}},
        {"name": "x", "kind": "lua_predicate", "params": {"source": "return true", "allow_lua": True}},
    ):
        contract.write_text(json.dumps({"protocol": "dynamo.invariants.v1", "ir": "gssa", "invariants": [entry]}))
        assert "FAIL:" in run("check", status=1)
        run("verify", "--program", program, "--invariants", contract, "--allow-lua-invariants",
            status=1, error="contract validator reported")
    contract.write_text(json.dumps(fixture))
    run("verify", "--program", program, "--allow-lua-invariants", status=2,
        error="--allow-lua-invariants requires --invariants")
    run("verify", "--contract", project / "contracts/obligation.json", "--allow-lua-invariants",
        status=2, error="--allow-lua-invariants requires --invariants")

    # Direct host users cannot opt in with a truthy non-boolean request value.
    host_request = {"protocol": "dynamo.host/v1", "name": "gssa", "kind": "graphical",
                    "control": {"path": str(profile), "text": original_profile}, "facets": [],
                    "program": original_program.decode(), "invariants": contract.read_text()}
    host = driver.parent / "dynamo-host"
    for value in ("true", 1, None):
        request = copy.deepcopy(host_request)
        request["allow_lua_invariants"] = value
        proc = subprocess.run([host, "verify-program"], input=json.dumps(request), cwd=cwd,
                              env=env, capture_output=True, text=True, timeout=10)
        assert proc.returncode == 1 and not proc.stdout and "requires invariants and a boolean" in proc.stderr, proc
    for value, status in ((False, 1), (True, 0)):
        request = copy.deepcopy(host_request)
        request["allow_lua_invariants"] = value
        proc = subprocess.run([host, "verify-program"], input=json.dumps(request), cwd=cwd,
                              env=env, capture_output=True, text=True, timeout=10)
        assert proc.returncode == status and not proc.stderr, proc
        assert json.loads(proc.stdout)["invariants"][0]["status"] == ("satisfied" if value else "unknown"), proc
    assert "PASS:" in run("check")


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-lua-invariants-") as temp:
        test(driver, example, Path(temp))
