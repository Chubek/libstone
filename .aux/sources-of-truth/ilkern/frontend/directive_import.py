"""ILKERN frontend kernel: import directives from DomIL textual sources.

This is the kernel-facing half of the textual round trip (SPECS.md 21.7.1). It
expands the preprocessor/Lua directive phases of a ``.domil`` source and returns
the expanded text plus a structured directive stream. The actual parse into a
neutral module is performed by the textual driver
(``domil.textual.parser``); the emitter is ``ilkern.frontend.directive_emit``.
"""

from __future__ import annotations

import importlib
from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, as_list, dispatched
from domainlet.ilkern._kernelkit import make_kernel

_DIRECTIVE_NAMES = (
    ".module", ".profile", ".dialects", ".package", ".extern", ".funcsig",
    ".global", ".struct", ".union", ".typedef", ".section", ".text", ".data",
    ".rodata", ".bss", ".func", ".endfunc", ".bb", ".meta",
    ".define", ".equ", ".set", ".undef", ".include", ".incbin", ".incdir",
    ".if", ".ifdef", ".ifndef", ".ifeq", ".ifne", ".elseif", ".else", ".endif",
    ".macro", ".endm", ".invoke", ".repeat", ".endrep", ".while", ".endwhile",
    ".lua", ".end", ".error", ".warning", ".info", ".assert",
)


def _load_textual() -> Any:
    return importlib.import_module("domil.textual")


def _scan_directives(source: str) -> list[dict[str, Any]]:
    records: list[dict[str, Any]] = []
    for index, line in enumerate(source.splitlines(), start=1):
        stripped = line.strip()
        if not stripped.startswith("."):
            continue
        keyword = stripped.split(None, 1)[0]
        if keyword not in _DIRECTIVE_NAMES:
            continue
        rest = stripped[len(keyword):].strip()
        records.append({"line": index, "directive": keyword, "argument": rest})
    return records


def _import_source(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    source = str(request.get("source", payload.get("source", "")))
    include_paths = tuple(as_list(request.get("include_paths", [])))
    defines = as_mapping(request.get("defines", {}))
    try:
        textual = _load_textual()
    except Exception as exc:  # noqa: BLE001 - the driver may be absent
        return {
            "source": source,
            "directives": _scan_directives(source),
            "symbols": dict(defines),
            "diagnostics": [
                {
                    "severity": "error",
                    "code": "directive-kernel-unavailable",
                    "message": f"the textual driver is unavailable: {exc}",
                }
            ],
        }
    context = textual.DirectiveContext(include_paths=include_paths, defines=dict(defines))
    expanded = textual.expand(source, context)
    return {
        "source": expanded,
        "directives": _scan_directives(expanded),
        "symbols": dict(context.defines),
        "diagnostics": list(getattr(context, "diagnostics", []) or []),
    }


def _scan(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    source = str(request.get("source", payload.get("source", "")))
    directives = _scan_directives(source)
    kinds: dict[str, int] = {}
    for record in directives:
        kinds[record["directive"]] = kinds.get(record["directive"], 0) + 1
    return {"directives": directives, "count": len(directives), "kinds": kinds}


def _describe(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "source_kernel": "ilkern.frontend.directive_import",
        "phase_order": [
            "preprocessor", "lua_metavm", "ast_and_types",
            "symbol_pass", "codegen", "relocation",
        ],
        "directives": list(_DIRECTIVE_NAMES),
        "feeds": ["ilkern.frontend.directive_emit", "domil.textual.parser"],
    }


KERNEL = make_kernel(
    "ilkern.frontend.directive_import",
    category="frontend",
    stage="preprocessing",
    operations=("import_source", "scan_directives", "describe_directives"),
    input_types=("source_text", "include_paths"),
    output_types=("expanded_source", "directive_stream", "symbol_table"),
    description="Expand preprocessor/Lua directives from DomIL textual sources.",
    metadata={"dependencies": ["domil.textual.directives", "ilkern.metaprog.lua_bridge"]},
    executor=dispatched(
        {
            "import_source": _import_source,
            "expand_source": _import_source,
            "scan_directives": _scan,
            "describe_directives": _describe,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
