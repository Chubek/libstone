"""ILKERN verify kernel: SSA invariants, phi consistency, and reachability."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    ensure_block,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.fekern.validation.cfg_validation import KERNEL as FEKERN_CFG_VALIDATION
from domainlet.langsys.validator.ir_invariants import KERNEL as LANGSYS_INVARIANTS
from domainlet.langsys.validator.reachability import KERNEL as LANGSYS_REACHABILITY
from domainlet.langsys.validator.type_soundness import KERNEL as LANGSYS_TYPE_SOUNDNESS


def _operand_names(instruction: Mapping[str, Any]) -> list[str]:
    operands = instruction.get("operands", instruction.get("args", []))
    return [str(item) for item in as_list(operands)]


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _definitions(data: Any) -> dict[str, dict[str, Any]]:
    definitions: dict[str, dict[str, Any]] = {}
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            block_name = str(block.get("name", "entry"))
            for instruction in block_instructions(block):
                result = instruction.get("result")
                if result:
                    definitions[str(result)] = {
                        "function": name,
                        "block": block_name,
                        "op": _op_of(instruction),
                    }
        for param in as_list(function.get("params", [])):
            if isinstance(param, Mapping):
                param_name = param.get("name")
            else:
                param_name = param
            if not param_name:
                continue
            definitions[str(param_name)] = {"function": name, "block": None, "op": "param"}
    return definitions


def _check_ssa_properties(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    diagnostics: list[dict[str, Any]] = []
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        seen: set[str] = set()
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            for instruction in block_instructions(block):
                result = instruction.get("result")
                if not result:
                    continue
                result = str(result)
                if result in seen:
                    diagnostics.append(
                        {
                            "severity": "error",
                            "code": "multiple-definitions",
                            "message": f"{name}: {result} defined more than once",
                        }
                    )
                seen.add(result)
    definitions = _definitions(data)
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            for instruction in block_instructions(block):
                for operand in _operand_names(instruction):
                    if operand not in definitions and not _is_literal(operand):
                        diagnostics.append(
                            {
                                "severity": "error",
                                "code": "use-without-def",
                                "message": f"{name}: operand {operand} has no definition",
                            }
                        )
    langsys_result = LANGSYS_INVARIANTS.run(
        {"data": data}, operation="check_ssa_properties"
    )["result"]
    return {
        "valid": not diagnostics,
        "diagnostics": diagnostics,
        "langsys": langsys_result,
    }


def _is_literal(value: str) -> bool:
    try:
        float(value)
        return True
    except ValueError:
        return value in {"null", "nullptr", "true", "false", "none", "nil", "undef"}


def _check_phi_consistency(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    diagnostics: list[dict[str, Any]] = []
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        predecessors: dict[str, set[str]] = {}
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            label = str(block.get("name", "entry"))
            for successor in as_list(block.get("successors", [])):
                predecessors.setdefault(str(successor), set()).add(label)
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            label = str(block.get("name", "entry"))
            expected = sorted(predecessors.get(label, set()))
            for instruction in block_instructions(block):
                if _op_of(instruction) != "phi":
                    continue
                incoming = [
                    str(as_mapping(item).get("block", as_mapping(item).get("from", "")))
                    for item in as_list(instruction.get("incoming", []))
                ]
                if sorted(set(incoming)) != expected:
                    diagnostics.append(
                        {
                            "severity": "error",
                            "code": "phi-predecessor-mismatch",
                            "message": (
                                f"{name}/{label}: phi incoming {sorted(set(incoming))}"
                                f" does not match predecessors {expected}"
                            ),
                        }
                    )
    return {"valid": not diagnostics, "diagnostics": diagnostics}


def _check_reachability(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    report: dict[str, Any] = {}
    dead_total = 0
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        entry = str(function.get("entry", "entry"))
        blocks = {
            str(ensure_block(item).get("name", "entry")): ensure_block(item)
            for item in as_list(function.get("blocks", []))
        }
        if not blocks:
            continue
        if entry not in blocks:
            entry = next(iter(blocks))
        reachable: set[str] = set()
        stack = [entry]
        while stack:
            current = stack.pop()
            if current in reachable:
                continue
            reachable.add(current)
            for successor in as_list(blocks[current].get("successors", [])):
                successor = str(successor)
                if successor in blocks:
                    stack.append(successor)
        dead = sorted(set(blocks) - reachable)
        dead_total += len(dead)
        report[name] = {"entry": entry, "reachable": sorted(reachable), "dead_blocks": dead}
    langsys_result = LANGSYS_REACHABILITY.run(
        {"data": data}, operation="compute_reachable"
    )["result"]
    return {
        "reachability": report,
        "dead_blocks": dead_total,
        "langsys": langsys_result,
    }


def _verify_module(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    ssa = _check_ssa_properties(data, _payload, _options)
    phi = _check_phi_consistency(data, _payload, _options)
    reach = _check_reachability(data, _payload, _options)
    diagnostics = [*ssa["diagnostics"], *phi["diagnostics"]]
    structure: list[dict[str, Any]] = []
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        if not as_list(function.get("blocks", [])):
            structure.append(
                {"severity": "error", "code": "empty-function", "message": f"{name}: no blocks"}
            )
    fekern_result = FEKERN_CFG_VALIDATION.run(
        {"data": {"functions": [str(item.get("name", "anonymous")) for item in module_functions(data)]}},
        operation="validate_input",
    )["result"]
    soundness_result = LANGSYS_TYPE_SOUNDNESS.run(
        {"data": data}, operation="validate_input"
    )["result"]
    diagnostics.extend(structure)
    return {
        "valid": not diagnostics,
        "diagnostics": diagnostics,
        "dead_blocks": reach["dead_blocks"],
        "reachability": reach["reachability"],
        "fekern": fekern_result,
        "langsys_soundness": soundness_result,
    }


KERNEL = make_kernel(
    "ilkern.verify.ir_verifier",
    category="verify",
    stage="middle",
    operations=("verify_module", "check_ssa_properties", "check_phi_consistency", "check_reachability"),
    input_types=("il_module", "ir_function"),
    output_types=("verification_report", "diagnostics"),
    description="Verify ILKERN modules: SSA properties, phi consistency, and block reachability.",
    metadata={
        "dependencies": [
            "domainlet.langsys.validator.ir_invariants",
            "domainlet.langsys.validator.reachability",
            "domainlet.langsys.validator.type_soundness",
            "domainlet.fekern.validation.cfg_validation",
        ]
    },
    executor=dispatched(
        {
            "verify_module": _verify_module,
            "check_ssa_properties": _check_ssa_properties,
            "check_phi_consistency": _check_phi_consistency,
            "check_reachability": _check_reachability,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
