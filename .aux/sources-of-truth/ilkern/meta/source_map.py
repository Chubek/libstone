"""ILKERN metadata kernel: build and query a source map for a neutral module.

The source map is the back-pointer surface that feeds DomDBG and Domfmt
(SPECS.md 21.7.3): every function/block/instruction that carries a ``location``
gets a stable entry that can be resolved forward (entity → source) or backward
(source line → entities). It is deliberately representation-only: it never
mutates the module.
"""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    function_blocks,
    module_functions,
    dispatched,
)
from domainlet.ilkern._kernelkit import make_kernel


def _entries(module: Mapping[str, Any]) -> list[dict[str, Any]]:
    entries: list[dict[str, Any]] = []
    for function in module_functions(module):
        function_name = str(function.get("name", "anonymous"))
        for block in function_blocks(function):
            block_name = str(block.get("name", "entry"))
            instructions = as_list(block.get("instructions", []))
            terminator = block.get("terminator")
            sequence = list(instructions) + ([terminator] if terminator else [])
            for index, instruction in enumerate(sequence):
                instruction = as_mapping(instruction)
                location = instruction.get("location")
                if not isinstance(location, Mapping):
                    continue
                entries.append({
                    "function": function_name,
                    "block": block_name,
                    "index": index,
                    "op": instruction.get("op", ""),
                    "result": instruction.get("result", ""),
                    "location": dict(location),
                })
    return entries


def _build(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    entries = _entries(module)
    by_function: dict[str, int] = {}
    by_file: dict[str, int] = {}
    for entry in entries:
        by_function[entry["function"]] = by_function.get(entry["function"], 0) + 1
        file_name = str(entry["location"].get("file", ""))
        by_file[file_name] = by_file.get(file_name, 0) + 1
    return {
        "entries": entries,
        "count": len(entries),
        "by_function": by_function,
        "by_file": by_file,
    }


def _resolve(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    source_map = request.get("source_map") or payload.get("source_map")
    if not isinstance(source_map, Mapping) or "entries" not in source_map:
        source_map = _build(request.get("module", request), payload, options)
    file_filter = request.get("file", options.get("file"))
    line = request.get("line", options.get("line"))
    matches = []
    for entry in source_map.get("entries", []) or []:
        location = as_mapping(entry.get("location", {}))
        if file_filter is not None and str(location.get("file", "")) != str(file_filter):
            continue
        if line is not None:
            number = int(location.get("line", 0) or 0)
            end_line = int(location.get("end_line", number) or number)
            if not (number <= int(line) <= end_line):
                continue
        matches.append(entry)
    return {"matches": matches, "count": len(matches), "query": {"file": file_filter, "line": line}}


def _describe(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "source_kernel": "ilkern.meta.source_map",
        "consumers": ["DomDBG", "Domfmt", "ilkern.backend.perf_profile"],
        "encodings": ["inline-json", "dwarf", "pdb"],
        "location_fields": ["file", "line", "column", "end_line", "end_column"],
    }


KERNEL = make_kernel(
    "ilkern.meta.source_map",
    category="meta",
    stage="metadata",
    operations=("build_source_map", "resolve_location", "describe_source_map"),
    input_types=("il_module", "source_location"),
    output_types=("source_map", "source_location_list"),
    description="Build and query source-location back-pointers for neutral modules.",
    metadata={"dependencies": []},
    executor=dispatched(
        {
            "build_source_map": _build,
            "resolve_location": _resolve,
            "describe_source_map": _describe,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
