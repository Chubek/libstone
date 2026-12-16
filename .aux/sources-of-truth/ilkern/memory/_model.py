"""Shared operation implementations for DomMEMTk memory kernels."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel

from ._dommemtk_ffi import (
    allocation_plan,
    edge_list,
    free_ranges,
    heap_size,
    object_records,
    probe_runtime,
    reachable_ids,
    root_ids,
)


def _allocator_probe(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    size = int(payload.get("size", as_mapping(data).get("size", 32)) or 32)
    probe = probe_runtime("allocator")
    probe["ffi"]["requested"] = size
    return probe


def _plan_allocations(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    objects = object_records(data, payload)
    alignment = int(payload.get("alignment", as_mapping(data).get("alignment", 8)) or 8)
    plan = allocation_plan(objects, alignment=alignment)
    return {
        "plan": plan,
        "total_bytes": sum(item["aligned_size"] for item in plan),
        "alignment": alignment,
        "runtime": probe_runtime("allocator"),
    }


def _simulate_allocations(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    planned = _plan_allocations(data, payload, options)
    capacity = heap_size(data, payload)
    used = planned["total_bytes"]
    return {**planned, "capacity": capacity, "fits": used <= capacity, "remaining": max(0, capacity - used)}


def _plan_bump_chunks(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    planned = _simulate_allocations(data, payload, options)
    chunk_size = int(payload.get("chunk_size", as_mapping(data).get("chunk_size", 1024)) or 1024)
    chunks = []
    for item in planned["plan"]:
        chunks.append({"object": item["id"], "chunk": item["offset"] // chunk_size, "offset": item["offset"], "end": item["end"]})
    return {**planned, "chunk_size": chunk_size, "chunks": chunks, "runtime": probe_runtime("allocator")}


def _allocate_bump(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    return _plan_bump_chunks(data, payload, options)


def _reset_bump(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"cursor": 0, "capacity": heap_size(data, payload), "runtime": probe_runtime("allocator")}


def _coalesce_free_ranges(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    ranges = free_ranges(data, payload)
    merged: list[dict[str, int]] = []
    for item in ranges:
        if merged and item["start"] <= merged[-1]["end"]:
            merged[-1]["end"] = max(merged[-1]["end"], item["end"])
            merged[-1]["size"] = merged[-1]["end"] - merged[-1]["start"]
        else:
            merged.append(dict(item))
    return {"free_ranges": merged, "free_bytes": sum(item["size"] for item in merged), "runtime": probe_runtime("freelist")}


def _build_free_lists(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    merged = _coalesce_free_ranges(data, payload, options)["free_ranges"]
    classes: dict[str, list[dict[str, int]]] = {"small": [], "medium": [], "large": []}
    for item in merged:
        bucket = "small" if item["size"] <= 64 else "medium" if item["size"] <= 512 else "large"
        classes[bucket].append(item)
    return {"classes": classes, "free_ranges": merged, "runtime": probe_runtime("freelist")}


def _allocate_first_fit(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    size = int(payload.get("size", as_mapping(data).get("request_size", 0)) or 0)
    lists = _build_free_lists(data, payload, options)
    candidates = [item for item in lists["free_ranges"] if item["size"] >= size]
    chosen = candidates[0] if candidates else None
    return {**lists, "request_size": size, "allocation": chosen, "satisfied": chosen is not None}


def _layout_blocks(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    block_size = int(payload.get("block_size", as_mapping(data).get("block_size", 32768)) or 32768)
    line_size = int(payload.get("line_size", as_mapping(data).get("line_size", 128)) or 128)
    plan = allocation_plan(object_records(data, payload), alignment=line_size)
    blocks = []
    for item in plan:
        blocks.append({"object": item["id"], "block": item["offset"] // block_size, "line": (item["offset"] % block_size) // line_size, "size": item["aligned_size"]})
    return {"block_size": block_size, "line_size": line_size, "placements": blocks, "runtime": probe_runtime("immix")}


def _classify_lines(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    layout = _layout_blocks(data, payload, options)
    live = {item["id"] for item in object_records(data, payload) if item["marked"]}
    lines = []
    for item in layout["placements"]:
        lines.append({**item, "state": "live" if item["object"] in live else "recyclable"})
    return {**layout, "lines": lines}


def _plan_recycle(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    classified = _classify_lines(data, payload, options)
    recyclable = [item for item in classified["lines"] if item["state"] == "recyclable"]
    return {**classified, "recyclable_lines": recyclable, "recyclable_count": len(recyclable)}


def _classify_large_objects(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    threshold = int(payload.get("large_threshold", as_mapping(data).get("large_threshold", 8192)) or 8192)
    objects = object_records(data, payload)
    large = [item for item in objects if item["size"] >= threshold or item["pinned"]]
    return {"threshold": threshold, "large_objects": large, "small_count": len(objects) - len(large), "runtime": probe_runtime("los")}


def _plan_los_allocations(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    classified = _classify_large_objects(data, payload, options)
    return {**classified, "plan": allocation_plan(classified["large_objects"], alignment=4096)}


def _sweep_large_objects(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    planned = _plan_los_allocations(data, payload, options)
    live = root_ids(data, payload) or [item["id"] for item in planned["large_objects"] if item["marked"] or item["pinned"]]
    dead = [item for item in planned["large_objects"] if item["id"] not in live and not item["pinned"]]
    return {**planned, "live": live, "reclaimable": dead, "reclaimable_bytes": sum(item["size"] for item in dead)}


def _build_mark_graph(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    objects = object_records(data, payload)
    return {"objects": objects, "edges": edge_list(objects), "roots": root_ids(data, payload), "runtime": probe_runtime("marksweep")}


def _trace_reachable(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    graph = _build_mark_graph(data, payload, options)
    live = sorted(reachable_ids(graph["objects"], graph["roots"]))
    return {**graph, "reachable": live, "live_count": len(live)}


def _plan_sweep(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    traced = _trace_reachable(data, payload, options)
    live = set(traced["reachable"])
    dead = [item for item in traced["objects"] if item["id"] not in live and not item["pinned"]]
    return {**traced, "dead": dead, "reclaimable_bytes": sum(item["size"] for item in dead)}


def _plan_copying_collection(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    traced = _trace_reachable(data, payload, options)
    live = [item for item in traced["objects"] if item["id"] in set(traced["reachable"]) and not item["pinned"]]
    return {**traced, "to_space": allocation_plan(live, alignment=8), "runtime": probe_runtime("semispace")}


def _evacuate_live_objects(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    copied = _plan_copying_collection(data, payload, options)
    forwarding = {item["id"]: item["offset"] for item in copied["to_space"]}
    return {**copied, "forwarding": forwarding}


def _flip_spaces(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    evacuated = _evacuate_live_objects(data, payload, options)
    return {**evacuated, "from_space": "old_to_space", "active_space": "to_space"}


def _classify_generations(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    promotion_age = int(payload.get("promotion_age", as_mapping(data).get("promotion_age", 2)) or 2)
    young = []
    old = []
    for item in object_records(data, payload):
        (old if item["age"] >= promotion_age or item["pinned"] else young).append(item)
    return {"promotion_age": promotion_age, "young": young, "old": old, "runtime": probe_runtime("generational")}


def _plan_minor_collection(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    classified = _classify_generations(data, payload, options)
    roots = set(root_ids(data, payload))
    remembered = [str(item) for item in as_list(payload.get("remembered_set", as_mapping(data).get("remembered_set", [])))]
    live_young = [item for item in classified["young"] if item["id"] in roots or item["marked"]]
    return {**classified, "remembered_set": remembered, "live_young": live_young}


def _promote_survivors(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    minor = _plan_minor_collection(data, payload, options)
    promoted = [{**item, "age": item["age"] + 1} for item in minor["live_young"] if item["age"] + 1 >= minor["promotion_age"]]
    return {**minor, "promoted": promoted}


def _record_mutations(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    mutations = [as_mapping(item) for item in as_list(payload.get("mutations", as_mapping(data).get("mutations", [])))]
    records = [{"source": str(item.get("source", item.get("object", ""))), "target": str(item.get("target", item.get("value", ""))), "field": str(item.get("field", ""))} for item in mutations]
    return {"mutations": records, "count": len(records), "runtime": probe_runtime("barrier")}


def _lower_write_barriers(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    recorded = _record_mutations(data, payload, options)
    return {**recorded, "barriers": [{**item, "op": "dommemtk.write_barrier"} for item in recorded["mutations"]]}


def _summarize_barrier_cost(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    lowered = _lower_write_barriers(data, payload, options)
    return {**lowered, "estimated_cycles": len(lowered["barriers"]) * 6}


def _build_card_table(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    card_size = int(payload.get("card_size", as_mapping(data).get("card_size", 512)) or 512)
    capacity = heap_size(data, payload)
    cards = [{"index": i, "start": i * card_size, "end": min(capacity, (i + 1) * card_size), "dirty": False} for i in range((capacity + card_size - 1) // card_size)]
    return {"card_size": card_size, "cards": cards, "runtime": probe_runtime("card_table")}


def _dirty_cards(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    table = _build_card_table(data, payload, options)
    dirty_offsets = [int(item) for item in as_list(payload.get("dirty_offsets", as_mapping(data).get("dirty_offsets", [])))]
    dirty = {offset // table["card_size"] for offset in dirty_offsets}
    cards = [{**card, "dirty": card["index"] in dirty} for card in table["cards"]]
    return {**table, "cards": cards, "dirty": [card for card in cards if card["dirty"]]}


def _scan_cards(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    table = _dirty_cards(data, payload, options)
    return {**table, "scan_ranges": [{"start": card["start"], "end": card["end"]} for card in table["dirty"]]}


def _snapshot_roots(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"snapshot": root_ids(data, payload), "runtime": probe_runtime("satb")}


def _enqueue_pre_write(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    values = [str(item) for item in as_list(payload.get("old_values", as_mapping(data).get("old_values", [])))]
    return {"buffer": values, "count": len(values), "runtime": probe_runtime("satb")}


def _drain_satb_buffer(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    queued = _enqueue_pre_write(data, payload, options)
    return {**queued, "drained": sorted(set(queued["buffer"])), "buffer": []}


def _build_work_packets(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    tasks = [as_mapping(item) for item in as_list(payload.get("tasks", as_mapping(data).get("tasks", [])))]
    if not tasks:
        tasks = [{"name": "mark"}, {"name": "sweep"}, {"name": "compact"}]
    packets = [{"id": f"packet{index}", "task": str(task.get("name", task.get("task", f"task{index}"))), "cost": int(task.get("cost", 1) or 1)} for index, task in enumerate(tasks)]
    return {"packets": packets, "runtime": probe_runtime("scheduler")}


def _schedule_gc_tasks(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    packets = _build_work_packets(data, payload, options)["packets"]
    workers = max(1, int(payload.get("workers", as_mapping(data).get("workers", 1)) or 1))
    schedule = [{**packet, "worker": index % workers} for index, packet in enumerate(sorted(packets, key=lambda item: (-item["cost"], item["id"])))]
    return {"workers": workers, "schedule": schedule, "runtime": probe_runtime("scheduler")}


def _summarize_pipeline(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    scheduled = _schedule_gc_tasks(data, payload, options)
    total = sum(item["cost"] for item in scheduled["schedule"])
    return {**scheduled, "total_cost": total, "packet_count": len(scheduled["schedule"])}


KERNEL_SPECS: dict[str, dict[str, Any]] = {
    "allocator_ffi": {
        "operations": ("probe_ffi", "plan_allocations", "simulate_allocations"),
        "handlers": {"probe_ffi": _allocator_probe, "plan_allocations": _plan_allocations, "simulate_allocations": _simulate_allocations},
        "header": "allocator",
        "description": "Bridge IL allocation requests to DomMEMTk allocator concepts through Python ctypes.",
    },
    "bump_allocator": {
        "operations": ("plan_bump_chunks", "allocate_bump", "reset_bump"),
        "handlers": {"plan_bump_chunks": _plan_bump_chunks, "allocate_bump": _allocate_bump, "reset_bump": _reset_bump},
        "header": "allocator",
        "description": "Plan DomMEMTk-style bump-pointer allocation chunks.",
    },
    "freelist_allocator": {
        "operations": ("build_free_lists", "allocate_first_fit", "coalesce_free_ranges"),
        "handlers": {"build_free_lists": _build_free_lists, "allocate_first_fit": _allocate_first_fit, "coalesce_free_ranges": _coalesce_free_ranges},
        "header": "freelist",
        "description": "Model free-list bins, coalescing, and first-fit allocation.",
    },
    "immix_space": {
        "operations": ("layout_blocks", "classify_lines", "plan_recycle"),
        "handlers": {"layout_blocks": _layout_blocks, "classify_lines": _classify_lines, "plan_recycle": _plan_recycle},
        "header": "immix",
        "description": "Map allocations into Immix blocks and recyclable lines.",
    },
    "large_object_space": {
        "operations": ("classify_large_objects", "plan_los_allocations", "sweep_large_objects"),
        "handlers": {"classify_large_objects": _classify_large_objects, "plan_los_allocations": _plan_los_allocations, "sweep_large_objects": _sweep_large_objects},
        "header": "los",
        "description": "Plan DomMEMTk large-object-space allocation and sweeping.",
    },
    "mark_sweep_plan": {
        "operations": ("build_mark_graph", "trace_reachable", "plan_sweep"),
        "handlers": {"build_mark_graph": _build_mark_graph, "trace_reachable": _trace_reachable, "plan_sweep": _plan_sweep},
        "header": "marksweep",
        "description": "Build mark graphs and sweep plans for tracing collectors.",
    },
    "semispace_plan": {
        "operations": ("plan_copying_collection", "evacuate_live_objects", "flip_spaces"),
        "handlers": {"plan_copying_collection": _plan_copying_collection, "evacuate_live_objects": _evacuate_live_objects, "flip_spaces": _flip_spaces},
        "header": "semispace",
        "description": "Plan semispace copying, forwarding, and space flipping.",
    },
    "generational_plan": {
        "operations": ("classify_generations", "plan_minor_collection", "promote_survivors"),
        "handlers": {"classify_generations": _classify_generations, "plan_minor_collection": _plan_minor_collection, "promote_survivors": _promote_survivors},
        "header": "generational",
        "description": "Classify young/old generations and plan minor collections.",
    },
    "write_barrier": {
        "operations": ("lower_write_barriers", "record_mutations", "summarize_barrier_cost"),
        "handlers": {"lower_write_barriers": _lower_write_barriers, "record_mutations": _record_mutations, "summarize_barrier_cost": _summarize_barrier_cost},
        "header": "barrier",
        "description": "Lower heap mutations into DomMEMTk write-barrier records.",
    },
    "card_table": {
        "operations": ("build_card_table", "dirty_cards", "scan_cards"),
        "handlers": {"build_card_table": _build_card_table, "dirty_cards": _dirty_cards, "scan_cards": _scan_cards},
        "header": "card_table",
        "description": "Track dirty heap regions with a DomMEMTk-style card table.",
    },
    "satb_barrier": {
        "operations": ("snapshot_roots", "enqueue_pre_write", "drain_satb_buffer"),
        "handlers": {"snapshot_roots": _snapshot_roots, "enqueue_pre_write": _enqueue_pre_write, "drain_satb_buffer": _drain_satb_buffer},
        "header": "satb",
        "description": "Model snapshot-at-the-beginning root and pre-write buffers.",
    },
    "gc_scheduler": {
        "operations": ("build_work_packets", "schedule_gc_tasks", "summarize_pipeline"),
        "handlers": {"build_work_packets": _build_work_packets, "schedule_gc_tasks": _schedule_gc_tasks, "summarize_pipeline": _summarize_pipeline},
        "header": "scheduler",
        "description": "Schedule GC work packets and task pipelines.",
    },
}


def make_memory_kernel(stem: str):
    spec = KERNEL_SPECS[stem]
    return make_kernel(
        f"ilkern.memory.{stem}",
        category="memory",
        stage="runtime-ffi",
        operations=spec["operations"],
        input_types=("il_module", "heap_model", "allocation_requests"),
        output_types=("memory_plan", "gc_plan", "ffi_probe"),
        description=spec["description"],
        metadata={
            "dependencies": ["domlibs.dommemtk", "ctypes"],
            "dommemtk_component": spec["header"],
            "ffi": "ctypes",
        },
        executor=dispatched(spec["handlers"]),
    )
