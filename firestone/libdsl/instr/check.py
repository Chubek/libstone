"""Offline integrity checks. Pass a QBE checkout to also compare emitter tables."""
import hashlib
import json
from pathlib import Path
import re
import sys
from catalog import ROOT, MARK
from qbe_templates import templates

# SHA-256 of the original tab-separated exports at 74ab7e33.
EXPECTED = {
    "amd64": (4690, 68, 52, "99400f030396b0cde1c5b451c67338e79e207ef9a57692c6acfe1d481e4af4a8"),
    "arm64": (3585, 79, 61, "c8f9cf4d3a31f888f1a9790511cda7dbe6c4bd7a0cd69ed82819e1ac4b8f1818"),
    "rv64": (1158, 80, 80, "795deaf3a001bf94428bbcacddc9265ca1dbca2156f4a78938053c20bfdb0c61"),
}


def check(arch, count, ops, original, digest):
    path = ROOT / (arch + ".isa")
    head, catalog = path.read_text().split(MARK)
    regs = {}
    for name, width, index in re.findall(r"(\w+)\((\d+)\)=(\d+)", head):
        assert name not in regs
        regs[name] = int(width), int(index)
    for alias, parent in re.findall(r"alias (\w+) = (\w+);", head):
        assert alias not in regs
        regs[alias] = regs[parent]
    for name, parent, hi, lo in re.findall(r"view (\w+) = (\w+)\[(\d+):(\d+)\];", head):
        assert name not in regs and 0 <= int(lo) <= int(hi) < regs[parent][0]
        regs[name] = int(hi) - int(lo) + 1, regs[parent][1]
    rows = []
    for line in catalog.splitlines():
        assert line.startswith("machine ")
        rows.append(json.loads(line[8:]))
    assert len(rows) == count
    if arch == "amd64":
        assert regs["ESP"] == (32, 4) and regs["R9B"] == (8, 9)
        codes = {r["id"]: r for r in rows}
        assert len(codes) == count and codes["Add_rm64_r64"]["op"] == "o64 01 /r"
        assert all(r["decoders"] and r["cpuid"] and r["op"] for r in rows)
    elif arch == "arm64":
        assert regs["WZR"] == regs["WSP"] == (32, 31)
        assert regs["D31"] == (64, 31)
        assert all(r["inst"] and r["op"] for r in rows)
        assert any(r["inst"].startswith("add Xd, Xn, Xm") and
                   r["op"].startswith("10001011|") for r in rows)
    else:
        assert regs["SP"] == (64, 2) and regs["FA0"] == (64, 10)
        ids = {r["group"] + "::" + r["inst"]: r for r in rows if "inst" in r}
        assert ids["rv_i::add"]["match"] == "0x33"
        assert ids["rv64_i::addw"]["match"] == "0x3b"
        for r in rows:
            if "imports" in r:
                assert r["imports"] in ids
                continue
            if "base" in r:
                assert r["base"] in ids
            used = int(r["mask"], 16)
            assert int(r["match"], 16) & ~used == 0
            for hi, lo in r["fields"].values():
                bits = ((1 << (hi - lo + 1)) - 1) << lo
                assert not used & bits
                used |= bits
            assert used == (1 << r["bits"]) - 1
            for lhs, rhs in r.get("equal", {}).items():
                assert lhs in r["fields"] and rhs in r["fields"]

    exported = list(templates(path))
    selectors = re.findall(r"qbe_match = (K[awilsd]);", head)
    assert len(exported) == len(selectors) == ops
    legacy = "".join(f"{n}\t{t}\n" for n, t in exported[:original])
    assert hashlib.sha256(legacy.encode()).hexdigest() == digest
    if len(sys.argv) > 1:
        source = (Path(sys.argv[1]) / arch / "emit.c").read_text()
        expected = re.findall(r'\{ O(\w+),\s+(K\w), "([^"]+)"', source)
        for name, cc in re.findall(r'X\((?:NCmpI\+)?C(\w+),\s+"(\w+)"\)', source):
            asm = ("set" + cc + r" %B=\n\tmovzb%k %B=, %=" if arch == "amd64"
                   else "cset %=, " + cc)
            expected.append(("flag" + name, "Ki", asm))
        actual = [(n, k, t) for (n, t), k in zip(exported, selectors)]
        # Stable sort keeps first-match priority within each operation.
        assert sorted(actual, key=lambda x: x[0]) == sorted(expected, key=lambda x: x[0])
    print(arch, count, "machine records,", ops, "templates OK")


def check_wasm():
    source = (ROOT.parent.parent / "library/archml/wasm.am").read_text()
    records = {}
    for match in re.finditer(r'^  \(instruction ([^\s]+)\n(.*?)(?=^  \(instruction |^  \(exception )',
                             source, re.M | re.S):
        name, body = match.groups()
        def field(pattern):
            value = re.search(pattern, body)
            assert value, name
            return value.group(1)
        records[name] = (field(r'\(encoding \(base "([0-9a-f]+)"\)'),
                         field(r'\(assembly "([^"]+)"\)'),
                         field(r'\(pcode (\([^\n]+\))\)'),
                         field(r'\(constraints "([^"]+)"\)'))
    _, catalog = (ROOT / 'wasm.isa').read_text().split(MARK)
    rows = [json.loads(line[8:]) for line in catalog.splitlines()
            if line.startswith('machine ')]
    assert len(rows) == len(records) == 36
    assert len({row['id'] for row in rows}) == len(rows)
    for row in rows:
        assert (row['encoding'], row['inst'], row['pcode'], row['constraints']) == records[row['id']]
        if row['id'].endswith('const-sleb7'):
            assert row['immediate'] == dict(name='value', bits=7, signed=True,
                                             min='-64', max=63, bit_offset=8)
    print('wasm', len(rows), 'machine records match ArchML')


if __name__ == "__main__":
    for arch, args in EXPECTED.items():
        check(arch, *args)
    check_wasm()
