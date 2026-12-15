"""
vtable.py
=========
Virtual dispatch table construction and emission kernel.

``generator/vtable.py``

Concerns
--------
  * Ingests a class / trait hierarchy (as a DAG of ClassInfo nodes) and
    assigns stable, inheritance-consistent slot indices to every virtual
    method.
  * Builds per-type VTableLayout records: (slot → concrete method ref) maps
    that downstream code-gen can serialise directly to read-only data sections.
  * Builds ITableLayout records for trait / interface dispatch — fat-pointer
    pairs (data pointer, itable pointer) matching Rust-trait-object or
    Go-interface semantics.
  * Synthesises thunk IR for base-pointer adjustment (multiple inheritance)
    and covariant return-type wrapping.
  * Lowers ``CallVirtual`` IR nodes to ``LoadVTablePtr`` + ``LoadSlot`` +
    ``IndirectCall`` sequences compatible with the 3-address IR in
    analyzer/cfg.py.

Integration
-----------
  Feeds from:
    analyzer/type_inference.py  — resolved type environments and signatures
    analyzer/cfg.py             — 3-address IR structure (duck-typed; the
                                  kernel falls back to plain dicts when the
                                  full cfg module is absent)
  Feeds into:
    generator/codegen.py        — consumes VTableLayout / ITableLayout
    transformer/devirt.py       — queries IsMonomorphic on call sites
"""

from __future__ import annotations

import sys
from collections import defaultdict, deque
from dataclasses import dataclass, field
from enum import Enum, auto
from typing import (
    Any, Dict, FrozenSet, Iterator, List,
    Optional, Set, Sequence, Tuple,
)

__all__ = [
    # Hierarchy model
    "MethodSignature",
    "ClassInfo",
    "HierarchyGraph",
    # Slot and layout
    "SlotAllocator",
    "VTableLayout",
    "ITableLayout",
    "VTableBuilder",
    # Thunks
    "ThunkKind",
    "ThunkRecord",
    "ThunkSynthesizer",
    # IR lowering
    "LoadVTablePtr",
    "LoadSlot",
    "IndirectCall",
    "VirtualCallLowering",
    # Diagnostics
    "VTableDiagnostic",
    "VTableReport",
]


# ──────────────────────────────────────────────────────────────────────────────
# Hierarchy model
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class MethodSignature:
    """
    A fully-qualified virtual method declaration.

    ``declaring_class`` is the class / interface that first introduced the
    slot.  Overriding methods carry the same ``slot_name`` but a different
    ``owner``.
    """
    name: str
    param_types: Tuple[str, ...]          # positional type names, excl. self
    return_type: str
    is_abstract: bool = False
    is_final: bool = False

    @property
    def slot_name(self) -> str:
        """Canonical key used for slot identity (name + arity)."""
        return f"{self.name}/{len(self.param_types)}"

    def __str__(self) -> str:
        params = ", ".join(self.param_types)
        tag = " [abstract]" if self.is_abstract else (
            " [final]" if self.is_final else "")
        return f"{self.name}({params}) -> {self.return_type}{tag}"


@dataclass
class ClassInfo:
    """
    A single node in the type hierarchy.

    ``bases`` is ordered: first entry is the *primary* base (for single-
    inheritance vtable prefix reuse); subsequent entries are secondary bases
    (multiple-inheritance sub-objects that require adjustment thunks).
    ``is_interface`` implies all methods are abstract virtual; the builder
    validates this.
    """
    name: str
    bases: List[str] = field(default_factory=list)
    methods: List[MethodSignature] = field(default_factory=list)
    is_abstract: bool = False
    is_interface: bool = False

    # Optional: byte offset of each base sub-object within this class.
    # If absent the builder assumes single-inheritance (offset 0 for all).
    base_offsets: Dict[str, int] = field(default_factory=dict)

    def method_map(self) -> Dict[str, MethodSignature]:
        return {m.slot_name: m for m in self.methods}


class HierarchyGraph:
    """
    Directed acyclic graph of ClassInfo nodes.

    Nodes are added in any order; the graph resolves inheritance on demand
    using a cached topological sort.
    """

    def __init__(self) -> None:
        self._nodes: Dict[str, ClassInfo] = {}
        self._topo: Optional[List[str]] = None

    # ── mutation ──────────────────────────────────────────────────────────

    def add_class(self, info: ClassInfo) -> None:
        self._nodes[info.name] = info
        self._topo = None

    def __contains__(self, name: str) -> bool:
        return name in self._nodes

    def __getitem__(self, name: str) -> ClassInfo:
        return self._nodes[name]

    # ── queries ──────────────────────────────────────────────────────────

    def ancestors(self, name: str) -> List[str]:
        """Return ancestors in BFS order (breadth-first, primary bases first)."""
        visited: Set[str] = set()
        result: List[str] = []
        queue: deque[str] = deque([name])
        while queue:
            cur = queue.popleft()
            if cur in visited:
                continue
            visited.add(cur)
            if cur != name:
                result.append(cur)
            info = self._nodes.get(cur)
            if info:
                for base in info.bases:
                    queue.append(base)
        return result

    def topo_order(self) -> List[str]:
        """
        Return all class names in a topological order where every base
        precedes its derived classes.  Raises ``ValueError`` on cycles.
        """
        if self._topo is not None:
            return self._topo

        in_degree: Dict[str, int] = {n: 0 for n in self._nodes}
        children: Dict[str, List[str]] = {n: [] for n in self._nodes}

        for name, info in self._nodes.items():
            for base in info.bases:
                if base in in_degree:
                    in_degree[name] += 1
                    children[base].append(name)

        queue: deque[str] = deque(n for n, d in in_degree.items() if d == 0)
        result: List[str] = []
        while queue:
            cur = queue.popleft()
            result.append(cur)
            for child in children[cur]:
                in_degree[child] -= 1
                if in_degree[child] == 0:
                    queue.append(child)

        if len(result) != len(self._nodes):
            cycle_nodes = [n for n in self._nodes if n not in result]
            raise ValueError(
                f"Inheritance cycle detected among: {cycle_nodes}")

        self._topo = result
        return result

    def is_subtype(self, derived: str, base: str) -> bool:
        return base == derived or base in self.ancestors(derived)

    def concrete_classes(self) -> Iterator[str]:
        for name, info in self._nodes.items():
            if not info.is_abstract and not info.is_interface:
                yield name

    def interface_classes(self) -> Iterator[str]:
        for name, info in self._nodes.items():
            if info.is_interface:
                yield name


# ──────────────────────────────────────────────────────────────────────────────
# Slot allocation
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class SlotAllocator:
    """
    Assigns monotonically increasing integer offsets to virtual method slots.

    Rules
    -----
    1.  A method first declared in class *C* receives the next available index
        in *C*'s primary base chain.
    2.  An override in a derived class reuses its base's slot index — the
        derived vtable writes a new function pointer at the same position.
    3.  Final methods are assigned a slot but are flagged so the lowering pass
        can devirtualise call sites.
    4.  Interface methods are allocated in a *separate* namespace per
        interface (used for itable construction, not the primary vtable).
    """

    # Slot table: slot_name → global integer index (primary vtable slots)
    _primary_slots: Dict[str, int] = field(default_factory=dict)
    # Per-interface slot tables for itable construction
    _iface_slots: Dict[str, Dict[str, int]] = field(default_factory=dict)
    _next_primary: int = 0

    def allocate_primary(self, slot_name: str) -> int:
        """Return the existing index or allocate a new one."""
        if slot_name not in self._primary_slots:
            self._primary_slots[slot_name] = self._next_primary
            self._next_primary += 1
        return self._primary_slots[slot_name]

    def allocate_iface(self, iface_name: str, slot_name: str) -> int:
        ns = self._iface_slots.setdefault(iface_name, {})
        if slot_name not in ns:
            ns[slot_name] = len(ns)
        return ns[slot_name]

    def primary_slot(self, slot_name: str) -> Optional[int]:
        return self._primary_slots.get(slot_name)

    def iface_slot(self, iface_name: str, slot_name: str) -> Optional[int]:
        return self._iface_slots.get(iface_name, {}).get(slot_name)

    def primary_table_size(self) -> int:
        return self._next_primary

    def iface_table_size(self, iface_name: str) -> int:
        return len(self._iface_slots.get(iface_name, {}))

    def dump_primary(self) -> Dict[str, int]:
        return dict(self._primary_slots)


# ──────────────────────────────────────────────────────────────────────────────
# VTable and ITable layouts
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class VTableLayout:
    """
    Read-only dispatch table layout for a single concrete class.

    ``slots`` maps integer index -> mangled target symbol or thunk name.
    ``rtti_symbol`` is an optional link to runtime type metadata placed at
    offset -1 (or prefix header) in memory.
    """
    class_name: str
    slots: Dict[int, str] = field(default_factory=dict)
    slot_signatures: Dict[int, MethodSignature] = field(default_factory=dict)
    rtti_symbol: Optional[str] = None
    parent_vtable: Optional[str] = None

    def size(self) -> int:
        return len(self.slots)

    def get_symbol(self, slot_idx: int) -> Optional[str]:
        return self.slots.get(slot_idx)

    def emit_data_array(self) -> List[Tuple[int, str, str]]:
        """
        Emits sorted (index, slot_name, target_symbol) tuples ready for
        code generation emission into an assembly/C data section.
        """
        sorted_indices = sorted(self.slots.keys())
        out = []
        for idx in sorted_indices:
            sig = self.slot_signatures.get(idx)
            name = sig.slot_name if sig else f"slot_{idx}"
            out.append((idx, name, self.slots[idx]))
        return out


@dataclass
class ITableLayout:
    """
    Interface Dispatch Table layout for a specific (Class, Interface) pair.

    Used for fat-pointer/witness-table resolution (e.g. `[data_ptr, itable_ptr]`).
    Maps interface-local slot indices to concrete method symbols or adjustment thunks.
    """
    class_name: str
    interface_name: str
    slots: Dict[int, str] = field(default_factory=dict)
    slot_signatures: Dict[int, MethodSignature] = field(default_factory=dict)

    def size(self) -> int:
        return len(self.slots)

    def get_symbol(self, iface_slot_idx: int) -> Optional[str]:
        return self.slots.get(iface_slot_idx)


# ──────────────────────────────────────────────────────────────────────────────
# Thunk synthesis
# ──────────────────────────────────────────────────────────────────────────────


class ThunkKind(Enum):
    THIS_ADJUST = auto()       # Adjust `self` pointer offset (multiple inheritance)
    COVARIANT_RETURN = auto()  # Pointer adjust / cast return value
    INTERFACE_BRIDGE = auto()  # Unpack fat pointer / bridge calling convention


@dataclass(frozen=True)
class ThunkRecord:
    """Metadata describing a synthesized trampoline thunk."""
    thunk_name: str
    target_symbol: str
    kind: ThunkKind
    this_offset: int = 0
    return_offset: int = 0

    def generate_ir(self) -> List[Any]:
        """
        Synthesizes a minimal 3-address IR sequence for the thunk trampoline:
        e.g., this = this + offset; tail_call target(this, args...)
        """
        instructions = []
        if self.kind == ThunkKind.THIS_ADJUST and self.this_offset != 0:
            instructions.append({
                "op": "add_ptr_imm",
                "dest": "r_this",
                "src": "r_this",
                "offset": self.this_offset
            })
        instructions.append({
            "op": "tail_call",
            "target": self.target_symbol
        })
        return instructions


class ThunkSynthesizer:
    """Manages creation and deduplication of trampoline thunks."""

    def __init__(self) -> None:
        self._thunks: Dict[str, ThunkRecord] = {}

    def get_or_create_this_thunk(
        self, class_name: str, method_name: str, target_symbol: str, offset: int
    ) -> str:
        if offset == 0:
            return target_symbol

        thunk_name = f"__thunk_adj_{offset}_{class_name}_{method_name}"
        if thunk_name not in self._thunks:
            self._thunks[thunk_name] = ThunkRecord(
                thunk_name=thunk_name,
                target_symbol=target_symbol,
                kind=ThunkKind.THIS_ADJUST,
                this_offset=offset
            )
        return thunk_name

    def all_thunks(self) -> List[ThunkRecord]:
        return list(self._thunks.values())


# ──────────────────────────────────────────────────────────────────────────────
# Diagnostic model
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class VTableDiagnostic:
    code: str
    message: str
    class_name: str
    severity: str = "ERROR"

    def __str__(self) -> str:
        return f"[{self.code}] {self.severity} in {self.class_name}: {self.message}"


@dataclass
class VTableReport:
    vtables: Dict[str, VTableLayout] = field(default_factory=dict)
    itables: Dict[Tuple[str, str], ITableLayout] = field(default_factory=dict)
    thunks: List[ThunkRecord] = field(default_factory=list)
    diagnostics: List[VTableDiagnostic] = field(default_factory=list)

    def ok(self) -> bool:
        return not any(d.severity == "ERROR" for d in self.diagnostics)

    def format_diagnostics(self) -> str:
        return "\n".join(str(d) for d in self.diagnostics)


# ──────────────────────────────────────────────────────────────────────────────
# VTable builder engine
# ──────────────────────────────────────────────────────────────────────────────


class VTableBuilder:
    """
    Constructs VTables and ITables across a given class hierarchy graph.

    Algorithms:
      1. Traverse graph in topological order (base classes first).
      2. Primary base methods preserve parent's exact slot allocations.
      3. New virtual methods get fresh slots allocated monotonically.
      4. Overridden virtual methods overwrite parent slots.
      5. Secondary base methods receive adjusted trampoline thunks.
      6. Build interface lookup tables (ITables) for every interface implementation.
    """

    def __init__(self, hierarchy: HierarchyGraph) -> None:
        self.hierarchy = hierarchy
        self.allocator = SlotAllocator()
        self.thunk_synth = ThunkSynthesizer()

    def build(self) -> VTableReport:
        report = VTableReport()
        topo = self.hierarchy.topo_order()

        # Phase 1: Allocate slots across the hierarchy
        for name in topo:
            info = self.hierarchy[name]
            if info.is_interface:
                for m in info.methods:
                    self.allocator.allocate_iface(name, m.slot_name)
            else:
                for m in info.methods:
                    # Allocate slot in primary namespace
                    self.allocator.allocate_primary(m.slot_name)

        # Phase 2: Build primary VTables for concrete and abstract classes
        for name in topo:
            info = self.hierarchy[name]
            if info.is_interface:
                continue

            vtable = self._build_class_vtable(info, report)
            report.vtables[name] = vtable

        # Phase 3: Build ITables for interface conformance
        for name in self.hierarchy.concrete_classes():
            info = self.hierarchy[name]
            ancestors = self.hierarchy.ancestors(name)
            all_types = [name] + ancestors

            # Find all interfaces implemented directly or indirectly
            for t_name in all_types:
                t_info = self.hierarchy[t_name]
                for base_name in t_info.bases:
                    base_info = self.hierarchy.get_node_or_none(base_name) if hasattr(self.hierarchy, "get_node_or_none") else (
                        self.hierarchy[base_name] if base_name in self.hierarchy else None)
                    if base_info and base_info.is_interface:
                        itable = self._build_itable(info, base_info, report)
                        report.itables[(name, base_info.name)] = itable

        report.thunks = self.thunk_synth.all_thunks()
        return report

    def _build_class_vtable(self, info: ClassInfo, report: VTableReport) -> VTableLayout:
        parent_vtable_name: Optional[str] = None
        slots: Dict[int, str] = {}
        slot_sigs: Dict[int, MethodSignature] = {}

        # 1. Inherit slots from primary base (first base)
        if info.bases:
            primary_base = info.bases[0]
            if primary_base in self.hierarchy:
                parent_info = self.hierarchy[primary_base]
                if not parent_info.is_interface:
                    parent_vtable_name = f"vtable_{primary_base}"
                    # Collect resolved inherited methods
                    inherited_methods = self._collect_inherited_methods(
                        primary_base)
                    for slot_name, (decl_sig, impl_symbol) in inherited_methods.items():
                        slot_idx = self.allocator.primary_slot(slot_name)
                        if slot_idx is not None:
                            slots[slot_idx] = impl_symbol
                            slot_sigs[slot_idx] = decl_sig

        # 2. Apply this class's methods / overrides
        for m in info.methods:
            slot_idx = self.allocator.primary_slot(m.slot_name)
            if slot_idx is None:
                slot_idx = self.allocator.allocate_primary(m.slot_name)

            symbol = f"{info.name}__{m.name}"
            if m.is_abstract:
                symbol = "__pure_virtual_trap"

            slots[slot_idx] = symbol
            slot_sigs[slot_idx] = m

        # 3. Check for secondary base adjustments (multiple inheritance)
        if len(info.bases) > 1:
            for secondary_base in info.bases[1:]:
                if secondary_base not in self.hierarchy:
                    continue
                sec_info = self.hierarchy[secondary_base]
                if sec_info.is_interface:
                    continue

                offset = info.base_offsets.get(secondary_base, 0)
                sec_methods = self._collect_inherited_methods(secondary_base)
                for slot_name, (decl_sig, impl_symbol) in sec_methods.items():
                    slot_idx = self.allocator.primary_slot(slot_name)
                    if slot_idx is not None:
                        # If overridden by `info`, synthesize thunk if offset != 0
                        local_match = next(
                            (m for m in info.methods if m.slot_name == slot_name), None)
                        if local_match:
                            target_sym = f"{info.name}__{local_match.name}"
                            thunk_sym = self.thunk_synth.get_or_create_this_thunk(
                                info.name, local_match.name, target_sym, -offset
                            )
                            slots[slot_idx] = thunk_sym
                        elif slot_idx not in slots:
                            slots[slot_idx] = impl_symbol
                        slot_sigs[slot_idx] = decl_sig

        # 4. Check abstractness in concrete classes
        if not info.is_abstract:
            for slot_idx, sym in slots.items():
                if sym == "__pure_virtual_trap":
                    sig = slot_sigs.get(slot_idx)
                    sig_name = sig.name if sig else f"slot_{slot_idx}"
                    report.diagnostics.append(VTableDiagnostic(
                        code="VT001",
                        message=f"Concrete class '{info.name}' does not implement abstract method '{sig_name}'",
                        class_name=info.name
                    ))

        return VTableLayout(
            class_name=info.name,
            slots=slots,
            slot_signatures=slot_sigs,
            rtti_symbol=f"rtti_{info.name}",
            parent_vtable=parent_vtable_name
        )

    def _build_itable(
        self, cls_info: ClassInfo, iface_info: ClassInfo, report: VTableReport
    ) -> ITableLayout:
        itable_slots: Dict[int, str] = {}
        itable_sigs: Dict[int, MethodSignature] = {}

        class_methods = self._collect_inherited_methods(cls_info.name)

        for iface_method in iface_info.methods:
            slot_idx = self.allocator.iface_slot(
                iface_info.name, iface_method.slot_name)
            if slot_idx is None:
                continue

            if iface_method.slot_name in class_methods:
                _, impl_symbol = class_methods[iface_method.slot_name]
                itable_slots[slot_idx] = impl_symbol
                itable_sigs[slot_idx] = iface_method
            else:
                report.diagnostics.append(VTableDiagnostic(
                    code="VT002",
                    message=f"Class '{cls_info.name}' does not satisfy interface '{iface_info.name}' (missing '{iface_method.name}')",
                    class_name=cls_info.name
                ))
                itable_slots[slot_idx] = "__pure_virtual_trap"
                itable_sigs[slot_idx] = iface_method

        return ITableLayout(
            class_name=cls_info.name,
            interface_name=iface_info.name,
            slots=itable_slots,
            slot_signatures=itable_sigs
        )

    def _collect_inherited_methods(self, class_name: str) -> Dict[str, Tuple[MethodSignature, str]]:
        """Walk up class ancestors in reverse to build a map of slot_name -> (Signature, Symbol)."""
        methods: Dict[str, Tuple[MethodSignature, str]] = {}
        chain = list(
            reversed(self.hierarchy.ancestors(class_name))) + [class_name]

        for ancestor in chain:
            info = self.hierarchy[ancestor]
            if info.is_interface:
                continue
            for m in info.methods:
                sym = "__pure_virtual_trap" if m.is_abstract else f"{info.name}__{m.name}"
                methods[m.slot_name] = (m, sym)

        return methods


# ──────────────────────────────────────────────────────────────────────────────
# Virtual call lowering & IR generation
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class LoadVTablePtr:
    """IR Instruction: Loads vtable address from object instance header."""
    dest: str
    object_ptr: str
    vtable_byte_offset: int = 0

    def __str__(self) -> str:
        return f"{self.dest} = load_ptr [{self.object_ptr} + {self.vtable_byte_offset}]"


@dataclass(frozen=True)
class LoadSlot:
    """IR Instruction: Loads function pointer from given vtable slot."""
    dest: str
    vtable_ptr: str
    slot_index: int
    slot_size: int = 8

    def __str__(self) -> str:
        offset = self.slot_index * self.slot_size
        return f"{self.dest} = load_slot [{self.vtable_ptr} + {offset}] (slot {self.slot_index})"


@dataclass(frozen=True)
class IndirectCall:
    """IR Instruction: Executes an indirect call through a resolved function pointer."""
    dest: Optional[str]
    fn_ptr: str
    args: List[str]

    def __str__(self) -> str:
        args_str = ", ".join(self.args)
        if self.dest:
            return f"{self.dest} = call_indirect {self.fn_ptr}({args_str})"
        return f"call_indirect {self.fn_ptr}({args_str})"


class VirtualCallLowering:
    """
    Translates high-level method invocations into explicit vtable dispatch sequences.
    """

    def __init__(self, allocator: SlotAllocator, ptr_size: int = 8) -> None:
        self.allocator = allocator
        self.ptr_size = ptr_size
        self._temp_counter = 0

    def _new_temp(self, prefix: str = "t") -> str:
        self._temp_counter += 1
        return f"{prefix}_{self._temp_counter}"

    def lower_virtual_call(
        self,
        dest: Optional[str],
        receiver_ptr: str,
        slot_name: str,
        args: List[str]
    ) -> List[Any]:
        """
        Emits:
          1. t_vtable = load_ptr [receiver_ptr]
          2. t_fn = load_slot [t_vtable + (slot_idx * ptr_size)]
          3. dest = call_indirect t_fn(receiver_ptr, args...)
        """
        slot_idx = self.allocator.primary_slot(slot_name)
        if slot_idx is None:
            raise KeyError(
                f"Virtual slot '{slot_name}' has not been allocated in primary table.")

        t_vtable = self._new_temp("vptr")
        t_fn = self._new_temp("fn")

        full_args = [receiver_ptr] + args

        return [
            LoadVTablePtr(dest=t_vtable, object_ptr=receiver_ptr,
                          vtable_byte_offset=0),
            LoadSlot(dest=t_fn, vtable_ptr=t_vtable,
                     slot_index=slot_idx, slot_size=self.ptr_size),
            IndirectCall(dest=dest, fn_ptr=t_fn, args=full_args)
        ]

    def lower_interface_call(
        self,
        dest: Optional[str],
        fat_ptr_pair: Tuple[str, str],  # (data_ptr, itable_ptr)
        iface_name: str,
        slot_name: str,
        args: List[str]
    ) -> List[Any]:
        """
        Emits dispatch through an interface table (fat pointer).
        """
        data_ptr, itable_ptr = fat_ptr_pair
        slot_idx = self.allocator.iface_slot(iface_name, slot_name)
        if slot_idx is None:
            raise KeyError(
                f"Interface slot '{slot_name}' not found for interface '{iface_name}'.")

        t_fn = self._new_temp("ifn")
        full_args = [data_ptr] + args

        return [
            LoadSlot(dest=t_fn, vtable_ptr=itable_ptr,
                     slot_index=slot_idx, slot_size=self.ptr_size),
            IndirectCall(dest=dest, fn_ptr=t_fn, args=full_args)
        ]

ADVERTISEMENT = {
    "name": "langsys.generator.vtable",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['layout_vtable', 'layout_itable'],
        "input_types": ['class-hierarchy'],
        "output_types": ['vtable-layout'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "generator",
        "device": "cpu",
        "operations": ['layout_vtable', 'layout_itable'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)


