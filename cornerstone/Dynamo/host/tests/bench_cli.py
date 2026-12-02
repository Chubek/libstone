"""Verify the Mahak handoff without taking any measurements."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def check_handoff(driver, suite, scratch):
    mahak = scratch / "fake mahak"
    mahak.write_text(
        "#!/usr/bin/env python3\n"
        "import json, sys\n"
        "print(json.dumps(sys.argv[1:]))\n"
        "sys.exit(0 if sys.argv[1] == 'plan' else 3)\n",
        encoding="utf-8",
    )
    mahak.chmod(0o700)

    def run(*args, binary=mahak):
        return subprocess.run([driver, "bench", "--mahak", binary, *args], cwd=scratch,
                              capture_output=True, text=True, timeout=10)

    selected = ["--benchmark", "linear-3ac-constprop", "--benchmark", "stack-vm-execution"]
    options = [*selected, "--store", "history dir", "--work-root", "work dir", "--format", "json"]
    plan = run("--plan", *options)
    assert plan.returncode == 0 and not plan.stderr, plan
    args = [str(suite), "--profile", "dynamo", "--param", f"dynamo={driver}", *options]
    assert json.loads(plan.stdout) == ["plan", *args], plan

    execute = run(*options)
    assert execute.returncode == 3 and not execute.stderr, execute
    assert json.loads(execute.stdout) == ["run", *args], execute

    missing = run("--plan", binary=scratch / "missing")
    assert missing.returncode == 2 and "Mahak executable not found" in missing.stderr, missing


def check_cases(driver, suite, scratch):
    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    manifest = json.loads(suite.read_text(encoding="utf-8"))
    for case in manifest["benchmarks"]:
        cwd = scratch / case["id"]
        replacements = {"{param:dynamo}": driver}
        for fixture in case["fixtures"]:
            destination = Path("fixtures") / fixture["target"]
            (cwd / destination).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(suite.parent / fixture["path"], cwd / destination)
            replacements["{fixture:" + fixture["name"] + "}"] = destination

        def run(command):
            argv = [replacements.get(arg, arg) for arg in command["argv"]]
            proc = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True, timeout=15)
            assert proc.returncode == 0 and not proc.stderr, proc
            for artifact in command.get("artifacts", []):
                assert (cwd / artifact).is_file(), artifact
            return proc

        for stage in case.get("stages", []):
            for command in stage["commands"]:
                run(command)
        proc = run(case["execute"])
        oracle = case["oracle"]
        if oracle["kind"] == "json-field":
            value = json.loads(proc.stdout)
            for key in oracle["field"].split("."):
                value = value[key]
            assert str(value) == oracle["expected"], proc
        else:
            assert oracle["kind"] == "exit-code" and proc.returncode == oracle["expected_exit"], proc


if __name__ == "__main__":
    driver = Path(sys.argv[1]).absolute()
    suite = driver.resolve().parents[3] / "moonstone/mahak/suites/dynamo-ir.json"
    with tempfile.TemporaryDirectory(prefix="dynamo-bench-cli-") as directory:
        scratch = Path(directory)
        check_handoff(driver, suite, scratch)
        check_cases(driver, suite, scratch)
