"""Compatibility API; the implementation is maintained in ArchBE."""
from pathlib import Path
import sys
import importlib.util

# Prefer the sibling source checkout to a namespace package found in cwd,
# or an unrelated separately installed version. Installed layouts place
# ArchBE directly alongside the ArchML Python package.
root = Path(__file__).resolve().parents[3] / "ArchBE"
if (root / "archbe" / "__init__.py").is_file():
    sys.path.insert(0, str(root))
else:
    spec = importlib.util.find_spec("archbe")
    if spec is None or spec.origin is None:
        raise ImportError("ArchBE is required for ArchML backend generation")
from archbe.irgen import *
from archbe.irgen import __all__
