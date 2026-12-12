"""Amalgam8 SDK — a language-adapter toolkit.

Public API (see docs/adapter.md section 5):

    load_amir, validate_amir, parse_am8, empty_amir, AmirError, KNOWN_KEYS
    default_targets_dir, default_schema_path, list_targets, list_paradigms
    load_target, load_paradigm, validate_target, validate_paradigm, validate_all
    Target, Paradigm, TargetError
    adapt, adapt_file, Renderer, functional_ast
    parse_miniml, lower_exact_int
"""

from .amir import (
    load_amir, validate_amir, empty_amir, escape_string, AmirError, KNOWN_KEYS,
)
from .parser import parse_am8, ParseError
from .targets import (
    Target, Paradigm, TargetError,
    default_targets_dir, default_schema_path,
    list_targets, list_paradigms, load_target, load_paradigm,
    validate_target, validate_paradigm, validate_all,
)
from .engine import adapt, adapt_file, Renderer
from .functional import functional_ast
from .exact import lower_exact_int
from .miniml import parse_miniml

__version__ = "1.0.0"
__all__ = [
    "load_amir", "validate_amir", "parse_am8", "empty_amir", "AmirError",
    "ParseError", "escape_string", "KNOWN_KEYS",
    "Target", "Paradigm", "TargetError",
    "default_targets_dir", "default_schema_path",
    "list_targets", "list_paradigms", "load_target", "load_paradigm",
    "validate_target", "validate_paradigm", "validate_all",
    "adapt", "adapt_file", "Renderer", "functional_ast",
    "parse_miniml", "lower_exact_int",
]
