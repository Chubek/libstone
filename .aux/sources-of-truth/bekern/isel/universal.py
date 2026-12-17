"""Z3 model for Blindell's Universal Instruction Selection.

The implementation intentionally accepts plain JSON-compatible mappings.  A
caller may provide matches produced by an external graph matcher, or provide a
small pattern set and let :func:`identify_matches` create the trivial
operation-sized matches.  This keeps graph matching separate from the
optimization model while still making the domainlet useful on its own.
"""

from __future__ import annotations

from collections.abc import Iterable, Mapping, Sequence
from copy import deepcopy
from dataclasses import dataclass
from typing import Any

import z3

from domainlet.bekern._common import BackendInputError


def _as_list(value: Any) -> list[Any]:
    if value is None:
        return []
    if isinstance(value, (str, bytes)) or isinstance(value, Mapping):
        return [value]
    if isinstance(value, Iterable):
        return list(value)
    return [value]


def _identifier(value: Any, fallback: str) -> str:
    if isinstance(value, Mapping):
        for key in ("id", "name", "node", "operation", "opcode"):
            if value.get(key) is not None:
                return str(value[key])
    return str(value) if value is not None else fallback


def _frequency(block: Any) -> float:
    if isinstance(block, Mapping):
        value = block.get("frequency", block.get("freq", 1))
        try:
            return float(value)
        except (TypeError, ValueError):
            return 1.0
    return 1.0


def _cost(value: Any) -> int:
    try:
        numeric = float(value)
    except (TypeError, ValueError):
        numeric = 1.0
    if numeric < 0:
        raise BackendInputError("match costs must be non-negative")
    return int(round(numeric * 1000))


@dataclass(frozen=True)
class _NormalizedMatch:
    identifier: str
    covers: frozenset[str]
    defines: frozenset[str]
    requires: tuple[frozenset[str], ...]
    cost: int
    instruction: dict[str, Any]
    allowed_places: frozenset[str]
    spans: frozenset[str]
    consumes: frozenset[str]
    stores: dict[str, frozenset[str]]
    fallthrough: str | None


def _program_parts(program: Mapping[str, Any]) -> tuple[list[dict[str, Any]], list[dict[str, Any]], list[str]]:
    raw_operations = program.get("operations", program.get("nodes", program.get("instructions", program.get("ir", ()))))
    if isinstance(raw_operations, Mapping):
        raw_operations = [
            {"id": key, **(value if isinstance(value, Mapping) else {"opcode": value})}
            for key, value in raw_operations.items()
        ]
    if isinstance(raw_operations, (str, bytes)) or not isinstance(raw_operations, Sequence):
        raise BackendInputError("program operations/nodes/instructions must be a sequence or mapping")
    operations: list[dict[str, Any]] = []
    for index, operation in enumerate(raw_operations):
        if isinstance(operation, Mapping):
            item = dict(operation)
        else:
            item = {"opcode": str(operation)}
        item.setdefault("id", f"op{index}")
        item["id"] = str(item["id"])
        operations.append(item)

    raw_blocks = program.get("blocks", ())
    if isinstance(raw_blocks, Mapping):
        raw_blocks = [
            {"id": key, **(value if isinstance(value, Mapping) else {})}
            for key, value in raw_blocks.items()
        ]
    if isinstance(raw_blocks, (str, bytes)) or not isinstance(raw_blocks, Sequence):
        raise BackendInputError("program blocks must be a sequence or mapping")
    blocks: list[dict[str, Any]] = []
    for index, block in enumerate(raw_blocks):
        item = dict(block) if isinstance(block, Mapping) else {"id": str(block)}
        item.setdefault("id", f"bb{index}")
        item["id"] = str(item["id"])
        blocks.append(item)
    if not blocks:
        inferred = sorted({str(item.get("block")) for item in operations if item.get("block") is not None})
        blocks = [{"id": block} for block in inferred] or [{"id": "entry", "frequency": 1}]
    block_ids = [str(item["id"]) for item in blocks]
    if len(set(block_ids)) != len(block_ids):
        raise BackendInputError("program blocks must have unique ids")
    operation_ids = [str(item["id"]) for item in operations]
    if len(set(operation_ids)) != len(operation_ids):
        raise BackendInputError("program operations must have unique ids")
    for index, operation in enumerate(operations):
        operation.setdefault("block", block_ids[0])
        operation["block"] = str(operation["block"])
        if operation["block"] not in block_ids:
            raise BackendInputError(
                f"operation {operation['id']!r} references unknown block {operation['block']!r}"
            )
        operation.setdefault("opcode", operation.get("op", operation.get("name", f"op{index}")))
    return operations, blocks, block_ids


def identify_matches(
    program: Mapping[str, Any],
    patterns: Sequence[Mapping[str, Any]] | Mapping[str, Any],
) -> list[dict[str, Any]]:
    """Create match candidates from simple opcode/pattern descriptions.

    Rich graph matching can be performed by a caller and passed as ``matches``
    directly to :func:`solve_universal`.  For simple patterns this helper
    creates one candidate per operation, and supports multi-operation patterns
    through an explicit ``covers`` list.
    """
    operations, _, _ = _program_parts(program)
    operation_by_id = {str(item["id"]): item for item in operations}
    if isinstance(patterns, Mapping):
        pattern_items = []
        for key, value in patterns.items():
            item = dict(value) if isinstance(value, Mapping) else {"machine_opcode": value}
            item.setdefault("source_opcode", key)
            item.setdefault("name", key)
            pattern_items.append(item)
    elif isinstance(patterns, Sequence) and not isinstance(patterns, (str, bytes)):
        pattern_items = [dict(item) for item in patterns]
    else:
        raise BackendInputError("patterns must be a sequence or mapping")

    matches: list[dict[str, Any]] = []
    counter = 0
    for pattern in pattern_items:
        pattern_opcode = pattern.get(
            "source_opcode",
            pattern.get("ir_opcode", pattern.get("opcode", pattern.get("op", pattern.get("root")))),
        )
        explicit_covers = pattern.get("covers", pattern.get("nodes"))
        if explicit_covers:
            covers = [str(item) for item in _as_list(explicit_covers)]
            if any(item not in operation_by_id for item in covers):
                raise BackendInputError(f"pattern references unknown operation in covers: {covers!r}")
            if pattern_opcode is not None:
                root_operation = operation_by_id[covers[0]]
                if str(root_operation.get("opcode", root_operation.get("op"))) != str(pattern_opcode):
                    continue
            match = dict(pattern)
            match.pop("covers", None)
            match.pop("nodes", None)
            match.update(
                {
                    "id": str(pattern.get("id", pattern.get("name", f"match{counter}"))) + f"@{covers[0]}",
                    "covers": covers,
                    "defines": pattern.get("defines", covers),
                    "instruction": pattern.get(
                        "instruction",
                        {"opcode": pattern.get("machine_opcode", pattern.get("target_opcode", pattern.get("name", pattern_opcode)))},
                    ),
                }
            )
            matches.append(match)
            counter += 1
            continue
        for operation in operations:
            if pattern_opcode is not None and str(operation.get("opcode", operation.get("op"))) != str(pattern_opcode):
                continue
            covers = [str(operation["id"])]
            match = dict(pattern)
            match.pop("covers", None)
            match.pop("nodes", None)
            match.update(
                {
                    "id": str(pattern.get("id", pattern.get("name", f"match{counter}"))) + f"@{operation['id']}",
                    "covers": covers,
                    "defines": pattern.get("defines", [operation["id"]]),
                    "instruction": pattern.get(
                        "instruction",
                        {"opcode": pattern.get("machine_opcode", pattern.get("target_opcode", pattern.get("name", pattern_opcode)))},
                    ),
                }
            )
            matches.append(match)
            counter += 1
    return matches


class UniversalInstructionSelector:
    """Build and solve a Blindell-style universal instruction model."""

    def __init__(
        self,
        program: Mapping[str, Any],
        matches: Sequence[Mapping[str, Any]],
        *,
        locations: Sequence[str] | None = None,
        optimize: str = "execution",
        timeout_ms: int | None = None,
    ) -> None:
        if not isinstance(program, Mapping):
            raise BackendInputError("program must be a mapping")
        if isinstance(matches, (str, bytes)) or not isinstance(matches, Sequence):
            raise BackendInputError("matches must be a sequence")
        self.program = deepcopy(dict(program))
        self.operations, self.blocks, self.block_ids = _program_parts(program)
        self.operation_ids = [str(item["id"]) for item in self.operations]
        self.operation_blocks = {str(item["id"]): str(item["block"]) for item in self.operations}
        self.block_frequency = {str(item["id"]): _frequency(item) for item in self.blocks}
        self.locations = [str(item) for item in (locations or program.get("locations", ("reg", "mem")))]
        if not self.locations:
            raise BackendInputError("at least one location is required")
        self.optimize = str(optimize)
        self.timeout_ms = timeout_ms
        self.matches = self._normalize_matches(matches)
        self._solver: z3.Optimize | None = None
        self._variables: dict[str, Any] = {}

    def _normalize_matches(self, matches: Sequence[Mapping[str, Any]]) -> list[_NormalizedMatch]:
        result: list[_NormalizedMatch] = []
        operation_set = set(self.operation_ids)
        block_set = set(self.block_ids)
        identifiers: set[str] = set()
        for index, raw in enumerate(matches):
            if not isinstance(raw, Mapping):
                raise BackendInputError("each match must be a mapping")
            identifier = str(raw.get("id", raw.get("name", f"match{index}")))
            if identifier in identifiers:
                raise BackendInputError(f"match identifiers must be unique: {identifier!r}")
            identifiers.add(identifier)
            covers = frozenset(str(item) for item in _as_list(raw.get("covers", raw.get("nodes"))))
            if not covers or not covers <= operation_set:
                raise BackendInputError(f"match {identifier!r} must cover known operations")
            defines = frozenset(str(item) for item in _as_list(raw.get("defines", raw.get("outputs", covers))))
            if not defines <= operation_set:
                raise BackendInputError(f"match {identifier!r} defines unknown operations")
            raw_requires = raw.get("requires", raw.get("inputs", raw.get("non_leaf_inputs", ())))
            requires: list[frozenset[str]] = []
            for requirement in _as_list(raw_requires):
                if isinstance(requirement, Mapping):
                    producers = requirement.get("producers", requirement.get("matches", requirement.get("value", ())))
                else:
                    producers = requirement
                producers_set = frozenset(str(item) for item in _as_list(producers))
                if producers_set:
                    requires.append(producers_set)
            stores_raw = raw.get("stores", raw.get("locations", {}))
            stores: dict[str, frozenset[str]] = {}
            if isinstance(stores_raw, Mapping):
                for datum, allowed in stores_raw.items():
                    allowed_set = frozenset(str(item) for item in _as_list(allowed))
                    if not allowed_set <= set(self.locations):
                        raise BackendInputError(f"match {identifier!r} uses unknown location")
                    stores[str(datum)] = allowed_set
            raw_places = frozenset(str(item) for item in _as_list(raw.get("allowed_places", raw.get("places", block_set))))
            if not raw_places <= block_set:
                raise BackendInputError(f"match {identifier!r} uses unknown placement block")
            allowed_places = raw_places & block_set
            if not allowed_places:
                allowed_places = frozenset(block_set)
            if "allowed_places" not in raw and "places" not in raw:
                covered_blocks = {
                    self.operation_blocks[operation_id]
                    for operation_id in covers
                    if operation_id in self.operation_blocks
                }
                if covered_blocks:
                    allowed_places = frozenset(covered_blocks)
            spans = frozenset(str(item) for item in _as_list(raw.get("spans", ())))
            consumes = frozenset(str(item) for item in _as_list(raw.get("consumes", ())))
            if not spans <= block_set or not consumes <= block_set:
                raise BackendInputError(f"match {identifier!r} references unknown span/consumed block")
            instruction = raw.get("instruction", raw.get("machine_instruction", {"opcode": raw.get("opcode", identifier)}))
            result.append(
                _NormalizedMatch(
                    identifier=identifier,
                    covers=covers,
                    defines=defines,
                    requires=tuple(requires),
                    cost=_cost(raw.get("cost", 1)),
                    instruction=dict(instruction) if isinstance(instruction, Mapping) else {"opcode": str(instruction)},
                    allowed_places=allowed_places,
                    spans=spans,
                    consumes=consumes,
                    stores=stores,
                    fallthrough=str(raw["fallthrough"]) if raw.get("fallthrough") is not None else None,
                )
            )
        if not result:
            raise BackendInputError("at least one match is required")
        return result

    def build_model(self) -> z3.Optimize:
        solver = z3.Optimize()
        if self.timeout_ms is not None:
            solver.set(timeout=int(self.timeout_ms))
        null_place = len(self.block_ids)
        selected = [z3.Bool(f"sel_{index}") for index in range(len(self.matches))]
        places = [z3.Int(f"place_{index}") for index in range(len(self.matches))]
        operation_locations = {
            operation_id: z3.Int(f"loc_{operation_id}") for operation_id in self.operation_ids
        }
        block_order = [z3.Int(f"order_{block_id}") for block_id in self.block_ids]
        self._variables = {
            "selected": selected,
            "places": places,
            "locations": operation_locations,
            "block_order": block_order,
            "null_place": null_place,
        }

        for operation_id in self.operation_ids:
            covering = [
                z3.If(selected[index], 1, 0)
                for index, match in enumerate(self.matches)
                if operation_id in match.covers
            ]
            if not covering:
                raise BackendInputError(f"operation {operation_id!r} has no covering match")
            solver.add(z3.Sum(covering) == 1)

        for index, match in enumerate(self.matches):
            solver.add(places[index] >= 0, places[index] <= null_place)
            solver.add(z3.Implies(z3.Not(selected[index]), places[index] == null_place))
            solver.add(
                z3.Implies(
                    selected[index],
                    z3.Or(*[places[index] == self.block_ids.index(block) for block in match.allowed_places]),
                )
            )
            for producers in match.requires:
                available = [
                    selected[producer_index]
                    for producer_index, producer in enumerate(self.matches)
                    if producer.identifier in producers
                ]
                solver.add(z3.Implies(selected[index], z3.Or(*available) if available else z3.BoolVal(False)))
            for block in match.consumes:
                block_index = self.block_ids.index(block)
                for other_place in places:
                    solver.add(z3.Implies(selected[index], other_place != block_index))
            for datum, allowed in match.stores.items():
                if datum in operation_locations:
                    solver.add(
                        z3.Implies(
                            selected[index],
                            z3.Or(*[operation_locations[datum] == self.locations.index(location) for location in allowed]),
                        )
                    )
            if match.fallthrough is not None and match.fallthrough in self.block_ids:
                target_index = self.block_ids.index(match.fallthrough)
                solver.add(
                    z3.Implies(
                        selected[index],
                        z3.Or(
                            *[
                                z3.And(places[index] == block_index, block_order[target_index] == block_order[block_index] + 1)
                                for block_index in range(len(self.block_ids))
                            ]
                        ),
                    )
                )

        for location in operation_locations.values():
            solver.add(location >= 0, location < len(self.locations))
        solver.add(z3.Distinct(*block_order))
        for order in block_order:
            solver.add(order >= 0, order < len(self.block_ids))
        entry = str(self.program.get("entry", self.block_ids[0]))
        if entry in self.block_ids:
            solver.add(block_order[self.block_ids.index(entry)] == 0)

        costs = []
        for index, match in enumerate(self.matches):
            placement_cost = [
                z3.If(places[index] == block_index, int(round(self.block_frequency[block] * match.cost)), 0)
                for block_index, block in enumerate(self.block_ids)
            ]
            costs.append(z3.Sum(placement_cost))
        objective = z3.Sum(costs)
        if self.optimize in {"size", "code_size"}:
            objective = z3.Sum([z3.If(selected[index], match.cost, 0) for index, match in enumerate(self.matches)])
        solver.minimize(objective)
        self._variables["objective"] = objective
        self._solver = solver
        return solver

    def solve(self) -> dict[str, Any]:
        solver = self.build_model()
        result = solver.check()
        if result == z3.unsat:
            return {"status": "unsat", "diagnostics": ["no legal universal instruction cover exists"]}
        if result == z3.unknown:
            return {"status": "unknown", "diagnostics": [solver.reason_unknown()]}
        model = solver.model()
        selected = self._variables["selected"]
        places = self._variables["places"]
        selected_indices = [index for index, variable in enumerate(selected) if z3.is_true(model.eval(variable, model_completion=True))]
        placement_values = {
            self.matches[index].identifier: self.block_ids[model.eval(places[index], model_completion=True).as_long()]
            for index in selected_indices
        }
        location_values = {
            datum: self.locations[model.eval(variable, model_completion=True).as_long()]
            for datum, variable in self._variables["locations"].items()
        }
        order_values = sorted(
            self.block_ids,
            key=lambda block: model.eval(self._variables["block_order"][self.block_ids.index(block)], model_completion=True).as_long(),
        )
        instructions = []
        for index in sorted(selected_indices, key=lambda item: (placement_values[self.matches[item].identifier], item)):
            instruction = deepcopy(self.matches[index].instruction)
            instruction.setdefault("match", self.matches[index].identifier)
            instruction.setdefault("block", placement_values[self.matches[index].identifier])
            instructions.append(instruction)
        objective_value = model.eval(self._variables["objective"], model_completion=True)
        return {
            "status": "sat",
            "selected_matches": [self.matches[index].identifier for index in selected_indices],
            "instructions": instructions,
            "placements": placement_values,
            "locations": location_values,
            "block_order": order_values,
            "cost": float(objective_value.as_long()) / 1000 if self.optimize not in {"size", "code_size"} else objective_value.as_long() / 1000,
            "objective": str(objective_value),
            "diagnostics": [],
        }


def solve_universal(
    program: Mapping[str, Any],
    matches: Sequence[Mapping[str, Any]] | None = None,
    *,
    patterns: Sequence[Mapping[str, Any]] | Mapping[str, Any] | None = None,
    locations: Sequence[str] | None = None,
    optimize: str = "execution",
    timeout_ms: int | None = None,
) -> dict[str, Any]:
    """Solve a Universal Instruction Selection instance with Z3."""
    if matches is None:
        if patterns is None:
            raise BackendInputError("either matches or patterns must be supplied")
        matches = identify_matches(program, patterns)
    selector = UniversalInstructionSelector(
        program,
        matches,
        locations=locations,
        optimize=optimize,
        timeout_ms=timeout_ms,
    )
    return selector.solve()


__all__ = ["UniversalInstructionSelector", "identify_matches", "solve_universal"]
