from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from domsleigh.sleigh import Processors, load_pdps


spec = load_pdps(Processors.BPF)
print("mnemonics:", ", ".join(spec.mnemonics()[:20]))
print("constructors:", len(spec.constructors))
print("tokens:", ", ".join(spec.tokens))
