#!/usr/bin/env python3
"""Exercise the manifest schema through the driver's Valijson bridge."""
import copy
import os
import runpy
import sys
import tomllib

driver_path, validator, manifest = sys.argv[1:]
os.environ["DYNAMO_CONTRACT_VALIDATOR"] = validator
driver = runpy.run_path(driver_path)
validate = driver["validate_schema"]
with open(manifest, "rb") as stream:
    valid = tomllib.load(stream)

def check(doc, expected):
    diagnostics = []
    assert validate(doc, diagnostics) == expected, [d.message for d in diagnostics]

check(valid, True)
for mutate in (
    lambda d: d.update(schema="dynamo.ir/v2"),
    lambda d: d.update(name="Invalid"),
    lambda d: d.update(version="not-semver"),
    lambda d: d["ir"].update(kind="Invalid"),
    lambda d: d["benchmark"].update(enabled="false"),
    lambda d: d["benchmark"].update(unknown_key=True),
    lambda d: d["control_plane"].update(serialisation=["json", "json"]),
    lambda d: d["facets"].pop("analysis"),
):
    candidate = copy.deepcopy(valid)
    mutate(candidate)
    check(candidate, False)

# An unavailable validator cannot turn a manifest into a success.
globals_ = validate.__globals__
finder = globals_["find_contract_validator"]
try:
    globals_["find_contract_validator"] = lambda: None
    check(valid, False)
finally:
    globals_["find_contract_validator"] = finder
print("manifest Valijson tests passed")
