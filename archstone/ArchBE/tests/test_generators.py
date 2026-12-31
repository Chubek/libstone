"""Public SDK, generator families, executable RTL and compatibility tests."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from archbe.sdk import Engine, Generator
from archml.api import ArchMLError, Target

ROOT = Path(__file__).resolve().parents[2]
PROFILE = ROOT / "ArchML/stdspec/riscv/rv64im.arch"


class GeneratorTests(unittest.TestCase):
    def setUp(self):
        self.engine = Engine()
        self.session = self.engine.session([PROFILE], options={"oracle": False, "translate_tool": False})

    def test_registry_and_isolation(self):
        self.assertEqual({g.name for g in self.engine.generators()},
                         {"IRGen", "BEGen", "ISELGen", "ISCHEDGen", "RTLGen"})
        self.assertGreater(len(self.session.dependencies), 1)
        db = self.session.architectures[0]
        db["features"].append("mutation")
        self.assertNotIn("mutation", self.session.architectures[0]["features"])
        self.assertEqual(self.session.fingerprint,
                         self.engine.session([PROFILE], options={"translate_tool": False, "oracle": False}).fingerprint)
        self.engine.register(Generator("Example", "custom", lambda s: {"target.txt": s.architectures[0]["architecture"]}))
        self.assertEqual(self.engine.generate("example", self.session), {"target.txt": "RISCV64IM"})
        with self.assertRaises(ArchMLError):
            self.engine.register(Generator("EXAMPLE", "duplicate", lambda s: {}))
        self.engine.register(Generator("Bad", "unsafe", lambda s: {"../escape": "bad"}))
        with self.assertRaises(ArchMLError):
            self.engine.generate("Bad", self.session)
        with self.assertRaises(ArchMLError):
            self.engine.session([PROFILE, PROFILE])
        with self.assertRaises(ArchMLError):
            self.engine.session([PROFILE], options={"target": "unknown"})

    def test_generators(self):
        ir = self.engine.generate("IRGen", self.session)
        self.assertEqual(set(ir), {"IR.h", "IR.c"})
        be = self.engine.generate("BEGen", self.session)
        self.assertIn("BackendManifest.json", be)
        self.assertIn("IR.c", be)
        for family, stem in [("ISELGen", "ISel"), ("ISCHEDGen", "ISched")]:
            with tempfile.TemporaryDirectory() as tmp:
                out = Path(tmp) / family
                self.engine.write(family, self.session, out)
                subprocess.run(["cc", "-std=c99", "-c", str(out / (stem + ".c")), "-o",
                                str(out / "test.o")], check=True, capture_output=True)
        for name in ("BEGen", "ISELGen", "ISCHEDGen", "RTLGen"):
            with self.assertRaises(ArchMLError):
                self.engine.generate(name, self.engine.session())

    def test_rtl(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = self.engine.write("RTLGen", self.session, Path(tmp)/"rtl")
            row = json.loads((out/"RTLManifest.json").read_text())["targets"][0]
            model = json.loads((out/row["model"]).read_text())
            add = next(op for op in model["operations"] if op["name"] == "ADD")
            db = self.session.architectures[0]
            self.assertEqual(add["transfer"], next(i["semantics"] for i in db["instructions"] if i["name"]=="ADD"))
            prefix = row["c99"]["prefix"]
            harness = out/"test.c"
            harness.write_text(f'''#include "{row["c99"]["header"]}"
#include <stdint.h>
int main(void) {{
    uint64_t regs[32] = {{0}};
    uint64_t operands[] = {{1,2,3}};
    regs[2] = 10; regs[3] = 32;
    if ({prefix}_emu_execute("ADD", operands, 3, regs, 32)) return 1;
    return regs[1] == 42 ? 0 : 2;
}}
''')
            binary = out/"test"
            subprocess.run(["cc", "-std=c99", str(harness), str(out/row["c99"]["source"]), "-o", str(binary)], check=True, capture_output=True)
            subprocess.run([str(binary)], check=True)
            self.assertEqual(Target(db).execute("ADD", {"rd":1, "rs1":2, "rs2":3}, [0,0,10,32]+[0]*28)[1],42)
        model_only = self.engine.session([PROFILE], options={"rtl_c99":False})
        self.assertFalse(any(p.endswith(".c") for p in self.engine.generate("RTLGen", model_only)))

    def test_legacy_identity(self):
        from archml.irgen import core as legacy
        from archbe.irgen import core as canonical
        self.assertIs(legacy, canonical)


if __name__ == "__main__":
    unittest.main()
