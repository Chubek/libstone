"""Exercise declaration inspection and execution for both VM profiles."""

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def check_profile(driver, example, output, kind, expected):
    def run(*args, status=0):
        proc = subprocess.run([driver, *args, example], cwd=output.parent,
                              capture_output=True, text=True, timeout=15)
        assert proc.returncode == status, proc
        return proc

    assert "PASS" in run("check").stdout
    facets = json.loads(run("facet", "analysis").stdout)
    assert len(facets) == 1 and facets[0]["form"] == kind, facets
    reference = Path(run("doc", "--output-dir", output).stdout.strip())
    assert reference.parent == output
    markdown = reference.read_text(encoding="utf-8")
    for value in expected:
        assert value in markdown, markdown
    assert str(example) not in markdown
    assert "C11 emission supports only the linear IR kind" in run("build", status=1).stderr


def check_vm_program(driver, example, scratch, kind):
    project = scratch / (kind + " project")
    shutil.copytree(example, project)
    contract = project / "contracts" / (kind + "-program.json")
    command = [driver, "verify", "--" + kind + "-program", contract]

    def run(*args, exit_code=0):
        proc = subprocess.run([*command, *args, project],
                              cwd=scratch, capture_output=True, text=True, timeout=15)
        assert proc.returncode == exit_code and not proc.stderr, proc
        response = json.loads(proc.stdout)
        assert response["engine"] == "firestone/libvm" and response["kind"] == kind + "-program", response
        return response

    data = json.loads(contract.read_text(encoding="utf-8"))

    def write(program):
        data["instructions"] = program
        contract.write_text(json.dumps(data), encoding="utf-8")

    def check_ir(program, expected, code, index, *args):
        write(program)
        response = run(*args, exit_code=1)
        assert response["status"] == expected and "value" not in response, response
        assert any(d["code"] == code and d["instruction"] == index
                   for d in response["diagnostics"]), response

    return run, write, check_ir


def check_stack_program(driver, example, scratch):
    run, write, check_ir = check_vm_program(driver, example, scratch, "stack")
    verified = run()
    assert verified["status"] == "verified" and verified["valid"] and "value" not in verified, verified
    result = run("--steps", "4")
    assert result["status"] == "returned" and result["steps"] == 4 and result["value"] == 42, result
    for steps in (0, 3):
        limited = run("--steps", str(steps), exit_code=1)
        assert limited["status"] == "budget_exhausted" and limited["steps"] == steps, limited
        assert limited["valid"] and "value" not in limited, limited

    const = {"op": "iconst", "imm": 1}
    ret = {"op": "ireturn"}
    check_ir([const, {"op": "iadd"}, ret], "invalid", "vm.stack.underflow", 1)
    check_ir([const, const, ret], "invalid", "vm.stack.return", 2)
    # Early returns are legal; retain rejection of this program's falling-off tail.
    check_ir([const, ret, const], "invalid", "vm.target", 2)
    check_ir([const], "invalid", "vm.target", 0)
    check_ir([{"op": "iconst"}, ret], "invalid", "vm.immediate", 0)
    check_ir([{"op": "missing"}, ret], "invalid", "vm.opcode", 0)
    check_ir([{"op": "iconst", "imm": 2147483647}, const, {"op": "iadd"}, ret],
             "trapped", "vm.overflow", 2, "--steps", "4")
    assert run()["status"] == "verified"  # Structural verification does not execute.
    for name, value, steps in (("branch", 42, 10), ("loop", 0, 19)):
        fixture = json.loads((example / "contracts" / ("stack-program." + name + ".json")).read_text())
        write(fixture["instructions"])
        assert run()["status"] == "verified"
        result = run("--steps", str(steps))
        assert result["status"] == "returned" and result["value"] == value and result["steps"] == steps, result
        limited = run("--steps", str(steps - 1), exit_code=1)
        assert limited["status"] == "budget_exhausted" and limited["steps"] == steps - 1, limited
        assert limited["valid"] and "value" not in limited, limited
        if name == "loop":
            fixture["instructions"][2] = {"op": "ibranchnz", "targets": [3, 6]}
            write(fixture["instructions"])
            result = run("--steps", "19")
            assert result["status"] == "returned" and result["value"] == 0 and result["steps"] == 19, result

    for op in ("ibranchz", "ibranchnz"):
        for condition in (0, 1, -1, -2147483648):
            write([{"op": "iconst", "imm": condition}, {"op": op, "targets": [2, 4]},
                   {"op": "iconst", "imm": 11}, ret, {"op": "iconst", "imm": 22}, ret])
            first = condition == 0 if op == "ibranchz" else condition != 0
            result = run("--steps", "4")
            assert result["status"] == "returned" and result["value"] == (11 if first else 22), result
            assert result["steps"] == 4, result
            limited = run("--steps", "2", exit_code=1)
            assert limited["status"] == "budget_exhausted" and limited["steps"] == 2, limited
            assert "value" not in limited, limited

    check_ir([const, {"op": "ibranchz", "targets": [2, 4]}, const,
              {"op": "ijump", "targets": [5]}, {"op": "ijump", "targets": [5]}, const, ret],
             "invalid", "vm.stack.join", 5)
    check_ir([const, {"op": "idup"}, {"op": "ijump", "targets": [1]}],
             "invalid", "vm.stack.join", 1)
    check_ir([{"op": "ijump", "targets": [1]}], "invalid", "vm.target", 0)
    check_ir([const, {"op": "ibranchz", "targets": [0, 3]}, ret], "invalid", "vm.target", 1)
    check_ir([{"op": "ijump"}], "invalid", "vm.target", 0)
    check_ir([const, {"op": "ibranchnz", "targets": [0]}], "invalid", "vm.target", 1)
    check_ir([dict(const, targets=[0]), ret], "invalid", "vm.target", 0)
    for op in ("idup", "iswap", "ipop"):
        check_ir([{"op": op}, ret], "invalid", "vm.stack.underflow", 0)
    check_ir([{"op": "ibranchz", "targets": [1, 1]}, const, ret],
             "invalid", "vm.stack.underflow", 0)
    write([const, ret, {"op": "ipop"}, {"op": "ijump", "targets": [2]}])
    result = run("--steps", "2")
    assert result["status"] == "returned" and result["value"] == 1 and result["steps"] == 2, result
    check_ir([const, ret, {"op": "ijump", "targets": [3]}], "invalid", "vm.target", 2)
    check_ir([const, {"op": "ibranchz", "targets": [2, 2]},
              {"op": "iconst", "imm": 2147483647}, const, {"op": "iadd"}, ret],
             "trapped", "vm.overflow", 4, "--steps", "6")
    trap = run("--steps", "6", exit_code=1)
    assert trap["valid"] and "value" not in trap and "steps" not in trap, trap
    limited = run("--steps", "4", exit_code=1)
    assert limited["status"] == "budget_exhausted" and limited["steps"] == 4, limited
    assert "value" not in limited, limited

    write([{"op": "ijump", "targets": [0]}])
    assert run()["status"] == "verified"
    for budget in (0, 1, 12):
        loop = run("--steps", str(budget), exit_code=1)
        assert loop["status"] == "budget_exhausted" and loop["steps"] == budget and loop["valid"], loop
        assert "value" not in loop, loop

    write([dict(const, imm=-1), {"op": "idup"},
           {"op": "ibranchnz", "targets": [1, 3]}, ret])
    for budget in (2, 3, 12, 13):
        loop = run("--steps", str(budget), exit_code=1)
        assert loop["status"] == "budget_exhausted" and loop["steps"] == budget and loop["valid"], loop
        assert "value" not in loop, loop

    # These malformed target contracts must fail data-plane validation before execution.
    project = scratch / "stack project"
    selected = project / "contracts/stack-program.json"
    for targets in ([], [-1], [4096], [0, 0, 0], "0", ["0"], [False], None):
        write([{"op": "ijump", "targets": targets}])
        proc = subprocess.run([driver, "verify", "--stack-program", selected, project],
                              cwd=scratch, capture_output=True, text=True, timeout=15)
        assert proc.returncode != 0 and "data-plane validation failures" in proc.stderr, proc

    contract = example / "contracts/stack-program.json"
    proc = subprocess.run([driver, "verify", "--stack-program", contract, "--steps", "-1", example],
                          cwd=scratch, capture_output=True, text=True, timeout=15)
    assert proc.returncode == 2 and "--steps must be nonnegative" in proc.stderr, proc


def check_register_program(driver, example, scratch):
    run, write, check_ir = check_vm_program(driver, example, scratch, "register")
    verified = run()
    assert verified["status"] == "verified" and verified["valid"] and "value" not in verified, verified
    result = run("--steps", "6")
    assert result["status"] == "returned" and result["steps"] == 6 and result["value"] == 42, result
    limited = run("--steps", "5", exit_code=1)
    assert limited["status"] == "budget_exhausted" and limited["steps"] == 5, limited

    const = {"op": "const", "dst": 0, "imm": 1}
    ret = {"op": "ret", "args": [0]}
    test = {"op": "eq", "dst": 1, "args": [0, 0]}
    branch = {"op": "branch", "args": [1], "targets": [3, 4]}
    check_ir([const, test, branch, {"op": "const", "dst": 2, "imm": 2},
              {"op": "ret", "args": [2]}], "invalid", "vm.uninitialized", 4)
    check_ir([const, {"op": "jump", "targets": [2]}], "invalid", "vm.target", 1)
    check_ir([dict(const, dst=256), ret], "invalid", "vm.register", 0)
    check_ir([const, {"op": "ret", "args": [256]}], "invalid", "vm.register", 1)
    check_ir([const, {"op": "store"}, ret], "invalid", "vm.semantics", 1)
    check_ir([const, {"op": "branch", "args": [0], "targets": [2, 2]}, ret],
             "trapped", "vm.type", 1, "--steps", "3")
    check_ir([dict(const, imm=2**63 - 1), {"op": "add", "dst": 0, "args": [0, 0]}, ret],
             "trapped", "vm.overflow", 1, "--steps", "3")
    write([dict(const, imm=-(2**63)), ret])
    assert run("--steps", "2")["value"] == -(2**63)
    write([{"op": "jump", "targets": [0]}])
    loop = run("--steps", "12", exit_code=1)
    assert loop["status"] == "budget_exhausted" and loop["steps"] == 12 and "value" not in loop, loop


if __name__ == "__main__":
    driver, stack, registers = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-vm-") as temp:
        out = Path(temp) / "reference"
        check_profile(driver, stack, out, "stack_vm",
                      ("## Stack VM profile", "StackVM.Value", "`iadd`: pop 2, push 1",
                        "`0x11` `leb128`", "stack_depth_consistency", "`i32.add.checked`"))
        check_profile(driver, registers, out, "register_vm",
                      ("## Register VM profile", "RegVM.Reg", "Declared register count: 256",
                       "MemorySSA", "register_aliases", "direct_branch_targets", "`i64.add.checked`"))
        check_stack_program(driver, stack, Path(temp))
        check_register_program(driver, registers, Path(temp))
