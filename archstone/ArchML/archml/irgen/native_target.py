"""Compatibility import; canonical module is archbe.irgen.native_target."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.native_target")
