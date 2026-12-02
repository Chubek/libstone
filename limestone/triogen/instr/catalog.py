"""Regenerate the machine sections from pinned local Git checkouts."""
import argparse
import csv
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parent
MARK = "\n// Generated machine catalog\n"
PINS = {
    "amd64": ("iced", "72454427952bbd7bc545e9c110b7c803faa2022a"),
    "arm64": ("asmjit", "c5e044a02494a0f01c2399940b7cd50e59880d67"),
    "rv64": ("riscv-opcodes", "c9506831ba293ef70f1b82f5d707b500f4f90fc7"),
}


def amd64(root):
    defs = (root / "src/csharp/Intel/Generator/Tables/InstructionDefs.txt").read_text()
    features = {code: desc.split(" | ")[2].strip() for code, desc in
                re.findall(r"# Code: (\w+)\nINSTRUCTION: (.*)", defs)}
    path = root / "src/UnitTests/Intel/Encoder/OpCodeInfos.txt"
    for line in path.read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        code, name, _, _, family, _, _, _, opcode, form, attrs = map(str.strip, line.split(","))
        flags = attrs.split()
        if "64" in flags and "no-instr" not in flags:
            yield dict(id=code, inst=form.replace("|", ","), op=opcode,
                       family=family, cpuid=features[code],
                       decoders=[x for x in ("intel64", "amd64") if x in flags])


def arm64(root):
    for name in ("isa_aarch64", "isa_aarch64_sme"):
        for group in json.loads((root / f"db/{name}.json").read_text())["instructions"]:
            defaults = {k: v for k, v in group.items() if k != "data"}
            for row in group["data"]:
                yield dict(group=defaults, **row)


def rv64(root):
    lut = {name: (int(hi), int(lo)) for name, hi, lo in
           csv.reader((root / "arg_lut.csv").read_text().splitlines())}
    lut.update(mop_r_t_30=(30, 30), mop_r_t_27_26=(27, 26), mop_r_t_21_20=(21, 20),
               mop_rr_t_30=(30, 30), mop_rr_t_27_26=(27, 26), c_mop_t=(10, 8))
    for path in sorted((root / "extensions").glob("rv*")):
        if not path.name.startswith(("rv_", "rv64_")):
            continue
        for line in path.read_text().splitlines():
            tokens = line.partition("#")[0].split()
            if not tokens:
                continue
            row = dict(group=path.name)
            if tokens[0] == "$import":
                yield dict(row, imports=tokens[1])
                continue
            if tokens[0] == "$pseudo_op":
                row["base"] = tokens[1]
                tokens = tokens[2:]
            fields = {}
            mask = value = occupied = 0
            for token in tokens[1:]:
                if "=" in token and token[0].isalpha():
                    field, rhs = token.split("=")
                    if rhs in lut:
                        row.setdefault("equal", {})[field] = rhs
                        token = field
                    else:
                        hi, lo = lut[field]
                        token = f"{hi}..{lo}={rhs}"
                if "=" in token:
                    span, number = token.split("=")
                    ends = span.split("..")
                    hi, lo = int(ends[0]), int(ends[-1])
                    number = int(number, 0)
                else:
                    hi, lo = lut[token]
                    fields[token] = [hi, lo]
                bits = ((1 << (hi - lo + 1)) - 1) << lo
                assert not occupied & bits, line
                occupied |= bits
                if "=" in token:
                    assert not (number << lo) & ~bits, line
                    mask |= bits
                    value |= number << lo
            width = 32 if value & 3 == 3 else 16
            assert occupied == (1 << width) - 1, line
            yield dict(row, inst=tokens[0], bits=width, mask=hex(mask),
                       match=hex(value), fields=fields)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for arch, reader in [("amd64", amd64), ("arm64", arm64), ("rv64", rv64)]:
        repo, pin = PINS[arch]
        source = args.sources / repo
        def git(*cmd):
            return subprocess.check_output(["git", "-C", str(source), *cmd], text=True).strip()
        if git("rev-parse", "HEAD") != pin or git("status", "--porcelain"):
            raise SystemExit(f"expected clean {repo} at {pin}")
        path = ROOT / (arch + ".isa")
        before = path.read_text()
        rows = ["machine " + json.dumps(row, separators=(",", ":")) + "\n"
                for row in reader(source)]
        after = before.split(MARK)[0] + MARK + "".join(rows)
        print(arch, len(rows))
        if args.check:
            if before != after:
                raise SystemExit(f"stale catalog: {arch}")
        else:
            path.write_text(after)


if __name__ == "__main__":
    main()
