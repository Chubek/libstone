"""Exercise attribute operators through the registered interpreter."""
import subprocess
import sys

cases = {
    "false xcheck /abc xcheck {1} xcheck": "false false true",
    "{1} dup cvlit xcheck exch xcheck": "false true",
    "/dup load dup xcheck exch cvlit xcheck": "true false",
    "42 cvx dup xcheck exch cvlit xcheck": "true false",
    "false cvx exec xcheck": "true",
    "/a 17 cvx def a xcheck": "true",
    "[42 cvx] cvx exec xcheck": "true",
}
for source, expected in cases.items():
    result = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
    assert (result.returncode, result.stdout, result.stderr) == (0, expected + "\n", ""), (
        source, result.returncode, result.stdout, result.stderr
    )
print("executable attribute driver passed")
