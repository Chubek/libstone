"""Exercise registration, conversion and graphics-state restoration."""
import subprocess
import sys

source = """
{ 0.5 mul } setblackgeneration
gsave { pop 0 } setblackgeneration grestore
0.2 0.2 0.2 setrgbcolor currentcmykcolor
"""
result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
assert (result.returncode, result.stdout, result.stderr) == (
    0, "0.0 0.0 0.0 0.4\n", ""
), (result.returncode, result.stdout, result.stderr)
print("setblackgeneration driver passed")
