"""Check public CLI options, a detached consumer, and failure atomicity."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

tool = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "out").mkdir()
    (root / "includes").mkdir()
    item = root / "includes/rows.h"
    item.write_text("ROW(answer)\n")
    src = root / "entry.h"
    src.write_text(
        '#define ROW(name) enum { name = 20 };\n'
        '#include <rows.h>\n'
        '#undef ROW\n'
        '#define ROW(name) enum { name ## _again = 22 };\n'
        '#include <rows.h>\n'
        '#undef ROW\n'
        '#include "external.h"\n'
    )
    out = root / "out/standalone.h"
    (out.parent / "external.h").write_text("enum { external = 1 };\n")
    command = [tool, "amalgamate", "-I", root / "includes",
               "--external", "external.h", "-o", out, src]
    subprocess.run(command, check=True, capture_output=True)
    expected = out.read_bytes()
    assert expected.count(b"ROW(answer)") == 2 and b'<rows.h>' not in expected
    consumer = out.parent / "consumer.c"
    consumer.write_text('#include "standalone.h"\n'
                        'int main(void) { return answer + answer_again + external != 43; }\n')
    alias = subprocess.run([tool, "amalgamate", "-I", root / "includes",
                            "--external", "external.h", "-o", item, src],
                           capture_output=True)
    assert alias.returncode == 1 and b"output" in alias.stderr, alias.stderr
    assert item.read_text() == "ROW(answer)\n"
    external = root / "includes/external.h"
    external.write_text("enum { original = 1 };\n")
    blocked = subprocess.run([tool, "amalgamate", "-I", root / "includes",
                              "--external", "external.h", "-o", external, src],
                             capture_output=True)
    assert blocked.returncode == 1 and b"output" in blocked.stderr, blocked.stderr
    assert external.read_text() == "enum { original = 1 };\n"

    item.unlink()
    src.write_text("#include DYNAMIC\n")
    failed = subprocess.run(command, capture_output=True)
    assert failed.returncode == 1 and b"macro-computed" in failed.stderr, failed.stderr
    assert out.read_bytes() == expected
    same_file = subprocess.run([tool, "amalgamate", "-o", src, src], capture_output=True)
    assert same_file.returncode == 2 and src.read_text() == "#include DYNAMIC\n"
    exe = out.parent / "consumer"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11",
                    "-Wall", "-Wextra", "-Werror", str(consumer), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)
