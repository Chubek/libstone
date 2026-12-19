"""Check dictionary aliases and operator registration through quoin-ps."""
import subprocess
import sys

program = "/d 2 dict def /a d cvx def d /one false put d /two 0 put a length a {} forall"
result = subprocess.run([sys.argv[1]], input=program, text=True, capture_output=True, timeout=60)
assert (result.returncode, result.stdout, result.stderr) == (0, "2 /one false /two 0\n", ""), (
    result.returncode, result.stdout, result.stderr
)
print("dictionary alias driver passed")
