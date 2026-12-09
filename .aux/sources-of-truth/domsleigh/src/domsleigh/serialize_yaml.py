from __future__ import annotations
from typing import Any
from .serialize_json import to_data
try:
    import yaml
except ImportError:  # pragma: no cover
    yaml = None

def dumps(value: Any, **kwargs: Any) -> str:
    if yaml is None:
        raise RuntimeError("PyYAML is required for YAML serialization")
    return yaml.safe_dump(to_data(value), **kwargs)

def dump(value: Any, fp: Any, **kwargs: Any) -> None:
    if yaml is None:
        raise RuntimeError("PyYAML is required for YAML serialization")
    yaml.safe_dump(to_data(value), fp, **kwargs)

to_yaml = dumps

__all__ = ["dumps", "dump", "to_yaml"]
