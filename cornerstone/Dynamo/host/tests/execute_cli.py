#!/usr/bin/env python3
"""CLI acceptance test for the `dynamo execute` driver verb.

Usage:
    python3 execute_cli.py <dynamo_driver> <dynamo_execute_project_binary> <examples_root>

Runs the Forge facet project (examples/11-forge-facets) through the public
driver with the two sibling projects as auxiliary roots, and checks:
  * return code 0;
  * the report protocol dynamo.facet-execution/v1 and ok=true;
  * all six declared stages completed;
  * the proof/synthesis/lowering artifacts are marked verified, and the
    report distinguishes ground facts from proof-grade results;
  * a project that cannot execute returns non-zero (fail-closed).

The parity of the underlying stage verdicts is covered by orchestration_test;
this test only exercises the public driver surface.
"""

import json
import os
import subprocess
import sys

failures = 0


def check(cond, what):
    global failures
    if cond:
        print("PASS: " + what)
    else:
        print("FAIL: " + what)
        failures += 1


def main(argv):
    if len(argv) != 3:
        print("usage: execute_cli.py <dynamo_driver> <tool> <examples_root>",
              file=sys.stderr)
        return 2

    driver, binary, examples = argv
    root = os.path.join(examples, "11-forge-facets")
    aux10 = os.path.join(examples, "10-forge-ir")
    aux12 = os.path.join(examples, "12-forge-lowering")

    env = os.environ.copy()
    env["DYNAMO_EXECUTE_BINARY"] = binary

    proc = subprocess.run(
        [sys.executable, driver, "execute", root,
         "--aux", aux10, "--aux", aux12, "--primary", "forge",
         "--seed-op", "add", "--bind", "a=x", "--bind", "b=0"],
        env=env, capture_output=True, text=True,
    )
    check(proc.returncode == 0,
          "dynamo execute returns 0 on the Forge facet project (rc=%d)"
          % proc.returncode)

    report = None
    try:
        report = json.loads(proc.stdout)
    except Exception:
        pass
    check(report is not None, "stdout is a single JSON report")
    if report is None:
        print(proc.stdout[:800])
        print(proc.stderr[:800])
        return 1

    check(report.get("protocol") == "dynamo.facet-execution/v1",
          "report protocol is dynamo.facet-execution/v1")
    check(report.get("ok") is True, "the project executed (ok=true)")

    stages = report.get("stages", [])
    ids = [s.get("id") for s in stages]
    check(ids == ["ingest", "analyze", "rewrite", "prove", "synthesize", "lower"],
          "all six declared stages ran in order: %s" % (ids,))
    check(all(s.get("status") == "ok" for s in stages),
          "every stage reports status ok")

    by_id = {s.get("id"): s for s in stages}
    arts = {a.get("id"): a for a in report.get("artifacts", [])}

    proof_art = arts.get(by_id.get("prove", {}).get("artifacts", [""])[0])
    check(proof_art is not None and proof_art.get("verified") is True,
          "the proof stage produced a verified artifact")
    check("canonical" in (by_id.get("prove", {}).get("detail") or "").lower(),
          "the proof detail names its basis (sound canonicalization, not a bare boolean)")

    syn_art = arts.get(by_id.get("synthesize", {}).get("artifacts", [""])[0])
    check(syn_art is not None and syn_art.get("verified") is True,
          "the synthesis candidate is independently verified")

    low_art = arts.get(by_id.get("lower", {}).get("artifacts", [""])[0])
    check(low_art is not None and low_art.get("verified") is True,
          "the lowering chain is verified")

    # Fail-closed: a directory that is not a Dynamo project must not "succeed".
    proc2 = subprocess.run(
        [sys.executable, driver, "execute", os.path.join(examples, "DOES_NOT_EXIST")],
        env=env, capture_output=True, text=True,
    )
    check(proc2.returncode != 0,
          "dynamo execute returns non-zero for a missing project (rc=%d)"
          % proc2.returncode)

    print("ALL PASS" if failures == 0 else "SOME FAILURES")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
