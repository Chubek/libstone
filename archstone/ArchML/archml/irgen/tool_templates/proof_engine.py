import sys
from importlib import import_module
sys.modules[__name__] = import_module("archbe.irgen.tool_templates.proof_engine")
