#!/usr/bin/env python3
"""Exercise the actual Amalgam8 metadata/REPLGen native forms."""
import pathlib
import subprocess
import sys
import tempfile

tool = str(pathlib.Path(sys.argv[1]).resolve())
base = pathlib.Path(__file__).resolve().parents[1]
metadata = (base / "amalgam8/Metadata.am8").read_text()
cli = (base / "amalgam8/LazuliCLI.am8").read_text()
runtime = (base / "amalgam8/Runtime.am8").read_text()

def run(source, mode="api", success=True):
    with tempfile.TemporaryDirectory() as d:
        path = pathlib.Path(d) / "spec.am8"
        out = pathlib.Path(d) / "out"
        path.write_text(source)
        result = subprocess.run([tool, mode, str(path), str(out)], capture_output=True, text=True)
        assert (result.returncode == 0) == success, result.stdout + result.stderr
        if success:
            assert out.exists()
            return out.read_bytes()
        assert not out.exists(), "failed native validation published output"

assert run(runtime) == (base / "include/lazuli/generated_runtime.hpp").read_bytes()
assert b"hooks.install_host_io" in run(runtime)
run(runtime.replace("install_numeric","install_core"),success=False)
run(runtime.replace("install_numeric","install_unknown"),success=False)
run(runtime.replace("install_core install_numeric","install_numeric install_core"),success=False)
assert run(metadata) == (base / "include/lazuli/generated.hpp").read_bytes()
assert b'"defined?"' in run(metadata)
assert b"right_associative" in run(metadata)
run(metadata.replace('"alias" "and"', '"alias" "alias"'), success=False)
run(metadata.replace('("**" 15 right)', '("**" 999 right)'), success=False)
run(metadata.replace('("**" 15 right)', '("**" 15 unknown)'), success=False)
assert b'settings.directive_prefix="@:";' in run(cli, "cli")
run(cli.replace('"@:"', '"letters"'), "cli", success=False)
assert b"settings.directive_prefix" not in run(cli.replace(' "@:"', ''),"cli")
# The original Python SDK uses the same native form, now with opt-in prefix.
sys.path.insert(0,str(base.parents[1]/"cornerstone/Amalgam8/SDK"))
from am8sdk.replgen import ReplSpec
spec=ReplSpec("G","Console","lazuli/repl.hpp","lazuli::make_repl_language",
              configure="lazuli::configure_repl",directive_prefix="@:")
assert b'settings.directive_prefix="@:";' in run(spec.source(),"cli")
for prefix in ("", "word", "a@", " "):
    try:
        ReplSpec("G","Console","lazuli/repl.hpp","lazuli::make_repl_language",
                 configure="lazuli::configure_repl",directive_prefix=prefix).source()
    except ValueError:
        pass
    else:
        raise AssertionError("invalid SDK prefix accepted")
print("Amalgam8 metadata, REPLGen prefix and rejection tests passed")
