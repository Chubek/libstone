#!/usr/bin/env python3
"""Compile a SemaSynth profile and check two tasks through the generated CLI."""
import hashlib
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

from semsyn import render_profile, sygus_lines


ROOT = Path(__file__).resolve().parent
TASKS = ("odd-add", "some-sub")


def run(*args, reject=None, env=None):
    command = [str(arg) for arg in args]
    print(f"+ {shlex.join(command)}", flush=True)
    result = subprocess.run(command, capture_output=True, text=True, timeout=180, env=env)
    if reject is not None:
        assert result.returncode != 0 and reject in result.stderr, result
        print(result.stderr.strip())
    elif result.returncode != 0:
        raise RuntimeError(f"{result.stdout}{result.stderr}")
    elif result.stdout:
        print(result.stdout, end="")
    return result.stdout


def generate(yass, work, mode):
    grammar = (ROOT / "grammar.sl.in").read_text()
    concrete = grammar.replace("@WORD@", "(_ BitVec 2)")
    specs = {task: (ROOT / f"{task}.spec.sl").read_text() for task in TASKS}
    for task, spec in specs.items():
        (work / f"{task}.sl").write_text(concrete + spec)

    profile = work / "SemaSynth.yass"
    bundle = work / "generator"
    expanding = mode != "plain"
    requirements = (ROOT / "trusted.requires").read_text() if mode == "trusted" else ""
    seed = (grammar if expanding else concrete) + specs[TASKS[0]]
    body = requirements + ("expand ccamr\n" if expanding else "") + "\n".join(sygus_lines(seed))
    profile.write_text(render_profile(body, limit=256))

    flags = ["--ccamr-profile", ROOT / "expand.lua"] if expanding else []
    if mode == "trusted":
        flags.extend(["--pipeline", ROOT / "TracePipeline.tly"])
        denied = work / "native-denied"
        run(yass, "generate", profile, denied, *flags, reject="TILLY_ALLOW_NATIVE_KERNELS",
            env=dict(os.environ, TILLY_ALLOW_NATIVE_KERNELS="0"))
        assert not denied.exists()
    run(yass, "generate", profile, bundle, *flags)
    frozen_body = requirements + "\n".join(sygus_lines(concrete + specs[TASKS[0]]))
    frozen = render_profile(frozen_body, limit=256)
    assert (bundle / "profile.yass").read_text() == frozen
    generator = bundle / "SemaSynth"
    if requirements:
        assert run(generator, "requirements") == requirements
    return generator


def check(yass, work, mode):
    generator = generate(yass, work, mode)
    plan = (generator.parent / "plan.hgp").read_bytes()
    assert plan.startswith(b"HGP1;")
    plan_digest = hashlib.sha256(plan).hexdigest() + "\n"
    candidates = []
    for task in TASKS:
        query = work / f"{task}.sl"
        proof = work / task
        run(generator, "synthesize", query, proof)
        run(generator, "replay", query, proof)
        assert (proof / "plan.sha256").read_text() == plan_digest
        assert (proof / "candidate.fsp").read_bytes().startswith(b"FSP1;")
        candidate = (proof / "candidate.txt").read_text()
        assert [line.partition(":")[0] for line in candidate.splitlines()] == ["next", "exec"]
        print(f"{task}:\n{candidate}", end="")
        candidates.append(candidate)
    assert all(first != second for first, second in
               zip(candidates[0].splitlines(), candidates[1].splitlines()))

    odd_query = work / "odd-add.sl"
    source = odd_query.read_text()
    substituted = work / "substituted.sl"
    substituted.write_text(source.replace("(bvxor Left Delta)", "(bvand Left Delta)"))
    wrong = work / "wrong.sl"
    # 3 + 1 wraps to 0 on an accepting trace, so returning 1 is inconsistent.
    wrong.write_text(source.replace("(check-synth)",
                                    "(constraint (= (exec #b11 #b11 #b01) #b01))\n(check-synth)"))
    for query, error in ((substituted, "differs from frozen plan"),
                         (wrong, "no checked joint candidate")):
        rejected = work / query.stem
        run(generator, "synthesize", query, rejected, reject=error)
        assert not rejected.exists()

    swapped = work / "swapped-proof"
    shutil.copytree(work / "odd-add", swapped)
    for artifact in ("evidence.hge", "candidate.fsp"):
        shutil.copyfile(work / "some-sub" / artifact, swapped / artifact)
    run(generator, "replay", odd_query, swapped, reject="Henpeck replay rejected")
    print(f"SemaSynth checks passed: {work}")


if __name__ == "__main__":
    yass, out, mode = sys.argv[1:]
    output = Path(out).resolve()
    output.mkdir(parents=True, exist_ok=True)
    workspace = Path(tempfile.mkdtemp(prefix=f"semasynth-{mode}-", dir=output))
    check(Path(yass).resolve(), workspace, mode)
