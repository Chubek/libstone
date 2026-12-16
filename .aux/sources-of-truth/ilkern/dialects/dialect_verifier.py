"""ILKERN dialect kernel: verification of dialect specs and their operations."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.validation.cfg_validation import KERNEL as FEKERN_CFG_VALIDATION
from domainlet.fekern.validation.syntactic import get_advertisement as fekern_syntactic_advertisement
from domainlet.ilkern._common import as_list, as_mapping, dispatched, walk_instructions
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.core.il_dialect import KERNEL as CORE_DIALECT

_KNOWN_TRAITS = {
    "pure",
    "terminator",
    "memory",
    "side_effect",
    "commutative",
    "associative",
    "idempotent",
    "has_result",
    "variadic",
}


def _dialect_of(data: Any) -> dict[str, Any]:
    return as_mapping(as_mapping(data).get("dialect", data))


def _operations_of(dialect: Mapping[str, Any]) -> dict[str, dict[str, Any]]:
    operations = dialect.get("operations", {})
    if isinstance(operations, Mapping):
        return {str(name): as_mapping(spec) for name, spec in operations.items()}
    table: dict[str, dict[str, Any]] = {}
    for item in as_list(operations):
        spec = as_mapping(item)
        name = str(spec.get("name", spec.get("op", "")))
        if name:
            table[name] = spec
    return table


def _module_dialects(data: Any) -> dict[str, dict[str, Any]]:
    dialects: dict[str, dict[str, Any]] = {}
    for item in as_list(as_mapping(data).get("dialects", [])):
        dialect = as_mapping(item)
        name = str(dialect.get("name", "custom"))
        dialects[name] = dialect
    return dialects


def _verify_dialect(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = _dialect_of(data)
    diagnostics: list[dict[str, Any]] = []
    name = str(dialect.get("name", ""))
    if not name:
        diagnostics.append(
            {"severity": "error", "code": "missing-name", "message": "dialect requires a name"}
        )
    operations = _operations_of(dialect)
    for op_name, spec in operations.items():
        if not isinstance(spec.get("operands", 2), int):
            diagnostics.append(
                {
                    "severity": "error",
                    "code": "bad-arity",
                    "message": f"operation {op_name}: operands must be an integer",
                }
            )
        for trait in as_list(spec.get("traits", [])):
            if str(trait) not in _KNOWN_TRAITS:
                diagnostics.append(
                    {
                        "severity": "warning",
                        "code": "unknown-trait",
                        "message": f"operation {op_name}: unknown trait {trait!r}",
                    }
                )
    core_result = CORE_DIALECT.run(
        {"data": {"name": name, "operations": {op: {} for op in operations}}},
        operation="describe_dialect",
    )["result"]
    return {
        "valid": not any(item["severity"] == "error" for item in diagnostics),
        "dialect": name,
        "operations": sorted(operations),
        "diagnostics": diagnostics,
        "core_dialect": core_result,
        "fekern_syntactic": fekern_syntactic_advertisement(),
    }


def _registered_ops(data: Any) -> dict[str, dict[str, Any]]:
    table: dict[str, dict[str, Any]] = {}
    module = as_mapping(data)
    for dialect in _module_dialects(module).values():
        for op_name, spec in _operations_of(dialect).items():
            namespace = str(dialect.get("name", "custom"))
            table[f"{namespace}.{op_name}"] = spec
            table.setdefault(op_name, spec)
    inline = as_mapping(module.get("dialect", {}))
    if inline.get("name"):
        for op_name, spec in _operations_of(inline).items():
            table[f"{inline.get('name')}.{op_name}"] = spec
            table.setdefault(op_name, spec)
    return table


def _check_operation_invariants(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    registered = _registered_ops(data)
    diagnostics: list[dict[str, Any]] = []
    used: list[str] = []
    for instruction in walk_instructions(data):
        op = str(instruction.get("op", instruction.get("opcode", "nop")))
        used.append(op)
        if op not in registered:
            diagnostics.append(
                {
                    "severity": "error",
                    "code": "unregistered-op",
                    "message": f"operation {op!r} is not registered in any module dialect",
                }
            )
    unused = sorted(set(registered) - set(used))
    fekern_result = FEKERN_CFG_VALIDATION.run(
        {"data": {"used": sorted(set(used))}}, operation="validate_input"
    )["result"]
    return {
        "valid": not diagnostics,
        "used_operations": sorted(set(used)),
        "unused_operations": unused,
        "diagnostics": diagnostics,
        "fekern": fekern_result,
    }


def _check_operand_arities(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    registered = _registered_ops(data)
    diagnostics: list[dict[str, Any]] = []
    for instruction in walk_instructions(data):
        op = str(instruction.get("op", instruction.get("opcode", "nop")))
        spec = registered.get(op)
        if spec is None:
            continue
        declared = spec.get("operands")
        traits = [str(item) for item in as_list(spec.get("traits", []))]
        if declared is None or "variadic" in traits or not isinstance(declared, int):
            continue
        operands = as_list(instruction.get("operands", instruction.get("args", [])))
        if len(operands) != int(declared):
            diagnostics.append(
                {
                    "severity": "error",
                    "code": "arity-mismatch",
                    "message": (
                        f"operation {op!r} expects {declared} operands but received {len(operands)}"
                    ),
                }
            )
    return {"valid": not diagnostics, "diagnostics": diagnostics}


def _lint_dialect(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    invariants = _check_operation_invariants(data, _payload, _options)
    dialect = _dialect_of(data)
    warnings: list[dict[str, Any]] = []
    for op_name, spec in _operations_of(dialect).items():
        if not spec.get("summary"):
            warnings.append(
                {
                    "severity": "warning",
                    "code": "missing-summary",
                    "message": f"operation {op_name} lacks a summary",
                }
            )
    return {
        "errors": invariants["diagnostics"],
        "warnings": warnings,
        "unused_operations": invariants["unused_operations"],
    }


KERNEL = make_kernel(
    "ilkern.dialects.dialect_verifier",
    category="dialects",
    stage="development",
    operations=("verify_dialect", "check_operation_invariants", "check_operand_arities", "lint_dialect"),
    input_types=("dialect_spec", "il_module"),
    output_types=("dialect_verification", "diagnostics"),
    description="Verify dialect specifications and module operations against registered dialect contracts.",
    metadata={
        "dependencies": [
            "domainlet.ilkern.core.il_dialect",
            "domainlet.fekern.validation.syntactic",
            "domainlet.fekern.validation.cfg_validation",
        ]
    },
    executor=dispatched(
        {
            "verify_dialect": _verify_dialect,
            "check_operation_invariants": _check_operation_invariants,
            "check_operand_arities": _check_operand_arities,
            "lint_dialect": _lint_dialect,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
