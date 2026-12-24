import pathlib
import subprocess
import sys
import tempfile


seqir, mlvm = sys.argv[1:]
source = b"""sequent 1
func main u32
join entry
  cut add 12 7 -> result:u32
  return result
end
"""

targets = subprocess.check_output([seqir, "targets"])
assert b"mlvm\tMLVM CCIR\n" in targets
artifact = subprocess.check_output([seqir, "compile", "mlvm", "-"], input=source)
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / "program.ccir"
    path.write_bytes(artifact)
    subprocess.run([mlvm, "verify", path], check=True, capture_output=True)
    output = subprocess.check_output([mlvm, "run", path])
    assert output.strip() == b"19", output
