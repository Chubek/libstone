"""ILKERN core kernel: compilation-unit container."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _create_unit(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    module.setdefault("name", "unit")
    module.setdefault("notes", [])
    return {"unit": module}


def _add_note(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    note = payload.get("note")
    if note is None:
        note = as_list(payload.get("notes", []))
        module.setdefault("notes", []).extend(note)
    else:
        module.setdefault("notes", []).append(note)
    return {"unit": module, "notes": module["notes"]}


def _list_notes(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"notes": as_list(ensure_module(data).get("notes", []))}


KERNEL = make_kernel(
    "ilkern.core.il_unit",
    category="core",
    stage="representation",
    operations=("create_unit", "add_note", "list_notes", "summarize"),
    input_types=("unit_spec", "note"),
    output_types=("il_unit", "notes"),
    description="Create and annotate a language-neutral IL compilation unit.",
    metadata={"dependencies": ["domainlet.fekern.ast.schema", "domainlet.langsys.ir.cfg_builder", "domainlet.bekern.codegen.emission"]},
    executor=dispatched(
        {
            "create_unit": _create_unit,
            "add_note": _add_note,
            "list_notes": _list_notes,
            "summarize": lambda data, payload, options: _list_notes(data, payload, options),
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
