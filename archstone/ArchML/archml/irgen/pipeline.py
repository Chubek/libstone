"""Compatibility import; canonical module is archbe.irgen.pipeline."""
import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.pipeline")
