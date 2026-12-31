"""Compatibility import; canonical module is archbe.irgen.typed_tac_native."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.typed_tac_native")
