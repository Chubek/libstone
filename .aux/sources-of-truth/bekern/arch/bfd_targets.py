"""BFD target discovery and selection for BEKERN architecture backends."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern._kernelkit import make_bekern_kernel
from domainlet.bekern.arch._bfd import select_target, target_records


def _execute(operation: str, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> dict[str, Any]:
    if operation == "list_bfd_targets":
        records = target_records()
        return {"targets": records, "count": len(records)}
    if operation == "select_bfd_target":
        return {"target": select_target(payload)}
    if operation == "describe_bfd_target":
        target = select_target(payload)
        return {"target": target, "aliases": [target["name"], target["arch"], f"{target['container']}-{target['arch']}"]}
    raise ValueError(f"unsupported BFD target operation: {operation}")


KERNEL = make_bekern_kernel(
    "bekern.arch.bfd_targets",
    category="arch",
    stage="backend",
    operations=("list_bfd_targets", "select_bfd_target", "describe_bfd_target"),
    input_types=("object_plan", "target_triple", "bfd_target"),
    output_types=("bfd_target", "target_descriptor"),
    description="Discover and select BFD-style architecture/object targets.",
    metadata={"tool": "bfd", "backend": "object-format"},
    executor=_execute,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
