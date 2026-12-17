"""BFD section and relocation planning for BEKERN architecture backends."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern._kernelkit import make_bekern_kernel
from domainlet.bekern.arch._bfd import relocation_plan, section_plan, select_target


def _execute(operation: str, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> dict[str, Any]:
    target = select_target(payload)
    if operation == "plan_bfd_sections":
        sections = section_plan(payload)
        return {"target": target, "sections": sections, "count": len(sections)}
    if operation == "map_bfd_sections":
        sections = section_plan(payload)
        return {
            "target": target,
            "section_map": [{**section, "container": target["container"], "bfd_target": target["name"]} for section in sections],
        }
    if operation == "encode_bfd_relocations":
        relocations = relocation_plan(payload)
        return {"target": target, "relocations": relocations, "count": len(relocations)}
    raise ValueError(f"unsupported BFD section operation: {operation}")


KERNEL = make_bekern_kernel(
    "bekern.arch.bfd_sections",
    category="arch",
    stage="backend",
    operations=("plan_bfd_sections", "map_bfd_sections", "encode_bfd_relocations"),
    input_types=("section_plan", "relocation_plan", "bfd_target"),
    output_types=("section_map", "relocation_records"),
    description="Plan BFD sections and relocation records for architecture object formats.",
    metadata={"tool": "bfd", "backend": "object-format"},
    executor=_execute,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
