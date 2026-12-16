"""ILKERN backend kernel: dynamic bridge to bekern architecture kernels."""

from __future__ import annotations

import importlib
import pkgutil
from collections import defaultdict
from typing import Any, Mapping

import domainlet.bekern.arch as bekern_arch
from domainlet.bekern._kernelkit import BekernKernel
from domainlet.bekern.arch._arch_specs import arch_stem, get_arch_spec
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import IlkernInputError, make_kernel

from ._targets import resolve_target, target_catalog


_ROUTE_KEYS = {"arch", "target", "family", "kernel", "module", "operation", "payload"}


def _arch_modules() -> list[dict[str, Any]]:
    modules: list[dict[str, Any]] = []
    for info in sorted(pkgutil.iter_modules(bekern_arch.__path__), key=lambda item: item.name):
        if info.name.startswith("_"):
            continue
        module = importlib.import_module(f"domainlet.bekern.arch.{info.name}")
        kernel = getattr(module, "KERNEL", None)
        if kernel is None:
            continue
        family = arch_stem(info.name)
        try:
            spec = get_arch_spec(family)
        except KeyError:
            spec = {}
        modules.append({
            "module": info.name,
            "name": kernel.name,
            "family": family,
            "operations": list(kernel.operations),
            "input_types": list(kernel.input_types),
            "output_types": list(kernel.output_types),
            "description": kernel.description,
            "architecture": spec,
            "kernel": kernel,
        })
    return modules


def _public_descriptor(entry: Mapping[str, Any]) -> dict[str, Any]:
    spec = as_mapping(entry.get("architecture", {}))
    return {
        "module": entry["module"],
        "name": entry["name"],
        "family": entry["family"],
        "isa": spec.get("isa"),
        "word_bits": spec.get("word_bits"),
        "address_bits": spec.get("address_bits"),
        "endianness": spec.get("endianness"),
        "operations": list(entry.get("operations", [])),
        "input_types": list(entry.get("input_types", [])),
        "output_types": list(entry.get("output_types", [])),
        "description": entry.get("description", ""),
    }


def _selection(
    data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]
) -> tuple[list[dict[str, Any]], dict[str, Any] | None, dict[str, Any]]:
    request = as_mapping(data)
    selector = next((str(source[key]) for source in (request, payload, options)
                     for key in ("target", "arch", "family") if source.get(key)), "")
    catalog = target_catalog(options.get("targets"))
    modules = _arch_modules()
    if not selector:
        return modules, None, catalog
    # Preserve the original kernel/module selectors, including short prefixes.
    key = selector.lower().replace("-", "").replace("_", "")
    legacy = [entry for entry in modules if any(
        alias.lower().replace("_", "").startswith(key)
        for alias in (entry["family"], entry["module"]))]
    if legacy and "-" not in selector and not any(
            record["name"] == selector.lower() for record in catalog["targets"]):
        return legacy, None, catalog
    try:
        target = resolve_target(selector, catalog)
    except IlkernInputError:
        if legacy and "-" not in selector:
            return legacy, None, catalog
        raise
    try:
        architecture = get_arch_spec(target["arch"])
    except KeyError:
        architecture = None
    if architecture:
        # JSON definitions may use the same architecture aliases as selectors.
        family = next((e["family"] for e in modules if e["architecture"] == architecture), None)
        if family is not None:
            target["arch"] = family
    if "kernels" not in target:
        entries = [e for e in modules if e["family"] == target["arch"]]
    else:
        entries = []
        for module_name in target["kernels"]:
            known = next((e for e in modules if module_name in
                          (e["module"], e["name"], "domainlet." + e["name"])), None)
            if known is not None:
                entries.append(known)
                continue
            # Explicit custom modules are trusted executable plugins, just like
            # other Domainlet kernels; never import a name derived from a triple.
            try:
                module = importlib.import_module(module_name)
                kernel = getattr(module, "KERNEL", None)
                if not isinstance(kernel, BekernKernel):
                    raise TypeError("module must export a BekernKernel as KERNEL")
            except (ImportError, TypeError) as exc:
                raise IlkernInputError(f"invalid target kernel {module_name!r}: {exc}") from exc
            entries.append({"module": module_name, "name": kernel.name,
                            "family": target["arch"], "architecture": {},
                            "operations": list(kernel.operations), "input_types": list(kernel.input_types),
                            "output_types": list(kernel.output_types), "description": kernel.description,
                            "kernel": kernel})
    if not entries:
        raise IlkernInputError(f"target {selector!r} has no backend kernels")
    return entries, target, catalog


def _list_targets(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    selected, target, catalog = _selection(data, payload, _options)
    entries = [_public_descriptor(entry) for entry in selected]
    families: dict[str, list[str]] = defaultdict(list)
    for entry in entries:
        families[str(entry["family"])].append(str(entry["module"]))
    return {
        "targets": entries,
        "families": {family: sorted(modules) for family, modules in sorted(families.items())},
        "count": len(entries),
        "catalog": catalog,
        "target": target,
    }


def _describe_target(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    entries, target, _ = _selection(data, payload, _options)
    if not entries:
        raise IlkernInputError("describe_target requires a known bekern arch target")
    descriptors = [_public_descriptor(entry) for entry in entries]
    families = sorted({str(entry["family"]) for entry in entries})
    specs = {}
    for family in families:
        try:
            specs[family] = get_arch_spec(family)
        except KeyError:
            specs[family] = {}
    return {"targets": descriptors, "families": families, "architecture": specs,
            "target": target}


def _route_arch_operation(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    operation = str(request.get("operation") or payload.get("operation") or options.get("backend_operation") or "")
    module_name = str(request.get("kernel") or request.get("module") or payload.get("kernel") or payload.get("module") or "")
    entries, target, _ = _selection(request, payload, options)
    if module_name:
        module_key = module_name.rsplit(".", 1)[-1]
        entries = [entry for entry in entries if entry["module"] in (module_key, module_name)
                   or entry["name"] in (module_name, module_name.removeprefix("domainlet."))]
    if operation:
        entries = [entry for entry in entries if operation in entry["operations"]]
    if not entries:
        raise IlkernInputError("no bekern arch kernel matches the requested target and operation")
    entry = entries[0]
    selected_operation = operation or str(entry["operations"][0])
    nested_payload = request.get("payload")
    if isinstance(nested_payload, Mapping):
        backend_payload = dict(nested_payload)
    else:
        backend_payload = {key: value for key, value in request.items() if key not in _ROUTE_KEYS}
    backend_options = dict(target.get("options", {})) if target else {}
    if target:
        backend_options["target"] = target["triple"] or target["selector"]
        backend_options["target_descriptor"] = target
    backend_options["operation"] = selected_operation
    result = entry["kernel"].run(backend_payload, **backend_options)
    return {
        "target": _public_descriptor(entry),
        "backend_result": result["result"],
        "target_descriptor": target,
    }


def _plan_target_pipeline(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    entries, target, _ = _selection(data, payload, _options)
    if not entries:
        raise IlkernInputError("plan_target_pipeline requires a known bekern arch target")
    stage_order = ("abi", "compute", "simd", "encoding", "binformat", "btf")
    stages: list[dict[str, Any]] = []
    for stage in stage_order:
        for entry in entries:
            module = str(entry["module"])
            if module.endswith(f"_{stage}") or (stage == "simd" and any(suffix in module for suffix in ("_sve", "_sme", "_neon", "_rvv", "_vsx", "_avx", "_sse", "_lsx", "_lasx", "_msa", "_vis"))):
                stages.append({
                    "stage": stage,
                    "module": module,
                    "family": entry["family"],
                    "operations": list(entry["operations"]),
                })
    scheduled = {stage["module"] for stage in stages}
    if target and "kernels" in target:
        for entry in entries:
            if entry["module"] not in scheduled:
                stages.append({"stage": "backend", "module": entry["module"],
                               "family": entry["family"], "operations": list(entry["operations"])})
    return {
        "family": str(entries[0]["family"]),
        "pipeline": stages,
        "stage_count": len(stages),
        "target": target,
    }


KERNEL = make_kernel(
    "ilkern.backend.arch_bridge",
    category="backend",
    stage="target",
    operations=("list_targets", "describe_target", "route_arch_operation", "plan_target_pipeline"),
    input_types=("target_descriptor", "machine_ir", "arch_operation"),
    output_types=("target_descriptor", "backend_result", "target_pipeline"),
    description="Discover and route ILKERN target work through bekern.arch kernels.",
    metadata={
        "dependencies": ["domainlet.bekern.arch"],
        "contract": {
            "algorithm": "dynamic architecture bridge",
            "complexity": "O(k)",
            "deterministic": True,
            "operation_contracts": {
                name: {"name": name, "pure": True, "failure": "diagnostics"}
                for name in ("list_targets", "describe_target", "route_arch_operation", "plan_target_pipeline")
            },
            "invariants": [
                "bekern.arch advertisements are treated as the target capability source of truth",
                "unknown SLEIGH-style aliases do not abort concrete kernel discovery",
                "routed backend calls return the original bekern diagnostic envelope",
            ],
        },
    },
    executor=dispatched(
        {
            "list_targets": _list_targets,
            "describe_target": _describe_target,
            "route_arch_operation": _route_arch_operation,
            "plan_target_pipeline": _plan_target_pipeline,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
