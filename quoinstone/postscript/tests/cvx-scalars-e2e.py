"""Executable scalar regressions; pass the path to the built quoin-ps.

When Ghostscript is installed, check the same programs against it too. Each
program leaves only simple printable values on the operand stack.
"""
import shutil
import subprocess
import sys

cli = sys.argv[1]
gs = shutil.which("gs")
cases = [
    ("integer arithmetic", "12 cvx 3 add", "15"),
    ("real arithmetic", "1.5 cvx 2 add", "3.5"),
    ("true conditional", "true cvx { 42 } if", "42"),
    ("false conditional", "false cvx { 42 } if 7", "7"),
    ("dup preserves attribute", "12 cvx dup xcheck exch xcheck", "true true"),
    ("dup does not mutate original", "12 dup cvx xcheck exch xcheck", "true false"),
    ("array retains attribute", "1 array dup 0 12 cvx put 0 get xcheck", "true"),
    ("array retains false", "1 array dup 0 false cvx put 0 get { 42 } if 7", "7"),
    ("numeric equality", "12 cvx 12 eq 12 12 cvx eq 12 cvx 13 eq", "true true false"),
    ("boolean equality", "false cvx false eq true cvx false eq", "true false"),
    ("null equality", "null cvx null eq", "true"),
    ("dictionary numeric keys", "4 dict dup 12 cvx 77 put 12 get", "77"),
    ("dictionary boolean keys", "4 dict dup false cvx 88 put false get", "88"),
    ("dictionary reverse key", "4 dict dup 12 77 put 12 cvx get", "77"),
    ("mark stack operations", "1 mark cvx 2 3 counttomark cleartomark", "1"),
    ("mark count", "mark cvx 2 3 counttomark", "mark 2 3 2"),
    ("print values", "12 cvx true cvx false cvx null cvx mark cvx", "12 true false null mark"),
    ("attribute and literal conversion",
     "12 cvx dup xcheck exch cvlit xcheck true cvx cvlit xcheck null cvx cvlit xcheck",
     "true false false false"),
    ("sentinel attributes", "false cvx xcheck null cvx xcheck mark cvx xcheck",
     "true true true"),
    ("literal then executable", "12 cvx cvlit cvx xcheck", "true"),
]

failures = []
for label, source, expected in cases:
    result = subprocess.run([cli], input=source, text=True, capture_output=True)
    if (result.returncode, result.stdout, result.stderr) != (0, expected + "\n", ""):
        failures.append((label, "quoin-ps", result.returncode, result.stdout, result.stderr, expected))
    if gs:
        # == prints one object per line, bottom first; normalize mark spelling.
        program = source + "\ncount array astore { == } forall\nquit\n"
        result = subprocess.run([gs, "-q", "-dNODISPLAY", "-dBATCH", "-"], input=program,
                                text=True, capture_output=True)
        actual = " ".join(result.stdout.split()).replace("-mark-", "mark")
        if result.returncode != 0 or actual != expected:
            failures.append((label, "Ghostscript", result.returncode, result.stdout, result.stderr, expected))

if failures:
    for failure in failures:
        print(repr(failure), file=sys.stderr)
    sys.exit(1)
print(f"{len(cases)} executable-scalar cases passed" +
      (" with Ghostscript" if gs else " (Ghostscript unavailable)"))
