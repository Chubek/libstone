"""Compatibility import; canonical module is archbe.irgen._translate_runtime."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen._translate_runtime")
