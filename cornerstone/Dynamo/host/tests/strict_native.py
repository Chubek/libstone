"""Opt-in Linux x86-64 dialect, replay and native code experiment."""
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
env = dict(os.environ, DYNAMO_EXECUTE_BINARY=str(Path(sys.argv[1]).resolve()))


def experiment(tmp):
    projects = []
    for number in (10, 11, 12):
        source = next((root / "examples").glob(f"{number}-*"))
        dest = tmp / source.name
        shutil.copytree(source, dest)
        for f in dest.rglob("*"):
            if f.suffix in (".json", ".toml", ".lua"):
                f.write_text(f.read_text().replace('"forge"', '"sprout"'))
        projects.append(dest)
    dialect, facets, lowering = projects
    spec = dialect / "forge.sem.json"
    model = json.loads(spec.read_text())
    add = next(o for o in model["operations"] if o["name"] == "add")
    model["operations"].append(dict(add, name="sum32"))
    spec.write_text(json.dumps(model))
    generator = tmp / "generate.cpp"
    generator.write_text("""
#include <dynamo/ir_gen.hpp>
#include <iostream>
int main() {
    using namespace dynamo::sem;
    std::string input(std::istreambuf_iterator<char>(std::cin), {});
    auto result = a03::generate_c11(SemanticModel::from_json(input));
    if (!result.ok) return 1;
    std::cout << result.c11_header;
}
""")
    subprocess.run(["c++", "-std=c++20", "-I", root / "host/include", generator,
                    "-o", tmp / "generate"], check=True)
    header = subprocess.check_output([tmp / "generate"], input=spec.read_bytes())
    if b"sum32" not in header.lower():
        raise RuntimeError("missing dialect operation")
    subprocess.run(["cc", "-std=c11", "-x", "c", "-fsyntax-only", "-"],
                   input=header, check=True)
    cmd = [sys.executable, root / "driver/dynamo", "execute", facets,
           "--strict", "--aux", dialect, "--aux", lowering, "--primary", "sprout",
           "--seed-op", "sum32", "--bind", "a=x", "--bind", "b=0"]
    report = json.loads(subprocess.check_output(cmd, env=env))
    program = report["strict_replay"]["program"]
    cert = tmp / "certificate.json"
    cmd.extend(["--certificate", cert])
    cert.write_text(json.dumps(program))
    subprocess.check_output(cmd, env=env)
    program["evidence"] = "tampered"
    cert.write_text(json.dumps(program))
    result = subprocess.run(cmd, env=env, capture_output=True)
    if result.returncode == 0 or result.stdout:
        raise RuntimeError("tampered certificate published a report")

    candidate = next(a["payload"] for a in report["artifacts"] if a["kind"] == "candidate")
    variable = '(Var 32 "x")'
    addition = '(Add 32 (Var 32 "x") (Const 32 0))'
    if (candidate["target"], candidate["candidate"]) != (addition, variable):
        raise ValueError("unsupported native term pair")
    if platform.machine() != "x86_64" or sys.platform != "linux":
        raise RuntimeError("requires Linux x86-64 SysV")
    # Emit exactly the two recognized terms, preserving the baseline addition.
    asm = tmp / "terms.s"
    with asm.open("w") as out:
        for name, term in (("before", candidate["target"]), ("after", candidate["candidate"])):
            print(".text", ".globl " + name, name + ":", "mov %edi,%eax", sep="\n", file=out)
            if term == addition:
                print("add $0,%eax", file=out)
            print("ret", file=out)
        print('.section .note.GNU-stack,"",@progbits', file=out)
    harness = tmp / "bench.c"
    harness.write_text(r"""
#include <stdint.h>
#include <stdio.h>
#include <time.h>
extern uint32_t before(uint32_t), after(uint32_t);
int main(void) {
    for (unsigned round = 0; round < 6; ++round) {
        unsigned optimized = (round ^ (round >> 1)) & 1;
        uint32_t (*fn)(uint32_t) = optimized ? after : before;
        clock_t start = clock();
        for (uint32_t i = 0; i < 10000000; ++i) {
            uint32_t x = i * 2654435761u;
            if (fn(x) != x) return 1;
        }
        printf("%s %.3f ns/call\n", optimized ? "after" : "before",
               100.0 * (clock() - start) / CLOCKS_PER_SEC);
    }
}
""")
    subprocess.run(["cc", "-O2", harness, asm, "-o", tmp / "bench"], check=True)
    subprocess.run([tmp / "bench"], check=True)


with tempfile.TemporaryDirectory() as directory:
    experiment(Path(directory))
