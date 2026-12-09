"""Python entrypoint for working with Ghidra SLEIGH specifications."""

from domsleigh import (
    ContextData,
    MemoryMap,
    Pspec,
    PspecParser,
    ProcessorProperty,
    ProcessorSpec,
    RegisterProperties,
    SlaspecParser,
    parse,
    parse_pspec,
    preprocess,
    preprocess_file,
)

from . import slaspec
from .processors import (
    find_processor,
    iter_processors,
    load_processor,
    processor_dir,
    require_processor_dir,
)
from .slaspec import load_slaspec, parse_slaspec

__version__ = "0.1.0"

__all__ = [
    "slaspec",
    "ContextData",
    "MemoryMap",
    "Pspec",
    "PspecParser",
    "ProcessorProperty",
    "ProcessorSpec",
    "RegisterProperties",
    "SlaspecParser",
    "parse",
    "parse_pspec",
    "parse_slaspec",
    "load_slaspec",
    "preprocess",
    "preprocess_file",
    "find_processor",
    "iter_processors",
    "load_processor",
    "processor_dir",
    "require_processor_dir",
]
