import subprocess
import sys


def run(executable, args, source):
    return subprocess.run([executable, "-f", "text", "-o", "-", *args, "-"],
                          input=source, text=True, capture_output=True)


for executable in sys.argv[1:3]:
    result = run(executable, ["--trusted-qmr", "--qmr-var", "name=Ada"],
                 "Hello {{ data.name }}")
    assert result.returncode == 0 and "Hello Ada" in result.stdout, result.stderr
    result = run(executable, [], "{{ data.name }}")
    assert result.returncode == 0 and "data.name" in result.stdout, result.stderr
    result = run(executable, ["--qmr-var", "name=Ada"], "Hello")
    assert result.returncode != 0 and "requires --trusted-qmr" in result.stderr
    result = run(executable, ["--trusted-qmr"], "{{ data.missing.field }}")
    assert result.returncode != 0 and "<command-line-template>" in result.stderr
    result = run(executable, ["--trusted-qmr"], "{% include 'secret' %}")
    assert result.returncode != 0 and "no include resolver" in result.stderr
    result = run(executable, ["--trusted-qmr", "--qmr-var", "x=a",
                              "--qmr-var", "x=b"], "Hello")
    assert result.returncode != 0 and "duplicate" in result.stderr

result = run(sys.argv[3], ["--trusted-qmr"], "Hello")
assert result.returncode != 0 and "no QMR adapter" in result.stderr
