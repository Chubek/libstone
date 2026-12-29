import os
import pathlib
import subprocess
import sys
import tempfile
from am8sdk.replgen import ReplSpec
spec = ReplSpec("G", "Console", "replgen/ccamr.hpp", "replgen::make_lua", 'quoted"prompt')
for bad in ("../escape", "/absolute", "foo>\nbar"):
    try:
        ReplSpec("G", "Console", bad, "replgen::make_lua").source()
        raise AssertionError("invalid header accepted")
    except ValueError:
        pass
with tempfile.TemporaryDirectory() as work:
    path = pathlib.Path(work)/"G.am8"
    path.write_text(spec.source())
    subprocess.run([os.path.abspath(sys.argv[1]), "--cli", str(path)], check=True)
    result = path.with_suffix(".cpp").read_text()
    assert 'namespace Console' in result and 'quoted\\"prompt' in result
    bad = ReplSpec("G","Console","replgen/ccamr.hpp","replgen::make_lua").source().replace("replgen::make_lua","foo;bar")
    # malformed factory is independently rejected by the compiler.
    path.write_text(bad)
    assert subprocess.run([os.path.abspath(sys.argv[1]), "--cli", str(path)], capture_output=True).returncode != 0
print("Python SDK -> actual native compiler checks passed")
