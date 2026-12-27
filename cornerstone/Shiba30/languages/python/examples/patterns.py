from __future__ import annotations


def describe(items: list[str]) -> str:
    match items:
        case []:
            return "empty"
        case [head, *tail]:
            return f"{head}: {len(tail)} remaining"


labels = [describe([label, label.upper()]) for label in ("café", "λ")]
