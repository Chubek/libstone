"""ILKERN core kernel: module and symbol-table container."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _make_module(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    module.setdefault("name", module.get("name", "module"))
    module.setdefault("functions", as_list(module.get("functions", [])))
    module.setdefault("globals", as_list(module.get("globals", [])))
    module.setdefault("declarations", as_list(module.get("declarations", [])))
    return {"module": module}


def _add_function(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    function = payload.get("function")
    if function is not None:
        module.setdefault("functions", []).append(function)
    return {"module": module}


def _add_global(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    global_value = payload.get("global")
    if global_value is not None:
        module.setdefault("globals", []).append(global_value)
    return {"module": module}


def _add_external(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    declaration = payload.get("declaration")
    if declaration is not None:
        module.setdefault("declarations", []).append(declaration)
    return {"module": module}


def _merge_modules(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    target = ensure_module(data)
    source = ensure_module(payload.get("module", payload.get("source", {})))
    for key in ("functions", "globals", "declarations"):
        target.setdefault(key, []).extend(as_list(source.get(key, [])))
    target["name"] = target.get("name") or source.get("name") or "module"
    return {"module": target}


KERNEL = make_kernel(
    "ilkern.core.il_module",
    category="core",
    stage="representation",
    operations=("make_module", "add_function", "add_global", "add_external", "merge_modules"),
    input_types=("module_spec", "function", "global", "declaration"),
    output_types=("il_module",),
    description="Assemble and merge language-neutral IL modules.",
    metadata={"dependencies": ["domainlet.fekern.semantic.module_resolution", "domainlet.langsys.generator.constant_pool", "domainlet.bekern.codegen.object_writer"]},
    executor=dispatched(
        {
            "make_module": _make_module,
            "add_function": _add_function,
            "add_global": _add_global,
            "add_external": _add_external,
            "merge_modules": _merge_modules,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
