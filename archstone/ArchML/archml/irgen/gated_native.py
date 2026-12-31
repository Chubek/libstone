"""Compatibility import; canonical module is archbe.irgen.gated_native."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.gated_native")
