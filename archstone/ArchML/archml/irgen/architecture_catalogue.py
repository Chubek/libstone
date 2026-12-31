"""Compatibility import; canonical module is archbe.irgen.architecture_catalogue."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.architecture_catalogue")
