"""BFD symbol and archive index planning for BEKERN architecture backends."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern._kernelkit import make_bekern_kernel
from domainlet.bekern.arch._bfd import select_target, symbol_index


def _execute(operation: str, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> dict[str, Any]:
    target = select_target(payload)
    symbols = symbol_index(payload)
    if operation == "index_bfd_symbols":
        return {"target": target, "symbols": symbols, "count": len(symbols)}
    if operation == "resolve_bfd_symbols":
        defined = {symbol["name"] for symbol in symbols if symbol.get("section") not in {None, "UND", "undefined"}}
        unresolved = sorted(str(name) for name in payload.get("undefined", []) if str(name) not in defined)
        return {"target": target, "defined": sorted(defined), "unresolved": unresolved}
    if operation == "plan_bfd_archive":
        members = payload.get("members", [])
        member_list = members if isinstance(members, list | tuple) else [members]
        return {
            "target": target,
            "archive_index": [
                {"member": index, "name": str(member), "symbols": [symbol["name"] for symbol in symbols]}
                for index, member in enumerate(member_list)
            ],
        }
    raise ValueError(f"unsupported BFD symbol operation: {operation}")


KERNEL = make_bekern_kernel(
    "bekern.arch.bfd_symbols",
    category="arch",
    stage="backend",
    operations=("index_bfd_symbols", "resolve_bfd_symbols", "plan_bfd_archive"),
    input_types=("symbol_table", "archive_members", "bfd_target"),
    output_types=("symbol_index", "archive_index", "resolution_report"),
    description="Index BFD symbols, unresolved references, and archive members.",
    metadata={"tool": "bfd", "backend": "object-format"},
    executor=_execute,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
