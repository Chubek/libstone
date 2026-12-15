"""Verify registration and state interactions through the public driver."""
import subprocess
import sys

source = """
10 20 moveto
[3 5] -1 setdash
2 setlinecap 1 setlinejoin 4 setmiterlimit
gstate /saved exch def
99 99 lineto 0 setlinecap [7] 0 setdash
saved setgstate
currentpoint currentlinecap currentlinejoin currentmiterlimit
currentdash exch 0 get exch
"""
result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
assert (result.returncode, result.stdout, result.stderr) == (
    0, "10.0 20.0 2 1 4 3 -1\n", ""
), (result.returncode, result.stdout, result.stderr)
print("graphics state driver passed")
