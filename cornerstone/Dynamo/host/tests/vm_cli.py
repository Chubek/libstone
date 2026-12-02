"""Check that both VM examples are inspectable through the public driver."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile


def check_profile(driver, example, output, kind, expected):
    def run(*args, status=0):
        proc = subprocess.run([driver, *args, example], cwd=output.parent,
                              capture_output=True, text=True, timeout=15)
        assert proc.returncode == status, proc
        return proc

    assert "PASS" in run("check").stdout
    facets = json.loads(run("facet", "analysis").stdout)
    assert len(facets) == 1 and facets[0]["form"] == kind, facets
    reference = Path(run("doc", "--output-dir", output).stdout.strip())
    assert reference.parent == output
    markdown = reference.read_text(encoding="utf-8")
    for value in expected:
        assert value in markdown, markdown
    assert str(example) not in markdown
    assert "C11 emission supports only the linear IR kind" in run("build", status=1).stderr


if __name__ == "__main__":
    driver, stack, registers = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-vm-") as temp:
        out = Path(temp) / "reference"
        check_profile(driver, stack, out, "stack_vm",
                      ("## Stack VM profile", "StackVM.Value", "`iadd`: pop 2, push 1",
                       "`0x11` `leb128`", "stack_depth_consistency"))
        check_profile(driver, registers, out, "register_vm",
                      ("## Register VM profile", "RegVM.Reg", "Declared register count: 256",
                       "MemorySSA", "register_aliases", "direct_branch_targets"))
