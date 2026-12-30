import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()
source = pathlib.Path(sys.argv[2]).resolve()
def run(*args, expected=0):
    proc = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
    assert proc.returncode == expected, (args, proc.returncode, proc.stdout, proc.stderr)
    return proc.stdout
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    inp = source / "examples/justify.press"
    evidence = root / "proof"
    assert "ratio=1" in run("pack", "inline", 100, inp, evidence)
    assert "CHECKED" in run("verify", "inline", 100, inp, evidence)
    run("pack", "inline", 100, inp, evidence, expected=1)
    run("verify", "inline", 101, inp, evidence, expected=1)
    path = evidence / "proof.press"
    path.write_bytes(path.read_bytes() + b"x")
    run("verify", "inline", 100, inp, evidence, expected=1)
    run("pack", "inline", 70, inp, expected=3)
    flow = root / "flow"
    inp2 = root / "flow.press"
    inp2.write_text("box A 6 4 1\nglue 1 1 1 0\nbox B 6 4 1\nglue 1 1 1 0\nbox C 6 4 1\n")
    assert "fragments=2" in run("flow", "inline", 13, inp2, flow)
    assert "CHECKED" in run("verify-flow", "inline", 13, inp2, flow)
    assert "17 HOL" in run("check-theories", source / "theories")
    inp2.write_text("glue 1 2 3 9\n")
    run("pack", "inline", 13, inp2, expected=1)
print("CLI: proof publication, pinning, malformed evidence, rejection, and flow replay passed")
