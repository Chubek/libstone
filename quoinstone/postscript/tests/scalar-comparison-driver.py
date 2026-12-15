"""Exercise executable scalars through registered comparison and bitwise operators."""
import subprocess
import sys

cases = {
    "true cvx false cvx and true cvx false or true cvx false xor": "false true true",
    "0 cvx not 12 cvx 10 cvx and 12 cvx 10 or 12 cvx 10 xor": "-1 8 14 6",
    "7 cvx 3 cvx bitshift 142 cvx -3 cvx bitshift": "56 17",
    "7 cvx 7.0 eq false cvx false eq null cvx null eq": "true true true",
    "mark cvx mark eq null cvx mark ne": "true true",
    "2 cvx 3 lt 2 cvx 2 le 3 cvx 2 gt 2 cvx 2 ge": "true true true true",
    "/dup load dup cvlit eq": "true",
}
for source, expected in cases.items():
    result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
    assert (result.returncode, result.stdout, result.stderr) == (0, expected + "\n", ""), (
        source, result.returncode, result.stdout, result.stderr
    )
print("scalar comparison driver passed")
