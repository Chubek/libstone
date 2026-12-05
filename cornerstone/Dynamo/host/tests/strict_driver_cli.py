#!/usr/bin/env python3
"""CLI acceptance test for user-authored strict schedules through the driver.

Usage:
    python3 strict_driver_cli.py <dynamo_driver> <dynamo-execute-project> <example_dir>

<example_dir> is examples/14-strict-schedule. The test drives the PUBLIC
driver only (`dynamo execute`), so every assertion is about the surface a user
sees:

  * the worked project executes and the report binds each stage to the exact
    artifacts it consumed and published;
  * `--replay` in a separate process re-derives the same verdicts;
  * a mutated intermediate payload, dependency edge, domain and certificate are
    each refused, with nothing published for the dependent stage;
  * a missing schedule and a wrong schema version are refused;
  * the legacy project path (no strict schedule declared) still runs.

Prints PASS=<n> and exits non-zero on the first structural failure.
"""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

PASSED = 0
FAILED = []


def check(cond, what):
    global PASSED
    if cond:
        PASSED += 1
        print("PASS: " + what)
    else:
        FAILED.append(what)
        print("FAIL: " + what)
    return cond


def scratch_root():
    preferred = Path("/mnt/warble/tempdir/opencode")
    base = preferred if preferred.is_dir() else Path(tempfile.gettempdir())
    return Path(tempfile.mkdtemp(prefix="dynamo-strict-cli-", dir=str(base)))


def main(argv):
    if len(argv) != 3:
        print("usage: strict_driver_cli.py <driver> <execute-project> <example_dir>",
              file=sys.stderr)
        return 2
    driver, binary, example = argv[0], argv[1], Path(argv[2])
    driver = str(Path(driver).resolve())
    example = example.resolve()
    examples_root = example.parent
    env = os.environ.copy()
    env["DYNAMO_EXECUTE_BINARY"] = str(Path(binary).resolve())
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    scratch = scratch_root()

    def run(*args, cwd=None):
        return subprocess.run([sys.executable, driver, *args], cwd=cwd or str(scratch),
                              env=env, capture_output=True, text=True, timeout=180)

    def report_of(proc):
        try:
            return json.loads(proc.stdout)
        except Exception:
            return None

    def copy_example(name):
        dest = scratch / name
        shutil.copytree(example, dest)
        return dest

    if not check(example.is_dir(), "example %s exists" % example.name):
        return finish()
    schedule = example / "contracts" / "schedule.json"
    rewrites = example / "contracts" / "rewrites.json"
    if not check(schedule.is_file() and rewrites.is_file(),
                 "example declares contracts/schedule.json and contracts/rewrites.json"):
        return finish()

    # ---- 1. the project checks and executes ------------------------------
    checked = run("check", str(example))
    check(checked.returncode == 0 and "PASS" in checked.stdout,
          "dynamo check accepts the worked project (rc=%d)" % checked.returncode)

    good = run("execute", str(example))
    report = report_of(good)
    if not check(good.returncode == 0 and report is not None,
                 "dynamo execute returns 0 with one JSON report (rc=%d)"
                 % good.returncode):
        print(good.stdout[:1200])
        print(good.stderr[:1200])
        return finish()
    check(report.get("protocol") == "dynamo.facet-execution/v2",
          "report protocol is dynamo.facet-execution/v2")
    check(report.get("mode") == "strict-schedule" and report.get("ok") is True,
          "report mode is strict-schedule and ok is true")
    check(report.get("schedule", {}).get("order") ==
          ["ingest", "transform", "certify", "authorize"],
          "schedule records the dependency order of the four stages")
    stages = {s["id"]: s for s in report.get("stages", [])}
    check([s["id"] for s in report.get("stages", [])] ==
          ["ingest", "transform", "certify", "authorize"],
          "the four stages are reported in execution order")
    check(stages.get("ingest", {}).get("verdict") == "not-required" and
          stages.get("transform", {}).get("verdict") == "not-required" and
          stages.get("certify", {}).get("verdict") == "not-required",
          "non-proof stages are recorded as not-required")
    authorize = stages.get("authorize", {})
    check(authorize.get("verdict") == "proved",
          "the proof stage is recorded as proved")
    evidence = authorize.get("evidence", {})
    check(evidence.get("scheme") == "exhaustive-bitvector" and
          evidence.get("domain") == "w8:x," and evidence.get("authorized") is True,
          "evidence records the exhaustive 8-bit domain and authorization")
    check(authorize.get("obligation", {}).get("id") == "ob-equiv",
          "the proof stage names its obligation")
    check((authorize.get("certificate") or {}).get("artifact") == "certificate",
          "the proof stage names the certificate artifact it consumed")
    check(authorize.get("producer", {}).get("engine", "").startswith("a10::strict::auth::replay"),
          "the proof stage records the replay engine as its producer")

    artifacts = {a["id"]: a for a in report.get("artifacts", [])}
    check(set(artifacts) == {"source", "target", "certificate", "accepted"},
          "the report records exactly the four published artifacts")
    check(artifacts.get("source", {}).get("semantics") == '(Add 8 (Var 8 "x") (Const 8 0))',
          "ingest published the declared add semantics with x and 0 bound")
    check(artifacts.get("target", {}).get("semantics") == '(Var 8 "x")',
          "the rewrite engine published (Var 8 \"x\") as the target")
    check(artifacts.get("accepted", {}).get("proof_authorized") is True and
          artifacts.get("accepted", {}).get("producer") == "authorize",
          "only the replay-authorized artifact is published as proof_authorized")
    accepted_inputs = {i["name"]: i["provenance"]
                       for i in artifacts.get("accepted", {}).get("inputs", [])}
    check(accepted_inputs.get("source") ==
          artifacts.get("source", {}).get("provenance") and
          accepted_inputs.get("target") ==
          artifacts.get("target", {}).get("provenance") and
          accepted_inputs.get("@certificate") ==
          artifacts.get("certificate", {}).get("provenance"),
          "the published artifact's provenance binds all three consumed inputs")
    check(artifacts.get("certificate", {}).get("semantics") is None,
          "a certificate artifact declares no program semantics")

    # Every stage's recorded inputs must name a recorded artifact at the
    # recorded seal; that is the dependency edge the report claims.
    edges_ok = True
    for stage in report.get("stages", []):
        for item in stage.get("inputs", []):
            art = artifacts.get(item["artifact"])
            if art is None or art["provenance"] != item["provenance"]:
                edges_ok = False
    check(edges_ok, "every stage input names a published artifact at its seal")
    check(isinstance(report.get("digest"), str) and report["digest"],
          "the report carries its own integrity checksum")

    # ---- 2. independent replay in a fresh process ------------------------
    record = scratch / "report.json"
    record.write_text(good.stdout, encoding="utf-8")
    replayed = run("execute", "--replay", str(record))
    replay = report_of(replayed)
    check(replayed.returncode == 0 and replay is not None,
          "dynamo execute --replay returns 0 in a separate process (rc=%d)"
          % replayed.returncode)
    if replay:
        check(replay.get("protocol") == "dynamo.facet-execution-replay/v1" and
              replay.get("ok") is True,
              "replay report is dynamo.facet-execution-replay/v1 with ok=true")
        obligations = replay.get("obligations", [])
        check(len(obligations) == 1 and obligations[0]["id"] == "ob-equiv" and
              obligations[0]["verdict"] == "proved" and
              obligations[0]["assignments"] == 256,
              "replay re-derives ob-equiv over all 256 inputs")
        replay_stages = {s["id"]: (s["verdict"], s["checked"])
                         for s in replay.get("stages", [])}
        check(replay_stages.get("authorize") == ("proved", "re-derived") and
              replay_stages.get("ingest") == ("not-required", "re-read"),
              "replay re-derives the proof stage and re-reads the others")

    # ---- 3. mutations, one at a time ----------------------------------
    # (a) an intermediate payload: the certificate is bound to the source as its
    #     target, so it authorizes the wrong pair. The proof stage must refuse
    #     the payload it is actually asked to publish.
    mutated = copy_example("mutated-payload")
    doc = json.loads((mutated / "contracts" / "schedule.json").read_text())
    for stage in doc["stages"]:
        if stage["id"] == "certify":
            stage["params"]["target"] = "source"
    (mutated / "contracts" / "schedule.json").write_text(json.dumps(doc))
    proc = run("execute", str(mutated))
    rep = report_of(proc)
    check(proc.returncode != 0 and rep is not None and rep.get("ok") is False,
          "a certificate bound to the wrong intermediate payload is refused "
          "(rc=%d)" % proc.returncode)
    if rep:
        ids = {a["id"] for a in rep.get("artifacts", [])}
        st = {s["id"]: s for s in rep.get("stages", [])}
        check("accepted" not in ids,
              "nothing is published for the refused proof stage")
        check(st.get("authorize", {}).get("verdict") == "refused" and
              st.get("authorize", {}).get("outputs") == [],
              "the proof stage is refused with no outputs")
        check(st.get("certify", {}).get("verdict") == "not-required" and
              "certificate" in ids,
              "the certificate was still produced (for the wrong pair, which is "
              "why the proof stage refuses)")
        check("rejected" in " ".join(rep.get("diagnostics", [])),
              "the diagnostic records the rejected certificate")

    # (a') a rewrite rule the engine cannot prove sound is refused at the
    #     transformation stage, so nothing downstream is published at all.
    mutated = copy_example("unsound-rule")
    contract = json.loads((mutated / "contracts" / "rewrites.json").read_text())
    for rule in contract["rules"]:
        if rule["name"] == "add_zero":
            rule["replacement"] = "(Add 8 $x (Const 8 1))"
    (mutated / "contracts" / "rewrites.json").write_text(json.dumps(contract))
    proc = run("execute", str(mutated))
    rep = report_of(proc)
    check(proc.returncode != 0 and rep is not None and rep.get("ok") is False,
          "an unprovable rewrite rule is refused (rc=%d)" % proc.returncode)
    if rep:
        st = {s["id"]: s for s in rep.get("stages", [])}
        check({a["id"] for a in rep.get("artifacts", [])} == {"source"} and
              st.get("transform", {}).get("verdict") == "refused",
              "the transformation is refused and only the ingested source exists")

    # (b) a dependency edge: a consumer names an artifact nobody produces.
    mutated = copy_example("mutated-edge")
    doc = json.loads((mutated / "contracts" / "schedule.json").read_text())
    for stage in doc["stages"]:
        if stage["id"] == "transform":
            stage["needs"] = ["missing"]
            stage["input_types"] = {"missing": "program"}
    (mutated / "contracts" / "schedule.json").write_text(json.dumps(doc))
    proc = run("execute", str(mutated))
    rep = report_of(proc)
    diags = " ".join(rep.get("diagnostics", [])) if rep else ""
    check(proc.returncode != 0 and rep is not None and rep.get("ok") is False,
          "a dependency edge to an unproduced artifact is refused (rc=%d)"
          % proc.returncode)
    if rep:
        check(rep.get("stages") == [] and rep.get("artifacts") == [],
              "the graph is refused before any stage runs (nothing published)")
        check("no stage produces" in diags,
              "the diagnostic names the unsatisfied dependency")

    # (c) the certificate edge: the proof stage no longer consumes it.
    mutated = copy_example("mutated-cert-edge")
    doc = json.loads((mutated / "contracts" / "schedule.json").read_text())
    for stage in doc["stages"]:
        if stage["id"] == "authorize":
            stage["needs"] = ["source", "target"]
            stage["input_types"] = {"source": "program", "target": "program"}
    (mutated / "contracts" / "schedule.json").write_text(json.dumps(doc))
    proc = run("execute", str(mutated))
    rep = report_of(proc)
    diags = " ".join(rep.get("diagnostics", [])) if rep else ""
    check(proc.returncode != 0 and rep is not None and rep.get("stages") == [],
          "a proof stage that drops its certificate input is refused "
          "before execution")
    check("certificate" in diags, "the diagnostic names the certificate contract")

    # (d) the domain: a 16-bit obligation cannot cover 8-bit artifacts.
    mutated = copy_example("mutated-domain")
    doc = json.loads((mutated / "contracts" / "schedule.json").read_text())
    for ob in doc["obligations"]:
        ob["width"] = 16
    (mutated / "contracts" / "schedule.json").write_text(json.dumps(doc))
    proc = run("execute", str(mutated))
    rep = report_of(proc)
    check(proc.returncode != 0 and rep is not None and rep.get("ok") is False,
          "a widened obligation domain is refused (rc=%d)" % proc.returncode)
    if rep:
        ids = {a["id"] for a in rep.get("artifacts", [])}
        st = {s["id"]: s for s in rep.get("stages", [])}
        check("accepted" not in ids and "certificate" not in ids,
              "the domain mismatch publishes neither certificate nor target")
        check(st.get("certify", {}).get("verdict") == "refused" and
              st.get("authorize", {}).get("verdict") == "not-run",
              "the certificate stage is refused and the proof stage does not run")
        diags = " ".join(rep.get("diagnostics", []))
        check("domain width" in diags, "the diagnostic names the domain mismatch")

    # (e) the recorded certificate, payload, domain and edge, mutated in the
    #     REPORT: replay must refuse each one without re-running anything.
    base = json.loads(good.stdout)

    def replay_mutation(name, mutate):
        doc = json.loads(json.dumps(base))
        mutate(doc)
        path = scratch / ("report-%s.json" % name)
        path.write_text(json.dumps(doc), encoding="utf-8")
        proc = run("execute", "--replay", str(path))
        rep = report_of(proc)
        return proc, rep

    def find(doc, key, value):
        for item in doc[key]:
            if item["id"] == value:
                return item
        raise AssertionError("no %s %r" % (key, value))

    def mutate_certificate(doc):
        cert = find(doc, "artifacts", "certificate")
        payload = json.loads(cert["payload"])
        payload["replay"]["rhs"] = '(Add 8 (Var 8 "x") (Const 8 1))'
        cert["payload"] = json.dumps(payload, separators=(",", ":"))

    def mutate_payload(doc):
        src = find(doc, "artifacts", "source")
        payload = json.loads(src["payload"])
        payload["semantics"] = '(Xor 8 (Var 8 "x") (Const 8 0))'
        src["payload"] = json.dumps(payload, separators=(",", ":"))

    def mutate_edge(doc):
        target = find(doc, "artifacts", "target")
        target["inputs"][0]["provenance"] = target["inputs"][0]["provenance"] + 1

    def mutate_domain(doc):
        doc["obligations"][0]["width"] = 16

    def mutate_verdict(doc):
        find(doc, "stages", "ingest")["verdict"] = "proved"

    for name, mutate in (("certificate", mutate_certificate),
                         ("payload", mutate_payload),
                         ("edge", mutate_edge),
                         ("domain", mutate_domain),
                         ("verdict", mutate_verdict)):
        proc, rep = replay_mutation(name, mutate)
        check(proc.returncode != 0 and rep is not None and rep.get("ok") is False,
              "replay refuses an altered %s (rc=%d)" % (name, proc.returncode))

    # An untruncated-but-incomplete report: drop the obligation list.
    doc = json.loads(json.dumps(base))
    doc["obligations"] = []
    path = scratch / "report-incomplete.json"
    path.write_text(json.dumps(doc), encoding="utf-8")
    proc = run("execute", "--replay", str(path))
    rep = report_of(proc)
    check(proc.returncode != 0 and rep is not None and rep.get("ok") is False,
          "replay refuses an incomplete report (obligation list removed)")

    # ---- 4. missing schedule and wrong schema version --------------------
    missing = run("execute", str(example), "--schedule", str(scratch / "absent.json"))
    rep = report_of(missing)
    check(missing.returncode != 0 and rep is not None and rep.get("ok") is False,
          "a missing schedule file is refused (rc=%d)" % missing.returncode)
    check("cannot read schedule" in " ".join(rep.get("diagnostics", [])) if rep else False,
          "the diagnostic names the unreadable schedule")

    for label, mutate, needle in (
            ("version", lambda d: d.update({"version": "2.0.0"}),
             "unsupported pipeline version"),
            ("protocol", lambda d: d.update({"protocol": "dynamo.pipeline-strict/v2"}),
             "unsupported pipeline protocol")):
        doc = json.loads(schedule.read_text())
        mutate(doc)
        path = scratch / ("schedule-%s.json" % label)
        path.write_text(json.dumps(doc), encoding="utf-8")
        proc = run("execute", str(example), "--schedule", str(path))
        rep = report_of(proc)
        diags = " ".join(rep.get("diagnostics", [])) if rep else ""
        check(proc.returncode != 0 and rep is not None and rep.get("ok") is False and
              rep.get("stages") == [],
              "a wrong schedule %s is refused before execution" % label)
        check(needle in diags, "the diagnostic names the unsupported %s" % label)

    # A stage with an adapter no engine backs is refused before execution.
    doc = json.loads(schedule.read_text())
    doc["stages"][1]["adapter"] = "analysis.facts"
    path = scratch / "schedule-adapter.json"
    path.write_text(json.dumps(doc), encoding="utf-8")
    proc = run("execute", str(example), "--schedule", str(path))
    rep = report_of(proc)
    diags = " ".join(rep.get("diagnostics", [])) if rep else ""
    check(proc.returncode != 0 and rep is not None and rep.get("stages") == [] and
          "unknown adapter 'analysis.facts'" in diags,
          "a stage with no backing adapter is refused before execution")

    # An explicit --schedule wins over the declared one.
    explicit = run("execute", str(example), "--schedule", str(schedule))
    rep = report_of(explicit)
    check(explicit.returncode == 0 and rep is not None and
          rep.get("schedule", {}).get("path") == str(schedule),
          "an explicit --schedule selects the document it names")
    check(report is not None and
          report.get("schedule", {}).get("path", "").endswith("contracts/schedule.json"),
          "without --schedule the project's single declared schedule is discovered")

    # Two declared strict schedules are ambiguous: refuse, never pick one.
    mutated = copy_example("ambiguous")
    shutil.copyfile(mutated / "contracts" / "schedule.json",
                    mutated / "contracts" / "second-schedule.json")
    proc = run("execute", str(mutated))
    rep = report_of(proc)
    diags = " ".join(rep.get("diagnostics", [])) if rep else ""
    check(proc.returncode != 0 and rep is not None and rep.get("stages") == [] and
          "refusing to choose one" in diags,
          "two declared schedules are refused as ambiguous before execution")

    # ---- 5. the legacy path still runs -----------------------------------
    forge = examples_root / "11-forge-facets"
    if forge.is_dir():
        legacy = run("execute", str(forge),
                     "--aux", str(examples_root / "10-forge-ir"),
                     "--aux", str(examples_root / "12-forge-lowering"),
                     "--primary", "forge", "--seed-op", "add",
                     "--bind", "a=x", "--bind", "b=0")
        rep = report_of(legacy)
        check(legacy.returncode == 0 and rep is not None and
              rep.get("protocol") == "dynamo.facet-execution/v1" and
              rep.get("ok") is True,
              "a project without a strict schedule keeps the legacy v1 path "
              "(rc=%d)" % legacy.returncode)
        check(rep is not None and "strict_replay" not in rep,
              "the legacy report shape is unchanged")
    else:
        check(False, "examples/11-forge-facets is available for the legacy check")

    return finish()


def finish():
    print("PASS=%d" % PASSED)
    if FAILED:
        print("FAILED=%d" % len(FAILED))
        for what in FAILED:
            print("  - " + what)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
