"""Compile DomPyBind's Q modules for native consumers."""
import sys
from pathlib import Path

root = Path(__file__).resolve().parent
qlib = root.parent / "domqlib"
sys.path.insert(0, str(qlib))
from q import QCompiler

compiler = QCompiler(search_path=[str(root), str(qlib)])
output = Path(sys.argv[1])
output.parent.mkdir(parents=True, exist_ok=True)
# Primitives used by the C++ layer and generated XBind extensions. The full
# aggregate remains available independently (some container templates use C).
output.write_text("\n".join(compiler.compile(str(root / f"{name}.q"))
                              for name in ("pyinit", "pyobj", "pycall", "pyconv", "pymodule")),
                  encoding="utf-8")
