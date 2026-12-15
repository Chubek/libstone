"""Exercise numeric operators with the VM's actual executable scalar views."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
names = ("abs", "add", "sub", "mul", "div", "idiv", "mod", "neg",
         "ceiling", "floor", "round", "truncate", "cvi", "cvr", "exp",
         "ln", "log", "sqrt", "sin", "cos", "atan")
with tempfile.TemporaryDirectory(prefix="ps-numeric-scalar-", dir="/tmp/opencode") as tmp:
    assertions = Path(tmp) / "assertions.lua"
    vm_source = (root / "Runtime/vm.lua").read_text()
    generic = (root / "tests/numeric-scalar-check.lua").read_text()
    # Adapt the generic wrapper factory and unwrap function to the real VM.
    generic = generic.replace(
        'if type(x) == "table" and x.wrapped then return x.value end\n  return x',
        'return scalar_vm.scalar_value(x)')
    generic = generic.replace(
        '{wrapped = true, value = c[1]}',
        'scalar_vm.scalar_with_executable(c[1], true)')
    generic = generic.replace(
        '{wrapped = true, value = b}',
        'scalar_vm.scalar_with_executable(b, true)')
    generic = generic.replace(
        '{wrapped = true, value = false}',
        'scalar_vm.scalar_with_executable(false, true)')
    generic = generic.replace(
        '{wrapped = true, value = d[1]}',
        'scalar_vm.scalar_with_executable(d[1], true)')
    generic = generic.replace(
        '{wrapped = true, value = d[2]}',
        'scalar_vm.scalar_with_executable(d[2], true)')
    assertions.write_text("local new = (function()\n" + vm_source +
                          "\nend)()\nlocal scalar_vm = new(100)\n" + generic)
    for name in names:
        subprocess.run([sys.argv[1], name, str(root / "Commands" / (name + ".lua")),
                        str(assertions)], check=True)
