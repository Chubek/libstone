"""Compatibility import; canonical module is archbe.irgen.sea_of_nodes."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.sea_of_nodes")
