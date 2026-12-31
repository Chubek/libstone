"""Compatibility import; canonical module is archbe.irgen.translate_tool."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.translate_tool")
