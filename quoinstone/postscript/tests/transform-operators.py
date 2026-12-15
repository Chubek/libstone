"""Exercise transform overloads against the CCAMR operator checker."""
from pathlib import Path
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
checker = Path(sys.argv[1]).resolve()
coordinate = {
    "transform": (1, 2, 18, 29, False),
    "dtransform": (1, 2, 8, 9, False),
    "itransform": (18, 29, 1, 2, True),
    "idtransform": (8, 9, 1, 2, True),
}
make = {
    "translate": ("{1,0,0,1,2,3}", "{2,1,3,4,23,34}", False),
    "scale": ("{2,0,0,3,0,0}", "{4,2,9,12,10,20}", False),
    "rotate": ("{0,1,-1,0,0,0}", "{3,4,-2,-1,10,20}", True),
}
with tempfile.TemporaryDirectory(dir="/tmp/opencode") as tmp:
    for name, (x, y, a, b, inverse) in coordinate.items():
        prefix = (f"local inputx, inputy, resultx, resulty = {x}, {y}, {a}, {b}\n"
                  f"local inverse = {str(inverse).lower()}\n")
        assertions = Path(tmp) / (name + ".lua")
        assertions.write_text(prefix + (project / "tests/coordinate-transform-check.lua").read_text())
        subprocess.run([checker, name, project / "Commands" / (name + ".lua"),
                        assertions], check=True)
    # Ensure this checker rejects an incorrect result, rather than only parsing.
    bad = Path(tmp) / "wrong.lua"
    bad.write_text("local inputx, inputy, resultx, resulty = 1, 2, 999, 29\n"
                   "local inverse = false\n" +
                   (project / "tests/coordinate-transform-check.lua").read_text())
    failed = subprocess.run([checker, "transform", project / "Commands/transform.lua", bad],
                            capture_output=True)
    assert failed.returncode != 0, "checker accepted an incorrect result"
    for name, (matrix, ctm, rotation) in make.items():
        prefix = (f"local expected_matrix, expected_ctm = {matrix}, {ctm}\n"
                  f"local rotation = {str(rotation).lower()}\n")
        assertions = Path(tmp) / (name + ".lua")
        assertions.write_text(prefix + (project / "tests/make-transform-check.lua").read_text())
        subprocess.run([checker, name, project / "Commands" / (name + ".lua"),
                        assertions], check=True)
