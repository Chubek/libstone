"""ILKERN frontend kernel: emit DomIL textual sources from neutral modules.

This is the emitting half of the textual round trip (SPECS.md 21.7.1). It turns
a neutral module (or just its header directives) into canonical textual DomIL via
the shared driver ``domil.textual.parser.emit`` so that a source → module →
source round trip preserves the semantic hash.
"""

from __future__ import annotations

import importlib
import json
from typing import Any, Mapping

from domainlet.ilkern._common import dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _load_textual() -> Any:
    return importlib.import_module("domil.textual")


def _coerce_module(data: Any, payload: Mapping[str, Any]) -> Mapping[str, Any]:
    if isinstance(data, Mapping) and data:
        return data
    raw = payload.get("module")
    if isinstance(raw, str):
        return json.loads(raw)
    if isinstance(raw, Mapping):
        return raw
    return {}


def _emit_source(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = _coerce_module(data, payload)
    try:
        textual = _load_textual()
    except Exception as exc:  # noqa: BLE001 - the driver may be absent
        return {
            "source": "",
            "diagnostics": [
                {
                    "severity": "error",
                    "code": "directive-kernel-unavailable",
                    "message": f"the textual driver is unavailable: {exc}",
                }
            ],
        }
    source = textual.emit(module)
    return {"source": source, "diagnostics": []}


def _emit_directives(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = _coerce_module(data, payload)
    lines: list[str] = []
    if module.get("name"):
        lines.append(f".module {module['name']}")
    if module.get("profile"):
        lines.append(f".profile {module['profile']}")
    dialects = module.get("dialects") or []
    if dialects:
        lines.append(".dialects " + ", ".join(str(item) for item in dialects))
    for declaration in module.get("declarations", []) or []:
        params = ", ".join(str(p) for p in declaration.get("params", []))
        results = declaration.get("results") or ["void"]
        lines.append(f".extern {declaration.get('name')} : ({params}) -> {results[0]}")
    for global_ in module.get("globals", []) or []:
        text = f".global {global_.get('name')}"
        if global_.get("type"):
            text += f" : {global_['type']}"
        if "init" in global_:
            text += f" = {json.dumps(global_['init'])}"
        lines.append(text)
    return {"source": "\n".join(lines) + ("\n" if lines else ""), "diagnostics": []}


def _describe(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "source_kernel": "ilkern.frontend.directive_emit",
        "targets": ["textual", "domil-extra"],
        "variants": ["full-module", "header-directives"],
        "feeds": ["domil.textual.parser"],
    }


KERNEL = make_kernel(
    "ilkern.frontend.directive_emit",
    category="frontend",
    stage="preprocessing",
    operations=("emit_source", "emit_directives", "describe_emit"),
    input_types=("il_module",),
    output_types=("source_text", "diagnostics"),
    description="Emit canonical DomIL textual sources from neutral modules.",
    metadata={"dependencies": ["domil.textual.parser"]},
    executor=dispatched(
        {
            "emit_source": _emit_source,
            "emit_module": _emit_source,
            "emit_directives": _emit_directives,
            "describe_emit": _describe,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
