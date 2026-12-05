#!/usr/bin/env python3
"""Exercise typed callbacks through the public driver and its host transport."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


driver, host, validator, example = (Path(arg).resolve() for arg in sys.argv[1:])
env = dict(os.environ, DYNAMO_HOST_BINARY=str(host), DYNAMO_CONTRACT_VALIDATOR=str(validator))
protocol = "dynamo.facet-callback/v1"
source = """{!Metadata:(Original,Order)}
{!dynamo_callback#Accept:(v1)}
return {
    facet = "analysis", ir = "threeaddr", form = "linear",
    callback = {
        inputs = { score = "integer" }, imports = { threshold = "integer" },
        output = "boolean",
        entry = function(input, imports) return input.score > imports.threshold end,
    },
}
"""


def record(properties):
    return {"type": "object", "properties": properties, "required": list(properties),
            "additionalProperties": False}


with tempfile.TemporaryDirectory(prefix="dynamo-callback-") as temp:
    project = Path(temp) / "project"
    shutil.copytree(example, project)
    facet = project / "facets/analysis.threeaddr.lua"
    facet.write_text(source)
    contract = project / "contracts/callback.json"
    contract.write_text(json.dumps({"protocol": protocol, "inputs": {"score": 11},
                                    "imports": {"threshold": 10}}))
    schema = record({"protocol": {"type": "string"}, "inputs": record({"score": {"type": "integer"}}),
                     "imports": record({"threshold": {"type": "integer"}})})
    (contract.parent / "callback.schema.json").write_text(json.dumps(schema))

    def run(*args, code=0):
        proc = subprocess.run([sys.executable, driver, "facet", "analysis",
                               "--name", "analysis.threeaddr", *args, project],
                              text=True, capture_output=True, env=env)
        assert proc.returncode == code, (proc.args, proc.returncode, proc.stdout, proc.stderr)
        return proc

    listing, = json.loads(run().stdout)
    assert listing["callback"]["protocol"] == protocol
    assert listing["callback"]["inputs"] == {"score": "integer"}
    assert listing["callback"]["imports"] == {"threshold": "integer"}
    assert listing["callback"]["name"] == "Accept"
    metadata, binding = listing["directives"]
    assert metadata["name"] == "Metadata" and metadata["params"] == ["Original", "Order"]
    assert binding["target"] == "Accept" and binding["location"]["begin"]["line"] == 2
    assert binding["statement"]["begin"]["line"] == 3

    args = ("--callback", "Accept", "--contract", contract)
    denied = json.loads(run(*args, code=1).stdout)
    assert denied["status"] == "capability_denied" and "value" not in denied
    assert json.loads(run(*args, "--allow-callback-imports").stdout) == {
        "protocol": protocol, "status": "ok", "value": True}
    wrong = json.loads(run("--callback", "accept", "--contract", contract, code=1).stdout)
    assert wrong["status"] == "not_found" and "value" not in wrong
    assert "explicit typed invocation" in run("--run", "--contract", contract, code=1).stderr
    facet.write_text(source.replace("input.score > imports.threshold", "true or os.execute('false')"))
    denied = json.loads(run(*args, "--allow-callback-imports", code=1).stdout)
    assert denied["status"] == "capability_denied" and "value" not in denied
    facet.write_text(source.replace('output = "boolean"', 'output = "string"')
                          .replace("input.score > imports.threshold", r'"\255"'))
    assert "UTF-8" in run(*args, "--allow-callback-imports", code=1).stderr
    facet.write_text(source + (" " * (256 * 1024)))
    assert "source byte limit exceeded" in run(code=1).stderr

print("Dynamo facet callback CLI checks passed")
