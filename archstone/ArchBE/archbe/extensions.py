"""Compatibility import; canonical implementation lives in archbe.irsynth.extensions."""
from importlib import import_module
import sys
sys.modules[__name__] = import_module("archbe.irsynth.extensions")
