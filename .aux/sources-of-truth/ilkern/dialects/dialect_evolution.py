"""ILKERN dialect kernel: dialect versioning, upgrades, and deprecation."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module, walk_instructions
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.interop.version_handshake import KERNEL as LANGSYS_VERSIONS


def _dialect_of(data: Any) -> dict[str, Any]:
    request = as_mapping(data)
    dialect = request.get("dialect")
    if isinstance(dialect, Mapping):
        return as_mapping(dialect)
    return request


def _migration_of(payload: Mapping[str, Any]) -> dict[str, Any]:
    migration = payload.get("migration")
    if isinstance(migration, Mapping):
        return as_mapping(migration)
    return as_mapping(payload)


def _version_dialect(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = _dialect_of(data)
    version = str(payload.get("version", dialect.get("version", "1.0.0")))
    changelog = [
        as_mapping(item) for item in as_list(payload.get("changelog", []))
    ]
    stamped = {
        **dialect,
        "name": str(dialect.get("name", "custom")),
        "version": version,
        "changelog": [
            {"kind": str(item.get("kind", "change")), "detail": str(item.get("detail", ""))}
            for item in changelog
        ],
    }
    handshake = LANGSYS_VERSIONS.run(
        {"data": {"version": version}}, operation="advertise_features"
    )["result"]
    return {"dialect": stamped, "langsys": handshake}


def _upgrade_module(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    migration = _migration_of(payload)
    renames = as_mapping(migration.get("renames", {}))
    removed = {str(item) for item in as_list(migration.get("removed", []))}
    target_version = str(migration.get("target_version", migration.get("version", "2.0.0")))
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    diagnostics: list[dict[str, Any]] = []
    renamed = 0
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in as_list(block.get("instructions", [])):
                updated = as_mapping(instruction)
                op = str(updated.get("op", updated.get("opcode", "nop")))
                if op in removed:
                    diagnostics.append(
                        {
                            "severity": "error",
                            "code": "removed-op",
                            "message": f"operation {op!r} was removed in dialect {target_version}",
                        }
                    )
                elif op in renames:
                    updated["op"] = str(renames[op])
                    renamed += 1
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    upgraded = {**module, "functions": functions, "dialect_version": target_version}
    compatibility = LANGSYS_VERSIONS.run(
        {
            "data": {
                "requested": target_version,
                "provided": str(as_mapping(data).get("dialect_version", "1.0.0")),
            }
        },
        operation="check_compatibility",
    )["result"]
    return {
        "module": upgraded,
        "renamed": renamed,
        "diagnostics": diagnostics,
        "langsys": compatibility,
    }


def _deprecate_operations(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = _dialect_of(data)
    deprecated = {str(item) for item in as_list(payload.get("deprecated", []))}
    operations = as_mapping(dialect.get("operations", {}))
    updated_operations: dict[str, Any] = {}
    for name, spec in operations.items():
        spec = as_mapping(spec)
        if str(name) in deprecated:
            updated_operations[str(name)] = {**spec, "deprecated": True}
        else:
            updated_operations[str(name)] = spec
    stamped = {**dialect, "operations": updated_operations}
    used_deprecated = sorted(
        {
            str(instruction.get("op", instruction.get("opcode", "nop")))
            for instruction in walk_instructions(data)
        }
        & deprecated
    )
    return {
        "dialect": stamped,
        "deprecated": sorted(deprecated),
        "used_deprecated": used_deprecated,
    }


def _migrate_dialect(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    upgrade = _upgrade_module(data, payload, _options)
    migration = _migration_of(payload)
    type_renames = as_mapping(migration.get("type_renames", {}))
    module = as_mapping(upgrade["module"])
    if type_renames:
        functions: list[dict[str, Any]] = []
        mapped = 0
        for raw_function in as_list(module.get("functions", [])):
            function = as_mapping(raw_function)
            blocks: list[dict[str, Any]] = []
            for raw_block in as_list(function.get("blocks", [])):
                block = as_mapping(raw_block)
                instructions: list[dict[str, Any]] = []
                for instruction in as_list(block.get("instructions", [])):
                    updated = as_mapping(instruction)
                    for key in ("type", "result_type"):
                        if key in updated and str(updated[key]) in type_renames:
                            updated[key] = str(type_renames[str(updated[key])])
                            mapped += 1
                    instructions.append(updated)
                blocks.append({**block, "instructions": instructions})
            functions.append({**function, "blocks": blocks})
        module = {**module, "functions": functions}
        upgrade["mapped_types"] = mapped
    handshake = LANGSYS_VERSIONS.run(
        {"data": {"version": str(migration.get("target_version", "2.0.0"))}},
        operation="negotiate_version",
    )["result"]
    upgrade["module"] = module
    upgrade["langsys"] = handshake
    return upgrade


KERNEL = make_kernel(
    "ilkern.dialects.dialect_evolution",
    category="dialects",
    stage="development",
    operations=("version_dialect", "upgrade_module", "deprecate_operations", "migrate_dialect"),
    input_types=("dialect_spec", "il_module", "migration_spec"),
    output_types=("il_module", "dialect_spec", "migration_report"),
    description="Version dialects, upgrade modules across versions, and migrate deprecated operations.",
    metadata={
        "dependencies": [
            "domainlet.langsys.interop.version_handshake",
            "domainlet.ilkern.core.il_dialect",
        ]
    },
    executor=dispatched(
        {
            "version_dialect": _version_dialect,
            "upgrade_module": _upgrade_module,
            "deprecate_operations": _deprecate_operations,
            "migrate_dialect": _migrate_dialect,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
