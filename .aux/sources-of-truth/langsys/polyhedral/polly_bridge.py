"""Optional Polly binding discovery and pipeline description kernel."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys._kernelkit import LangsysKernel, _copy_jsonish
from domainlet.langsys._catalog import contract_for
from domainlet.langsys.polyhedral._pollykit import polly_backend_status


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    status = polly_backend_status()
    return {
        "backend": status,
        "pipeline": [
            "scop_detection",
            "dependence",
            "schedule",
            "schedule_transform",
            "parallelism",
            "ast_generation",
        ],
        "payload_format": {
            "domain": "ISL union set",
            "accesses": "list of ISL union maps",
            "dependences": "ISL union map",
            "schedule": "ISL union map",
        },
        "requested": dict(payload),
    }


class _PollyBridgeKernel(LangsysKernel):
    def run(self, payload=None, **options):
        if payload is not None and not isinstance(payload, Mapping):
            raise TypeError(
                f"{self.name}: payload must be a mapping, got {type(payload).__name__}"
            )
        requested_operation = str(options.get("operation", self.operations[0]))
        diagnostics = []
        status = "ok"
        if requested_operation not in self.operations:
            status = "error"
            diagnostics.append(
                {
                    "severity": "error",
                    "code": "unsupported-operation",
                    "message": f"{self.name} does not advertise operation {requested_operation!r}",
                    "available_operations": list(self.operations),
                }
            )
            value = {}
        else:
            value = _run(dict(payload or {}), options)
        return {
            "kernel": self.name,
            "category": self.category,
            "stage": self.stage,
            "operations": list(self.operations),
            "input_types": list(self.input_types),
            "output_types": list(self.output_types),
            "description": self.description,
            "metadata": _copy_jsonish(self.metadata),
            "payload": _copy_jsonish(dict(payload or {})),
            "options": _copy_jsonish(dict(options)),
            "result": {
                "status": status,
                "operation": requested_operation,
                "value": value,
                "diagnostics": diagnostics,
            },
        }


_metadata = {
    "backend_family": "polly",
    "optional_dependency": "polly",
    "required_dependency": "islpy",
    "interop": {"format": "isl"},
}
_metadata["contract"] = contract_for(
    "langsys.polyhedral.polly_bridge", ("probe_backend", "describe_pipeline")
)
KERNEL = _PollyBridgeKernel(
    name="langsys.polyhedral.polly_bridge",
    category="polyhedral",
    stage="analysis",
    operations=("probe_backend", "describe_pipeline"),
    input_types=("mapping",),
    output_types=("polly_backend_report",),
    description="Report optional Polly bindings and the ISL interchange pipeline.",
    metadata=_metadata,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
