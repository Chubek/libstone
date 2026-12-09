from __future__ import annotations
import json
from dataclasses import asdict, is_dataclass
from enum import Enum
from typing import Any

def to_data(value: Any) -> Any:
    if isinstance(value, Enum):
        return value.value
    if hasattr(value, "model_dump"):
        return to_data(value.model_dump(mode="json"))
    if is_dataclass(value):
        return {k: to_data(v) for k, v in asdict(value).items()}
    if hasattr(value, "to_dict") and not isinstance(value, dict):
        return to_data(value.to_dict())
    if isinstance(value, dict):
        return {str(k): to_data(v) for k, v in value.items()}
    if isinstance(value, (list, tuple, set, frozenset)):
        return [to_data(v) for v in value]
    return value

def dumps(value: Any, **kwargs: Any) -> str:
    return json.dumps(to_data(value), **kwargs)

def dump(value: Any, fp: Any, **kwargs: Any) -> None:
    json.dump(to_data(value), fp, **kwargs)

to_json = dumps

__all__ = ["to_data", "dumps", "dump", "to_json"]
