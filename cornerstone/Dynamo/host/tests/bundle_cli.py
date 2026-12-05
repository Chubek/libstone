#!/usr/bin/env python3
"""W08 -- CLI test for `dynamo-bundle` (stdlib only).

Usage: bundle_cli.py /path/to/dynamo-bundle

Drives export --fixture / verify / replay / invalidate, asserts exit codes and
the `--json` machine-readable report, and requires a corrupted bundle to be
refused. Prints PASS=<n>.
"""

import json
import os
import resource
import signal
import subprocess
import sys
import tempfile
import threading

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


def test_publication(tool, directory, bundle, original):
    stale = os.path.join(directory, ".dynamo-publish-STALE1")
    with open(stale, "wb") as handle:
        handle.write(b"abandoned partial bytes")

    def limit_file_size(ignore_signal):
        if ignore_signal:
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
        resource.setrlimit(resource.RLIMIT_FSIZE, (64, 64))

    args = [tool, "export", "--fixture", bundle]
    failed = subprocess.run(args, capture_output=True, preexec_fn=lambda: limit_file_size(True),
                            timeout=120)
    check(failed.returncode == 1 and b"bundle.write" in failed.stderr and
          load(bundle) == original,
          "a partial write error leaves the published bundle byte-exact")
    check(sorted(x for x in os.listdir(directory) if x.startswith(".dynamo-publish-")) ==
          [os.path.basename(stale)], "a handled failure removes only its private file")

    killed = subprocess.run(args, capture_output=True,
                            preexec_fn=lambda: limit_file_size(False), timeout=120)
    check(killed.returncode == -signal.SIGXFSZ and load(bundle) == original,
          "an interrupted writer cannot alter the published bundle")
    check(run(tool, "export", "--fixture", bundle)[0] == 0 and load(bundle) == original,
          "retry after interruption publishes normally despite abandoned files")

    blocked = os.path.join(directory, "blocked-destination")
    os.mkdir(blocked)
    private_before = {n for n in os.listdir(directory) if n.startswith(".dynamo-publish-")}
    code, _, err = run(tool, "export", "--fixture", blocked)
    check(code == 1 and "cannot publish" in err and os.path.isdir(blocked) and
          private_before == {n for n in os.listdir(directory) if n.startswith(".dynamo-publish-")},
          "a failed rename preserves the destination and cleans the writer's file")
    os.rmdir(blocked)
    check(run(tool, "export", "--fixture", blocked)[0] == 0 and load(blocked) == original,
          "retry after a rename failure works")

    competitors = ["concurrent-" + str(i) for i in range(8)]
    expected = {original, *(original.replace(b'"name":"dynamo-bundle"',
                                             ('"name":"' + n + '"').encode())
                             for n in competitors)}
    done = threading.Event()
    observed = []

    def reader():
        while not done.is_set():
            contents = load(bundle)
            if contents not in expected:
                observed.append(contents)
                return

    thread = threading.Thread(target=reader)
    thread.start()
    try:
        writers = [subprocess.Popen([*args, "--producer", n], stdout=subprocess.DEVNULL,
                                    stderr=subprocess.PIPE) for n in competitors]
        results = [p.communicate(timeout=120)[1] for p in writers]
    finally:
        done.set()
        thread.join()
    check(not any(results) and all(p.returncode == 0 for p in writers),
          "all concurrent writers commit or complete independently")
    check(not observed and load(bundle) in expected - {original},
          "readers see only complete committed versions")
    check(run(tool, "replay", bundle)[0] == 0 and load(stale) == b"abandoned partial bytes",
          "the winning bundle replays and stale private files were left alone")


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

        oversized = os.path.join(work, "oversized.json")
        with open(oversized, "wb") as handle:
            handle.truncate((8 << 20) + 1)
        code, out, err = run(tool, "replay", oversized)
        check(code == 1 and "bundle input size limit" in err,
              "oversized files are rejected at the read boundary")

        code, out, err = run(tool, "bogus")
        check(code == 1 and "usage" in err.lower(), "an unknown subcommand is refused")

        test_publication(tool, work, bundle, text)

    print("PASS=%d FAIL=%d" % (PASS, FAIL))
    return 0 if FAIL == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
