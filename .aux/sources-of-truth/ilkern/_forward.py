"""Forward wrappers from ILKERN aggregate kernels to LANGSYS kernels."""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from importlib import import_module
from typing import Any

from domainlet.ilkern._common import dispatched
from domainlet.ilkern._kernelkit import IlkernInputError, make_kernel


def _load_kernel(module_name: str) -> Any:
    module = import_module(module_name)
    kernel = getattr(module, "KERNEL", None)
    if kernel is None:
        raise IlkernInputError(f"{module_name} does not expose KERNEL")
    return kernel


def forward_kernel(
    name: str,
    *,
    category: str,
    stage: str,
    operations: Sequence[str],
    input_types: Sequence[str],
    output_types: Sequence[str],
    description: str,
    routes: Mapping[str, tuple[str, str]],
) -> Any:
    """Build a deterministic aggregate kernel over concrete LANGSYS kernels."""

    route_table = {str(op): (str(module), str(target)) for op, (module, target) in routes.items()}

    def _handler(operation: str):
        def _dispatch(_data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
            route = route_table.get(operation)
            if route is None:
                raise IlkernInputError(f"{name} does not route operation {operation!r}")
            module_name, target_operation = route
            forwarded_options = {key: value for key, value in options.items() if key != "operation"}
            result = _load_kernel(module_name).run(
                payload,
                operation=target_operation,
                **forwarded_options,
            )
            nested = result.get("result", {}) if isinstance(result, Mapping) else {}
            if nested.get("status", "error") != "ok":
                diagnostics = nested.get("diagnostics", [])
                detail = diagnostics[0].get("message", "routed kernel failed") if diagnostics else "routed kernel failed"
                raise IlkernInputError(f"{module_name}.{target_operation}: {detail}")
            return {
                "routed_kernel": module_name,
                "routed_operation": target_operation,
                "status": nested.get("status", "error"),
                "value": nested.get("value", {}),
                "diagnostics": nested.get("diagnostics", []),
            }

        return _dispatch

    def _missing(operation: str, _data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
        raise IlkernInputError(f"{name} does not route operation {operation!r}")

    return make_kernel(
        name,
        category=category,
        stage=stage,
        operations=tuple(operations),
        input_types=tuple(input_types),
        output_types=tuple(output_types),
        description=description,
        metadata={
            "forward": True,
            "dependencies": sorted({module for module, _operation in route_table.values()}),
            "routes": {
                operation: {"kernel": module, "operation": target_operation}
                for operation, (module, target_operation) in sorted(route_table.items())
            },
        },
        executor=dispatched(
            {operation: _handler(operation) for operation in operations},
            default=_missing,
        ),
    )
