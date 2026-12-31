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

# Source checkout: IRSynth owns its Python implementation as well as native
# code. Installed SDKs merge this package into archbe/irsynth normally.
_synth_source = Path(__file__).resolve().parents[1] / "IRSynth" / "python" / "archbe"
if (_synth_source / "irsynth" / "__init__.py").is_file():
    __path__.append(str(_synth_source))

from .irsynth import (BESynth, IRSynth, BackendBundle, ProfileCollector,
                      ExtensionPolicy, SelectorBank, synthesize_bank, verify_bank)
from .irsynth import __all__ as _synth_exports
from .core import ArchBE, Engine, Generator, Session, SDK_VERSION
__all__ = [*_synth_exports, "ArchBE", "Engine", "Generator", "Session", "SDK_VERSION"]
