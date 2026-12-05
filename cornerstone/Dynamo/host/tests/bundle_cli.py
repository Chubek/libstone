#!/usr/bin/env python3
"""W08 -- CLI test for `dynamo-bundle` (stdlib only).

Usage: bundle_cli.py /path/to/dynamo-bundle

Drives export --fixture / verify / replay / invalidate, asserts exit codes and
the `--json` machine-readable report, and requires a corrupted bundle to be
refused. Prints PASS=<n>.
"""

import json
import os
import subprocess
import sys
import tempfile

PASS = 0
FAIL = 0


def check(ok, label):
    global PASS, FAIL
    if ok:
        PASS += 1
        print("PASS " + label)
    else:
        FAIL += 1
        print("FAIL " + label)


def run(tool, *args):
    proc = subprocess.run(
        [tool, *args], capture_output=True, text=True, timeout=120
    )
    return proc.returncode, proc.stdout, proc.stderr


def load(path):
    with open(path, "rb") as handle:
        return handle.read()


def main():
    if len(sys.argv) != 2:
        print("usage: bundle_cli.py /path/to/dynamo-bundle")
        return 2
    tool = sys.argv[1]
    if not os.path.isfile(tool):
        print("FAIL the dynamo-bundle binary exists at " + tool)
        print("PASS=0 FAIL=1")
        return 1

    with tempfile.TemporaryDirectory(prefix="dynamo-w08-cli-") as work:
        bundle = os.path.join(work, "bundle.json")
        bundle2 = os.path.join(work, "bundle2.json")
        payload = os.path.join(work, "payload.json")

        # --- export -------------------------------------------------------
        code, out, err = run(tool, "export", "--fixture", bundle)
        check(code == 0, "export --fixture exits 0 [code=%d %s]" % (code, err.strip()))
        check(os.path.isfile(bundle), "export writes the bundle file")
        text = load(bundle)
        check(b'{"artifacts"' in text, "the bundle is canonical JSON (sorted keys)")
        check(b"dynamo.certificate-bundle/v1" in text, "the bundle carries its protocol")
        check(b'"producer"' in text, "the bundle records a producer")

        code2, out2, _ = run(tool, "export", "--fixture", bundle2)
        check(code2 == 0 and load(bundle2) == text,
              "two exports of the same run are byte-identical")

        code, out, err = run(tool, "export", "--fixture", bundle, "--json")
        report = json.loads(out)
        check(code == 0 and report["ok"] is True and report["operation"] == "export",
              "export --json reports ok")
        check(report["artifacts"] == 6 and report["stages"] == 5,
              "export --json counts artifacts and stages")

        # --- verify -------------------------------------------------------
        code, out, err = run(tool, "verify", bundle)
        check(code == 0 and "verified:" in out, "verify accepts the bundle")
        code, out, err = run(tool, "verify", bundle, "--json")
        rep = json.loads(out)
        check(code == 0 and rep["ok"] is True and rep["operation"] == "verify",
              "verify --json is machine readable")
        check(rep["outcomes"]["proved"] == 2 and rep["outcomes"]["sampled"] == 4,
              "verify --json counts the outcome classes")
        check(all(s["outcome"] in ("proved", "sampled") for s in rep["stage_outcomes"]),
              "every stage carries one of the seven outcome spellings")

        # --- replay -------------------------------------------------------
        code, out, err = run(tool, "replay", bundle)
        check(code == 0 and "FULLY-PROVED" in out, "replay re-derives both obligations")
        code, out, err = run(tool, "replay", bundle, "--json")
        rep = json.loads(out)
        check(code == 0 and rep["fully_proved"] is True and rep["ok"] is True,
              "replay --json reports fully_proved")
        check(rep["obligations"] == 2 and rep["proved_obligations"] == 2,
              "replay --json counts re-derived obligations")
        check(all(s["offline"] == "proved" for s in rep["stages"] if s["id"].startswith("rewrite")),
              "the term obligations replay as proved")
        check(all(a["authorized"] for a in rep["artifacts"] if a["proof_required"]),
              "proof artifacts are authorized after replay")

        code, out, err = run(tool, "replay", bundle, "--json", "--no-reexec")
        rep = json.loads(out)
        check(code == 3 and rep["fully_proved"] is False,
              "structural-only replay exits 3 and never claims proof")
        code, out, err = run(tool, "replay", bundle, "--json", "--no-trust")
        check(code == 0, "replay --no-trust still re-executes the witnesses")

        # --- invalidate ---------------------------------------------------
        with open(payload, "w", encoding="utf-8") as handle:
            handle.write('{"semantics":"(add x 7)"}')
        code, out, err = run(tool, "invalidate", bundle, "--edit",
                             "source=" + payload, "--json")
        rep = json.loads(out)
        check(code == 2, "an edit that changes a payload exits 2 [code=%d]" % code)
        check(rep["ok"] is True and rep["operation"] == "invalidate",
              "invalidate --json is machine readable")
        check(rep["invalidated"] == ["certificate", "certificate2", "final",
                                     "source", "target"],
              "exactly the transitive dependents are invalidated")
        check(rep["unchanged"] == ["note"], "the unrelated artifact is untouched")
        check(all(not e["authorized_after"] for e in rep["entries"]
                  if e["name"] in rep["invalidated"]),
              "no invalidated artifact is reported as verified")
        check(all(e["after"] == "unsupported" for e in rep["entries"]
                  if e["name"] in rep["invalidated"]),
              "an invalidated artifact's outcome becomes unsupported")

        with open(payload, "w", encoding="utf-8") as handle:
            handle.write('{"facts":["independent"]}')
        code, out, err = run(tool, "invalidate", bundle, "--edit",
                             "note=" + payload, "--json")
        rep = json.loads(out)
        check(code == 0 and rep["invalidated"] == [],
              "an edit that reproduces the payload invalidates nothing")

        code, out, err = run(tool, "invalidate", bundle)
        check(code == 1 and "usage" in err.lower(),
              "invalidate without --edit is a usage refusal")

        # --- refusal: corrupted bundles -----------------------------------
        truncated = os.path.join(work, "truncated.json")
        with open(truncated, "wb") as handle:
            handle.write(text[: len(text) // 2])
        code, out, err = run(tool, "verify", truncated, "--json")
        rep = json.loads(out)
        check(code == 1 and rep["ok"] is False
              and rep["refusal"]["code"] == "bundle.malformed-json",
              "a truncated bundle is refused with a code")
        code, out, err = run(tool, "replay", truncated)
        check(code == 1 and "bundle.malformed-json" in err,
              "replay refuses a truncated bundle")
        code, out, err = run(tool, "invalidate", truncated, "--edit",
                             "source=" + payload)
        check(code == 1, "invalidate refuses a truncated bundle")

        wrong = os.path.join(work, "wrong-version.json")
        with open(wrong, "wb") as handle:
            handle.write(text.replace(b'"version":1', b'"version":2', 1))
        code, out, err = run(tool, "verify", wrong)
        check(code == 1 and "bundle.unsupported-version" in err,
              "an unsupported bundle version is refused")

        tampered = os.path.join(work, "tampered.json")
        with open(tampered, "wb") as handle:
            handle.write(text.replace(b"(Const 8 1)", b"(Const 8 9)", 1))
        code, out, err = run(tool, "verify", tampered)
        check(code == 1 and "bundle." in err,
              "a tampered payload is refused [code seen in stderr]")

        code, out, err = run(tool, "verify", os.path.join(work, "absent.json"))
        check(code == 1 and "bundle.read" in err, "a missing file is refused")

        code, out, err = run(tool, "bogus")
        check(code == 1 and "usage" in err.lower(), "an unknown subcommand is refused")

    print("PASS=%d FAIL=%d" % (PASS, FAIL))
    return 0 if FAIL == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
