"""Exercise executable scalar stack operands through registered operators."""
import subprocess
import sys

cases = {
    "false cvx 1 cvx copy xcheck exch xcheck": "true true",
    "false cvx true 1 cvx index xcheck": "false true true",
    "false cvx true 2 cvx -1 cvx roll xcheck exch xcheck": "true false",
    "mark cvx false counttomark": "mark false 1",
    "1 mark cvx false cleartomark": "1",
    "mark cvx false cvx ] 0 get xcheck": "true",
}
for source, expected in cases.items():
    result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
    assert (result.returncode, result.stdout, result.stderr) == (0, expected + "\n", ""), (
        source, result.returncode, result.stdout, result.stderr
    )
print("tagged scalar stack driver passed")
