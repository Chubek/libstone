"""ILKERN dialect kernel: declarative rewrite patterns over dialect operations."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.rewrite.system import KERNEL as FEKERN_REWRITE_SYSTEM
from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    ensure_block,
    ensure_module,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.core.il_dialect import KERNEL as CORE_DIALECT


def _pattern_of(payload: Mapping[str, Any]) -> dict[str, Any]:
    pattern = payload.get("pattern")
    if isinstance(pattern, Mapping):
        return as_mapping(pattern)
    raise ValueError("dialect patterns require a 'pattern' mapping")


def _rules_of(payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    rules = payload.get("rules")
    if isinstance(rules, list):
        return [as_mapping(item) for item in as_list(rules)]
    single = payload.get("pattern")
    if isinstance(single, Mapping):
        return [as_mapping(single)]
    return []


def _match_value(pattern: Any, value: Any, bindings: dict[str, Any]) -> bool:
    if isinstance(pattern, str) and pattern.startswith("?"):
        name = pattern
        if name in bindings:
            return bindings[name] == value
        bindings[name] = value
        return True
    if isinstance(pattern, Mapping):
        if not isinstance(value, Mapping):
            return False
        for key, sub_pattern in pattern.items():
            if key not in value:
                return False
            if not _match_value(sub_pattern, value[key], bindings):
                return False
        return True
    if isinstance(pattern, list):
        if not isinstance(value, list) or len(pattern) != len(value):
            return False
        return all(
            _match_value(sub_pattern, item, bindings)
            for sub_pattern, item in zip(pattern, value)
        )
    return pattern == value


def _instantiate(template: Any, bindings: Mapping[str, Any]) -> Any:
    if isinstance(template, str) and template.startswith("?") and template in bindings:
        return bindings[template]
    if isinstance(template, Mapping):
        return {key: _instantiate(value, bindings) for key, value in template.items()}
    if isinstance(template, list):
        return [_instantiate(item, bindings) for item in template]
    return template


def _define_pattern(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    pattern = _pattern_of(payload)
    source_op = as_mapping(pattern.get("source", {})).get("op", "anon")
    name = str(pattern.get("name", f"rule_{source_op}"))
    dialect = str(pattern.get("dialect", as_mapping(data).get("dialect", "custom")))
    defined = {
        "name": name,
        "dialect": dialect,
        "source": as_mapping(pattern.get("source", {})),
        "target": as_mapping(pattern.get("target", {})),
    }
    core_result = CORE_DIALECT.run(
        {"data": {"name": dialect, "operations": {}}, "operation": defined["source"]},
        operation="register_operation",
    )["result"]
    return {"pattern": defined, "core_dialect": core_result}


def _match_pattern(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    pattern = _pattern_of(payload)
    source = as_mapping(pattern.get("source", {}))
    matches: list[dict[str, Any]] = []
    for raw_function in as_list(ensure_module(data).get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            for position, instruction in enumerate(block_instructions(block)):
                bindings: dict[str, Any] = {}
                if _match_value(source, dict(instruction), bindings):
                    matches.append(
                        {
                            "function": str(function.get("name", "anonymous")),
                            "block": str(block.get("name", "entry")),
                            "position": position,
                            "bindings": {
                                key: value for key, value in bindings.items()
                            },
                        }
                    )
    return {"matches": matches, "total": len(matches)}


def _apply_rewrite(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    rules = _rules_of(payload)
    if not rules:
        raise ValueError("apply_rewrite requires 'rules' or a 'pattern' with source/target")
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    applied = 0
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                updated = dict(instruction)
                for rule in rules:
                    source = as_mapping(rule.get("source", {}))
                    bindings: dict[str, Any] = {}
                    if _match_value(source, updated, bindings):
                        target = as_mapping(rule.get("target", {}))
                        replacement = _instantiate(target, bindings)
                        if isinstance(replacement, Mapping):
                            merged = dict(updated)
                            merged.update(replacement)
                            updated = merged
                        applied += 1
                        break
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    return {"module": {**module, "functions": functions}, "applied": applied}


def _saturate_rewrites(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    rules = _rules_of(payload)
    if not rules:
        raise ValueError("saturate_rewrites requires 'rules' or a 'pattern' with source/target")
    module = ensure_module(data)
    functions = [as_mapping(item) for item in as_list(module.get("functions", []))]
    ast = [
        dict(instruction)
        for function in functions
        for raw_block in as_list(function.get("blocks", []))
        for instruction in block_instructions(ensure_block(raw_block))
    ]
    system_rules = [
        {
            "name": str(rule.get("name", f"rule_{index}")),
            "pattern": as_mapping(rule.get("source", {})),
            "replacement": as_mapping(rule.get("target", {})),
        }
        for index, rule in enumerate(rules)
    ]
    fekern_result = FEKERN_REWRITE_SYSTEM.run(
        {
            "rules": system_rules,
            "ast": ast,
            "order": str(payload.get("order", "post")),
            "max_iterations": int(payload.get("max_iterations", 64)),
        },
        operation="rewrite_fixpoint",
    )["result"]["value"]
    rewritten = fekern_result["ast"] if isinstance(fekern_result, Mapping) else ast
    flat = list(as_list(rewritten))
    position = 0
    for function in functions:
        new_blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            count = len(block_instructions(block))
            block["instructions"] = [
                as_mapping(item) for item in flat[position:position + count]
            ]
            position += count
            new_blocks.append(block)
        function["blocks"] = new_blocks
    return {
        "module": {**module, "functions": functions},
        "applications": fekern_result.get("applications", []) if isinstance(fekern_result, Mapping) else [],
        "iterations": fekern_result.get("iterations", 0) if isinstance(fekern_result, Mapping) else 0,
        "reached_fixpoint": fekern_result.get("reached_fixpoint", False) if isinstance(fekern_result, Mapping) else False,
    }


KERNEL = make_kernel(
    "ilkern.dialects.dialect_pattern_rewriter",
    category="dialects",
    stage="development",
    operations=("define_pattern", "match_pattern", "apply_rewrite", "saturate_rewrites"),
    input_types=("il_module", "dialect_spec", "rewrite_rules"),
    output_types=("il_module", "pattern_matches", "saturation_report"),
    description="Develop and apply declarative source/target rewrite patterns over dialect operations.",
    metadata={
        "dependencies": [
            "domainlet.fekern.rewrite.system",
            "domainlet.ilkern.core.il_dialect",
        ]
    },
    executor=dispatched(
        {
            "define_pattern": _define_pattern,
            "match_pattern": _match_pattern,
            "apply_rewrite": _apply_rewrite,
            "saturate_rewrites": _saturate_rewrites,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
