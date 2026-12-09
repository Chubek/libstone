"""Hermetic real-solver checks. No shell, network, or Python solver package."""
import re
import subprocess
import sys

probe, z3, cvc5 = sys.argv[1:]


def run(command, data=None):
    return subprocess.run(command, input=data, text=True, capture_output=True,
                          timeout=12, check=True).stdout


def read_value(result, name):
    atom = r"(true|false|#x[0-9a-fA-F]+|#b[01]+|\(_ bv[0-9]+ 64\))"
    value = re.search(r"\(" + re.escape(name) + r"\s+" + atom + r"\)", result)
    if value is None:
        raise AssertionError(f"unreadable solver binding for {name}: {result}")
    token = value[1]
    if token == "true" or token == "false":
        return "b " + str(int(token == "true"))
    if token.startswith("#x"):
        bits = int(token[2:], 16)
    elif token.startswith("#b"):
        bits = int(token[2:], 2)
    else:
        bits = int(token.split()[1][2:])
    return "i " + str(bits - (1 << 64) if bits >= (1 << 63) else bits)


def solve(script, names):
    with subprocess.Popen([z3, "-in", "-T:5"], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as solver:
        solver.stdin.write(script)
        solver.stdin.flush()
        status = solver.stdout.readline().strip()
        if status not in {"sat", "unsat", "unknown"}:
            raise AssertionError(f"unexpected Z3 response: {status!r}")
        model = []
        if status == "sat" and names:
            solver.stdin.write("(get-value (" + " ".join(names) + "))\n")
            solver.stdin.flush()
            # Z3 uses several lines for a model containing multiple values.
            result = solver.stdout.readline().strip()
            while result and result.count("(") > result.count(")"):
                line = solver.stdout.readline()
                if not line:
                    raise AssertionError("Z3 ended before completing get-value")
                result += " " + line.strip()
            model = [read_value(result, name) for name in names]
        solver.stdin.write("(exit)\n")
        solver.stdin.flush()
        if solver.wait(timeout=6):
            raise AssertionError("Z3 exited unsuccessfully")
    return " ".join([status] + model)


with subprocess.Popen([probe, "symbolic"], text=True, stdin=subprocess.PIPE,
                      stdout=subprocess.PIPE) as client:
    while True:
        line = client.stdout.readline().strip()
        if line == "OK":
            break
        if not (line == "QUERY" or line.startswith("QUERY ")):
            raise AssertionError(f"unexpected integration driver response: {line!r}")
        script = []
        for source in client.stdout:
            if source.strip() == "END_QUERY":
                break
            script.append(source)
        answer = solve("".join(script), line.split()[1:])
        client.stdin.write(answer + "\n")
        client.stdin.flush()
    if client.wait(timeout=6):
        raise AssertionError("CEGIS/refinement integration driver failed")

for scenario in ["positive", "lazy"]:
    problem = run([probe, scenario, "export"])
    solution = run([cvc5, "--lang=sygus2", "--tlimit=8000"], problem)
    assert "define-fun target" in solution, solution
    run([probe, scenario, "import"], solution)

# The legacy integer answer exists; the only checked term overflows instead.
legacy = run([probe, "overflow", "math"])
assert "define-fun target" in run([cvc5, "--lang=sygus2", "--tlimit=8000"], legacy)
checked = run([probe, "overflow", "export"])
status = run([cvc5, "--lang=sygus2", "--tlimit=8000"], checked).strip()
assert status in {"infeasible", "fail"}, status
# Some cvc5 versions report generic "fail". Independently prove the
# one permitted program cannot satisfy the packed equality.
prelude = checked.split("(synth-fun target", 1)[0].replace("(set-logic BV)", "(set-logic QF_BV)")
top = "#b10" + "1" * 63
one = "#b1" + "0" * 63 + "1"
mismatch = f"(assert (= (ls_sub (ls_add {top} {one}) {one}) {top}))\n(check-sat)\n"
assert run([z3, "-in", "-T:5"], prelude + mismatch).strip() == "unsat"
print("Real Z3 witnesses and Boolean CEGIS; cvc5 checked/lazy/overflow round trips passed")
