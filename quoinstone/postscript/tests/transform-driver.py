"""Verify bundled registration and composed transformations through the driver."""
import math
import subprocess
import sys

program = ("10 20 translate 2 3 scale "
           "1 2 transform 12 26 itransform "
           "2 3 dtransform 4 9 idtransform "
           "90 matrix rotate 1 0 3 -1 roll transform\n")
result = subprocess.run([sys.argv[1]], input=program, text=True,
                        capture_output=True, check=True)
actual = [float(item) for item in result.stdout.split()]
expected = [12, 26, 1, 2, 4, 9, 2, 3, 0, 1]
assert len(actual) == len(expected), result.stdout
assert all(math.isclose(a, b, abs_tol=1e-10) for a, b in zip(actual, expected)), actual
