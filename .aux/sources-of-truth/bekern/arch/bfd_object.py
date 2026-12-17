"""BFD object descriptor planning for BEKERN architecture backends."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern._kernelkit import make_bekern_kernel
from domainlet.bekern.arch._bfd import object_descriptor


def _execute(operation: str, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> dict[str, Any]:
    descriptor = object_descriptor(payload)
    if operation == "normalize_bfd_object":
        return {"object": descriptor}
    if operation == "summarize_bfd_object":
        return {
            "target": descriptor["target"],
            "format": descriptor["format"],
            "sections": len(descriptor["sections"]),
            "symbols": len(descriptor["symbols"]),
            "relocations": len(descriptor["relocations"]),
        }
    if operation == "plan_bfd_output":
        return {
            "object": descriptor,
            "write_order": ["header", "sections", "symbols", "relocations", "string_tables"],
        }
    raise ValueError(f"unsupported BFD object operation: {operation}")


KERNEL = make_bekern_kernel(
    "bekern.arch.bfd_object",
    category="arch",
    stage="backend",
    operations=("normalize_bfd_object", "summarize_bfd_object", "plan_bfd_output"),
    input_types=("object_plan", "sections", "symbols", "relocations"),
    output_types=("bfd_object", "object_summary", "object_write_plan"),
    description="Normalize and plan BFD-style object descriptors.",
    metadata={"tool": "bfd", "backend": "object-format"},
    executor=_execute,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
