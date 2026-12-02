"""Build a generated IR with the public driver and use its C11 ABI."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def command(*args, cwd, env, error=None):
    proc = subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True)
    if error is not None:
        if proc.returncode != 1 or error not in proc.stderr:
            raise AssertionError(f"expected {args} to fail with {error!r}:\n{proc}")
    elif proc.returncode != 0:
        raise AssertionError(f"{args} failed:\n{proc}")
    return proc.stdout.strip()


def integration(dynamo, cc, example, scratch):
    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    env["TMPDIR"] = str(scratch)

    project = scratch / "03 ac project"
    shutil.copytree(example, project)

    def run(*args, cwd=project, error=None):
        return command(dynamo, *args, cwd=cwd, env=env, error=error)

    run("init", "--name", "smoke", scratch / "scaffold", cwd=scratch)
    assert (scratch / "scaffold" / "Dynamo.toml").is_file()
    assert "PASS" in run("check")

    header = Path(run("build"))
    assert header.name == "threeaddr_generated.h"
    assert header.parent.parent == scratch
    expected = header.read_bytes()

    output = scratch / "IR output"
    explicit = Path(run("build", "--output-dir", output, project, cwd=scratch))
    assert explicit == output / header.name
    assert explicit.read_bytes() == expected
    run("build", "--output-dir", project / "generated", error="outside the source project")
    assert not (project / "generated").exists()

    consumer = scratch / "consumer.c"
    consumer.write_text(
        """#include "threeaddr.h"
#include "threeaddr_generated.h"
#include <string.h>

int main(void)
{
    size_t count = 0;
    const dynamo_generated_threeaddr_operation *ops =
        dynamo_generated_threeaddr_operations(&count);

    if (count != 4 || strcmp(ops[0].name, "const") != 0 ||
        strcmp(ops[1].name, "add") != 0 || strcmp(ops[2].name, "mul") != 0 ||
        strcmp(ops[3].name, "ret") != 0)
        return 1;
    if (ops[1].operand_count != 3 || strcmp(ops[1].operands[0], "dst") != 0 ||
        strcmp(ops[1].operands[1], "a") != 0 || strcmp(ops[1].operands[2], "b") != 0)
        return 2;
    if (!ops[1].result_type || strcmp(ops[1].result_type, "ThreeAddr.Value") != 0 ||
        ops[3].result_type != NULL)
        return 3;
    return 0;
}
""",
        encoding="utf-8",
    )
    executable = scratch / "consumer"
    command(cc, "-std=c11", "-Wall", "-Wextra", "-pedantic-errors", "-Werror",
            "-I", output, "-I", project, consumer, "-o", executable, cwd=scratch, env=env)
    command(executable, cwd=scratch, env=env)

    analysis = json.loads(run("facet", "analysis"))
    assert analysis == [{
        "kind": "analysis",
        "name": "analysis.threeaddr",
        "ir": "threeaddr",
        "form": "linear",
        "source": "facets/analysis.threeaddr.lua",
    }]
    rewrite = json.loads(run("facet", "rewrite", "--name", "rewrite.threeaddr"))
    assert [profile["name"] for profile in rewrite] == ["rewrite.threeaddr"]
    run("facet", "analysis", "--name", "absent", error="no analysis facet named 'absent'")
    run("facet", "proof", "--name", "absent", error="no proof facet named 'absent'")
    proof = json.loads(run("verify", "--contract", "contracts/obligation.json"))
    assert proof["kind"] == "proof" and proof["result"]["verdict"] == "proved"

    reference = Path(run("doc", "--output-dir", output))
    assert reference == output / "threeaddr_generated.md"
    markdown = reference.read_text(encoding="utf-8")
    assert "threeaddr" in markdown and "ThreeAddr.Value" in markdown
    assert "analysis.threeaddr" in markdown and str(project) not in markdown
    assert Path(run("doc")).read_bytes() == reference.read_bytes()
    run("doc", "--output-dir", project / "generated", error="outside the source project")

    control = project / "facets" / "ir.threeaddr.lua"
    source = control.read_text(encoding="utf-8")
    control.write_text(source.replace('"mul"', '"sub"'), encoding="utf-8")
    run("build", "--output-dir", output)
    updated = explicit.read_bytes()
    assert updated != expected and b'"sub"' in updated
    run("doc", "--output-dir", output)
    revised_reference = reference.read_text(encoding="utf-8")
    assert revised_reference != markdown and "sub" in revised_reference

    manifest = project / "Dynamo.toml"
    original_manifest = manifest.read_text(encoding="utf-8")
    manifest.write_text(original_manifest + "\nunknown_key = true\n", encoding="utf-8")
    run("build", "--output-dir", output, error="Additional properties are not allowed")
    assert explicit.read_bytes() == updated
    manifest.write_text(original_manifest, encoding="utf-8")

    contract = project / "contracts" / "constants.json"
    contract.write_text('{"unknown": true}', encoding="utf-8")
    run("build", "--output-dir", output, error="contract validator reported")
    run("doc", "--output-dir", output, error="contract validator reported")
    assert explicit.read_bytes() == updated
    assert reference.read_text(encoding="utf-8") == revised_reference
    shutil.copyfile(example / "contracts" / "constants.json", contract)

    facet = project / "facets" / "analysis.threeaddr.lua"
    facet.write_text("return { ???", encoding="utf-8")
    run("build", "--output-dir", output, error="analysis.threeaddr.lua:")
    assert explicit.read_bytes() == updated


if __name__ == "__main__":
    dynamo, cc, example, build = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="integration-", dir=build) as temp:
        integration(dynamo, cc, example, Path(temp))
