"""Compatibility import; canonical module is archbe.irgen.target_ir_c."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.target_ir_c")
