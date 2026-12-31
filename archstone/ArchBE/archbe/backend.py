"""Compatibility import; canonical implementation lives in archbe.irsynth.backend."""
from importlib import import_module
import sys
sys.modules[__name__] = import_module("archbe.irsynth.backend")
