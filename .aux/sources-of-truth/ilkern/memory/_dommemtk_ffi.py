"""ctypes-backed adapter for DomMEMTk-inspired ILKERN memory kernels."""

from __future__ import annotations

import ctypes
import os
from collections.abc import Mapping
from pathlib import Path
from typing import Any

from domainlet.ilkern._common import as_list, as_mapping, block_instructions, module_functions


DOMMEMTK_HEADERS = {
    "allocator": "include/dommemtk/space/bump_pointer.hpp",
    "freelist": "include/dommemtk/space/free_list.hpp",
    "immix": "include/dommemtk/space/immix_space.hpp",
    "los": "include/dommemtk/space/los_space.hpp",
    "marksweep": "include/dommemtk/plan/marksweep.hpp",
    "semispace": "include/dommemtk/plan/semispace.hpp",
    "generational": "include/dommemtk/plan/generational.hpp",
    "barrier": "include/dommemtk/barrier/barrier.hpp",
    "card_table": "include/dommemtk/barrier/card_table.hpp",
    "satb": "include/dommemtk/barrier/satb.hpp",
    "scheduler": "include/dommemtk/scheduler/task_pipeline.hpp",
}


def dommemtk_root() -> Path:
    root = os.environ.get("DWHOME")
    if root:
        return Path(root) / "domlibs" / "dommemtk"
    return Path(__file__).resolve().parents[3] / "domlibs" / "dommemtk"


class CAllocator:
    """Tiny ctypes allocator facade used for FFI smoke checks and alignment."""

    def __init__(self) -> None:
        self.libc = ctypes.CDLL(None)
        self.libc.malloc.argtypes = [ctypes.c_size_t]
        self.libc.malloc.restype = ctypes.c_void_p
        self.libc.free.argtypes = [ctypes.c_void_p]
        self.libc.free.restype = None
        self.libc.memset.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_size_t]
        self.libc.memset.restype = ctypes.c_void_p

    def smoke(self, size: int = 32) -> dict[str, Any]:
        actual = max(1, int(size))
        ptr = self.libc.malloc(actual)
        if not ptr:
            return {"available": False, "allocated": 0, "pointer": 0}
        try:
            self.libc.memset(ptr, 0xA5, actual)
            return {"available": True, "allocated": actual, "pointer": int(ptr)}
        finally:
            self.libc.free(ptr)


def probe_runtime(component: str = "allocator") -> dict[str, Any]:
    root = dommemtk_root()
    header = DOMMEMTK_HEADERS.get(component, DOMMEMTK_HEADERS["allocator"])
    smoke = CAllocator().smoke()
    return {
        "dommemtk_root": str(root),
        "component": component,
        "header": header,
        "header_present": (root / header).exists(),
        "ffi": {"backend": "ctypes", **smoke, "pointer": "released"},
    }


def align_up(value: int, alignment: int = 8) -> int:
    size = max(0, int(value))
    align = max(1, int(alignment))
    return ((size + align - 1) // align) * align


def object_records(data: Any, payload: Mapping[str, Any] | None = None) -> list[dict[str, Any]]:
    source: Any = data
    payload = payload or {}
    if isinstance(data, Mapping):
        source = data.get("objects", data.get("allocations", data.get("requests", data)))
    if "objects" in payload:
        source = payload["objects"]
    if "allocations" in payload:
        source = payload["allocations"]
    records: list[dict[str, Any]] = []
    for index, raw in enumerate(as_list(source)):
        item = as_mapping(raw)
        size = int(item.get("size", item.get("bytes", item.get("payload_size", 8))) or 0)
        records.append(
            {
                "id": str(item.get("id", item.get("name", f"obj{index}"))),
                "size": max(0, size),
                "type": str(item.get("type", item.get("kind", "object"))),
                "age": int(item.get("age", 0) or 0),
                "marked": bool(item.get("marked", item.get("live", False))),
                "refs": [str(ref) for ref in as_list(item.get("refs", item.get("references", [])))],
                "pinned": bool(item.get("pinned", False)),
            }
        )
    if records:
        return records
    for function in module_functions(data):
        for block in as_list(function.get("blocks", [])):
            for instruction in block_instructions(as_mapping(block)):
                op = str(instruction.get("op", instruction.get("opcode", "")))
                if op in {"alloc", "new", "malloc", "box"}:
                    records.append(
                        {
                            "id": str(instruction.get("result", f"obj{len(records)}")),
                            "size": int(instruction.get("size", instruction.get("bytes", 8)) or 8),
                            "type": str(instruction.get("type", "object")),
                            "age": int(instruction.get("age", 0) or 0),
                            "marked": bool(instruction.get("live", False)),
                            "refs": [str(ref) for ref in as_list(instruction.get("refs", []))],
                            "pinned": bool(instruction.get("pinned", False)),
                        }
                    )
    return records


def heap_size(data: Any, payload: Mapping[str, Any], default: int = 4096) -> int:
    for source in (payload, as_mapping(data)):
        for key in ("heap_size", "capacity", "bytes"):
            if key in source:
                return max(1, int(source[key] or default))
    return default


def root_ids(data: Any, payload: Mapping[str, Any]) -> list[str]:
    roots = payload.get("roots", as_mapping(data).get("roots", []))
    return [str(item) for item in as_list(roots)]


def edge_list(objects: list[dict[str, Any]]) -> list[dict[str, str]]:
    return [
        {"from": item["id"], "to": ref}
        for item in objects
        for ref in item.get("refs", [])
    ]


def reachable_ids(objects: list[dict[str, Any]], roots: list[str]) -> set[str]:
    graph = {item["id"]: set(item.get("refs", [])) for item in objects}
    work = list(roots or [item["id"] for item in objects if item.get("marked")])
    seen: set[str] = set()
    while work:
        current = work.pop()
        if current in seen:
            continue
        seen.add(current)
        work.extend(sorted(graph.get(current, set()) - seen))
    return seen


def allocation_plan(objects: list[dict[str, Any]], *, alignment: int = 8, start: int = 0) -> list[dict[str, Any]]:
    cursor = align_up(start, alignment)
    rows: list[dict[str, Any]] = []
    for item in objects:
        size = align_up(item["size"], alignment)
        rows.append({**item, "offset": cursor, "aligned_size": size, "end": cursor + size})
        cursor += size
    return rows


def free_ranges(data: Any, payload: Mapping[str, Any]) -> list[dict[str, int]]:
    ranges = payload.get("free_ranges", as_mapping(data).get("free_ranges", []))
    result: list[dict[str, int]] = []
    for raw in as_list(ranges):
        item = as_mapping(raw)
        start = int(item.get("start", item.get("offset", 0)) or 0)
        size = int(item.get("size", item.get("bytes", 0)) or 0)
        if size > 0:
            result.append({"start": start, "size": size, "end": start + size})
    return sorted(result, key=lambda item: item["start"])
