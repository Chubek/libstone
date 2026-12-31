"""Compatibility import; canonical module is archbe.irgen.linker_script."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.linker_script")
