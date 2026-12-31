"""Architecture backend generation and synthesis, built on ArchML's data model."""
from pathlib import Path
import importlib.util
import sys

root = Path(__file__).resolve().parents[2] / "ArchML"
if (root / "archml" / "__init__.py").is_file():
    sys.path.insert(0, str(root))
else:
    spec = importlib.util.find_spec("archml")
    if spec is None or spec.origin is None:
        raise ImportError("ArchBE requires the ArchML architecture database package")

from .backend import BESynth, IRSynth, BackendBundle, ProfileCollector
from .extensions import ExtensionPolicy
__all__ = ["BESynth", "IRSynth", "BackendBundle", "ProfileCollector", "ExtensionPolicy"]
from .bank import SelectorBank, synthesize_bank, verify_bank
__all__ += ["SelectorBank", "synthesize_bank", "verify_bank"]
