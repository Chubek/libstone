#!/usr/bin/env python3
"""Exercise the actual EDIR CLI without optional tools or external fixtures."""
import json
import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()

def run(*args, expected=0, input_bytes=None):
    cmd = [str(exe), *map(str, args)]
    proc = subprocess.run(cmd, input=input_bytes, capture_output=True, timeout=15)
    assert proc.returncode == expected, (cmd, proc.returncode, proc.stdout, proc.stderr)
    return proc.stdout

fixture = {
    "version": 1, "name": "cli_test", "architecture": "test", "byte_order": "little",
    "max_bytes": 16, "modes": ["default"], "default_mode": "default",
    "features": [{"name": "ext"}], "default_features": ["ext"],
    "forms": [
        {"id": "a", "mnemonic": "a", "fixed": "a0", "mask": "f0",
         "requires_features": ["ext"],
         "operands": [{"name": "x", "kind": "immediate", "encoding": "bits",
                       "width": 4, "slices": [{"wire_bit": 0, "width": 4, "value_bit": 0}]}]},
        {"id": "b", "mnemonic": "b", "fixed": "b0", "mask": "ff",
         "operands": [{"name": "x", "kind": "immediate", "encoding": "uleb", "width": 64}]},
        {"id": "branch", "mnemonic": "branch", "fixed": "d0", "mask": "f0",
         "operands": [{"name": "offset", "kind": "relative", "encoding": "bits", "width": 4,
                       "is_signed": True, "scale": "2",
                       "slices": [{"wire_bit": 0, "width": 4, "value_bit": 0}],
                       "relocation": {"kind": "test_rel", "pc_relative": True,
                                       "use_instruction_end": True, "pc_bias": 0}}]},
        {"id":"short","mnemonic":"short","fixed":"c0","mask":"ff"},
        {"id":"long","mnemonic":"long","fixed":"c0c1","mask":"ffff","priority":1}
    ]
}
with tempfile.TemporaryDirectory() as td:
    root = pathlib.Path(td)
    profile = root / "test.json"
    profile.write_text(json.dumps(fixture), encoding="utf-8")
    binary = root / "test.edir"
    json_copy = root / "copy.json"

    assert b"usage:" in run("--help").lower()
    assert b"EDIR schema 1" in run("--version")
    assert b"ok: cli_test" in run("check", profile)
    run("check", profile, "--mode", "wrong", expected=3)
    assert run("encode", profile, "a", "7") == b"a7\n"
    assert run("encode", profile, "a", "0x0f", "--mnemonic") == b"af\n"
    run("encode", profile, "a", "16", expected=10)
    run("encode", profile, "a", "7", "--no-default-features", expected=6)
    assert run("encode", profile, "a", "7", "--no-default-features", "--feature", "ext") == b"a7\n"
    assert run("encode", profile, "branch", "-2") == b"df\n"
    fix = json.loads(run("encode", profile, "branch", "@target:-2", "--symbolic"))
    assert fix["fixups"][0]["symbol"] == "target" and fix["fixups"][0]["addend"] == "-2"
    assert fix["fixups"][0]["scale"] == "2"
    assert run("relocate", profile, "branch", "@target:-2", "--address", "100", "--define", "target=105") == b"d1\n"
    run("relocate", profile, "branch", "@target:-2", "--address", "100", expected=11)
    run("relocate", profile, "branch", "@target:-2", "--address", "100", "--define", "target=106", expected=10)
    run("relocate", profile, "branch", "@target:-2", "--address", "100", "--define", "target=105", "--define", "target=105", expected=2)
    assert run("encode", profile, "b", str(2**64-1)).startswith(b"b0")
    item = json.loads(run("decode", profile, "a7"))
    assert item["form_id"] == "a" and item["original"] == "a7" and item["operands"] == ["7"]
    item = json.loads(run("decode", profile, "df"))
    assert item["operands"] == [str(2**64-2)]
    run("decode", profile, "b080", expected=4)
    run("decode", profile, "b08000", expected=8)
    run("decode", profile, "a", expected=2)
    assert run("reencode", profile, "b08001") == b"b08001\n"
    assert run("reencode", profile, "b08001", "--canonical") == b"b08001\n"
    padded = root / "padded.json"
    padded_fixture = json.loads(json.dumps(fixture))
    padded_fixture["forms"][1]["operands"][0]["leb_policy"] = "padded"
    padded.write_text(json.dumps(padded_fixture), encoding="utf-8")
    assert run("reencode", padded, "b08300") == b"b08300\n"
    assert run("reencode", padded, "b08300", "--canonical") == b"b003\n"
    run("reencode", padded, "b08300a7", "--canonical", expected=5)
    run("decode", profile, "c0", expected=4)
    item = json.loads(run("decode", profile, "c000"))
    assert item["form_id"] == "short" and item["original"] == "c0" and item["lookahead"] == "00"
    assert run("reencode", profile, "c000") == b"c0\n"
    run("reencode", profile, "a7a7", expected=5)
    items = [json.loads(line) for line in run("stream", profile, "a7 b08001 df").splitlines()]
    assert [i["offset"] for i in items] == [0, 1, 4]
    assert [i["form_id"] for i in items] == ["a", "b", "branch"]
    machine = root / "machine.bin"
    machine.write_bytes(bytes.fromhex("a7b08001df"))
    assert run("stream", profile, machine, "--file") == run("stream", profile, "a7b08001df")
    # Cross the actual 4096-byte CLI read boundary in a multibyte operand.
    machine.write_bytes(bytes.fromhex("a7") * 4095 + bytes.fromhex("b08001"))
    items = [json.loads(line) for line in run("stream", profile, machine, "--file").splitlines()]
    assert len(items) == 4096 and items[-1]["offset"] == 4095 and items[-1]["consumed"] == 3
    machine.write_bytes(bytes.fromhex("a7") * 4095 + bytes.fromhex("b080"))
    proc = subprocess.run([exe, "stream", profile, machine, "--file"], capture_output=True, timeout=15)
    assert proc.returncode == 4 and b"at byte 4095" in proc.stderr
    assert json.loads(run("decode", profile, "-", "--file", input_bytes=b"\xa7"))["operands"] == ["7"]

    run("convert", profile, binary, "--to", "binary")
    assert binary.read_bytes().startswith(b"EDIR\r\n\x1a\n")
    run("convert", binary, json_copy, "--to", "json")
    assert json_copy.read_bytes() == run("dump", binary)
    run("convert", binary, json_copy, "--to", "json", "--pretty")
    assert json_copy.read_bytes() == run("dump", binary, "--pretty")
    assert json.loads(run("dump", profile, "--pretty")) == json.loads(run("dump", binary))
    assert run("encode", binary, "a", "7") == b"a7\n"
    overlay = root / "overlay.json"
    overlay.write_text(json.dumps({"version": 1, "name": "derived", "remove_forms": ["a"]}), encoding="utf-8")
    derived = root / "derived.edir"
    run("derive", binary, overlay, derived, "--to", "binary")
    assert json.loads(run("dump", derived))["name"] == "derived"
    run("encode", derived, "a", "7", expected=11)
    assert run("encode", derived, "b", "7") == b"b007\n"
    assert b"ok: cli_test" in run("check", "-", input_bytes=binary.read_bytes())
    # Duplicate keys and invalid context/configuration are visible failures.
    bad = root / "bad.json"
    bad.write_text('{"version":1,"version":1}', encoding="utf-8")
    run("check", bad, expected=3)
    run("convert", profile, json_copy, "--to", "unknown", expected=2)
    run("derive", profile, overlay, json_copy, "--to", "", expected=2)
    full = pathlib.Path("/dev/full")
    if full.exists():
        run("convert", profile, full, "--to", "json", "--pretty", expected=3)
        with full.open("wb") as stream:
            proc = subprocess.run([exe, "encode", profile, "a", "7"], stdout=stream,
                                  stderr=subprocess.PIPE, timeout=15)
        assert proc.returncode == 3 and b"output write failure" in proc.stderr
    corrupted = root / "corrupted.edir"
    payload = bytearray(binary.read_bytes()); payload[-1] ^= 1
    corrupted.write_bytes(payload)
    run("check", corrupted, expected=3)
print("EDIR CLI regression passed")
