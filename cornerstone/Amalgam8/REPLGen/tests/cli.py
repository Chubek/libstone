import os
import pathlib
import subprocess
import sys
import tempfile
binary, plugin, examples = map(os.path.abspath, sys.argv[1:])
def call(*args, source=None):
    return subprocess.run([binary, *args], input=source, text=True, capture_output=True, timeout=15)
assert call("--eval", "return 6*7").stdout.strip() == "42"
assert call("--check", "local =").returncode != 0
assert call("--plain", source="x = 4\nreturn x+3\n").stdout.strip() == "7"
assert call("--plain", source="if true then\n").returncode != 0
assert call("--plain", "--plugin", plugin, source="@nativeecho hello\n").stdout.strip()=="hello"
assert call("--plain", "--directive", "ccamr", "echo", str(pathlib.Path(examples)/"echo.lua"), source="@echo world\n").stdout.strip()=="Lua: world"
print("Generated CLI checks passed")
