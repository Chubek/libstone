import json
import pathlib
import subprocess
import sys
import tempfile


SOURCE = b"""sequent 1
extern emit bool emit_c host.io emit_py lin:u32
func f u32
join entry cond:bool
  cut acquire 0009 -> token:lin:u32
  cut call.emit token -> status:bool
  branch cond yes 0007 | other 8
join yes n:u32
  jump other n
join other n:u32
  return n
end
"""

CLI = sys.argv[1]


def run(*args, data=b"", success=True):
    result = subprocess.run([CLI, *args], input=data, capture_output=True)
    if success:
        assert result.returncode == 0, result.stderr
        assert not result.stderr, result.stderr
    else:
        assert result.returncode != 0, (args, result.stdout)
        assert not result.stdout
        assert result.stderr.startswith(b"seqir: error:")
    return result.stdout


assert run("format", "-", data=SOURCE) == SOURCE + b"\n"
encoded = run("format", "--to", "json", "-", data=SOURCE)
program = json.loads(encoded)
assert program["version"] == 1
assert program["externals"] == [{
    "name": "emit", "c_symbol": "emit_c", "python_module": "host.io",
    "python_symbol": "emit_py", "args": [{"storage": "u32", "usage": "linear"}],
    "result": {"storage": "bool", "usage": "unrestricted"},
}]
entry = program["functions"][0]["joins"][0]
assert entry["cuts"][0] == {
    "op": "acquire", "args": ["0009"],
    "into": {"name": "token", "type": {"storage": "u32", "usage": "linear"}},
}
assert entry["exit"] == {
    "kind": "branch", "condition": "cond",
    "yes": {"target": "yes", "args": ["0007"]},
    "no": {"target": "other", "args": ["8"]},
}
assert run("format", "--from", "json", "-", data=encoded) == SOURCE
pretty = json.dumps(program, sort_keys=True, indent=2).encode()
assert run("format", "--to", "json", "--from", "json", "-", data=pretty) == encoded

binary = run("format", "--from", "json", "--to", "binary", "-", data=encoded)
assert binary[:4] == b"SQIR"
assert int.from_bytes(binary[4:12], "big") == len(SOURCE)
assert binary[12:] == SOURCE
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / "module.sqir"
    path.write_bytes(binary)
    assert run("format", "--from", "binary", "--to", "json", str(path)) == encoded
assert run("format", "--from", "binary", "-", data=binary) == SOURCE

run("format", "--from", "binary", "-", data=binary + b"\n", success=False)
run("format", "--from", "json", "-", data=encoded + b"\0", success=False)
run("format", "--from", "json", "-", data=encoded + b"x", success=False)
run("format", "--from", "json", "-", data=b" " * (8 * 1024 * 1024 + 1), success=False)
run("format", "--from", "json", "--from", "text", "-", data=encoded, success=False)
run("format", "--to", "xml", "-", data=SOURCE, success=False)
run("format", "--to", "-", data=SOURCE, success=False)

facts = json.loads(run("analyze", "-", data=SOURCE))
assert facts["functions"] == 1 and facts["edges"] == 3
flow = json.loads(run("analyze", "--cfg", "-", data=SOURCE))
entry, yes, other = flow["functions"][0]["joins"]
assert entry["name"] == "entry" and entry["successors"] == [1, 2]
assert entry["predecessors"] == [] and entry["immediate_dominator"] is None
assert yes["reachable"] and yes["immediate_dominator"] == 0
assert other["predecessors"] == [0, 1] and other["immediate_dominator"] == 0
