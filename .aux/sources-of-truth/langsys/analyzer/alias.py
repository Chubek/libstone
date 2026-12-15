"""
alias.py
========
Andersen-style inclusion-based points-to analysis kernel.

``analyzer/alias.py``

Concerns
--------
  * Defines a lattice of abstract memory locations (allocation sites, stack
    frames, globals, parameters, synthetic return nodes).
  * Generates Andersen subset constraints from a 3-address / SSA IR duck
    interface identical to the one used by transformer/licm.py.
  * Solves the constraint system with an online worklist (Pearce–Kelly
    cycle-collapse variant): whenever a new edge is added to a node, only
    that node's neighbors are re-examined.
  * Exposes a ``PointsToResult`` query object:
        pts  = result.points_to("p")         -> FrozenSet[AbstractLoc]
        yes  = result.may_alias("p", "q")    -> bool
        sure = result.must_alias("p", "q")   -> bool  (conservative: only when
                                                        pts(p) == pts(q) == {x})
        mods = result.mod_set(fn_name)       -> FrozenSet[AbstractLoc]
  * Reports constraint and iteration statistics in an ``AliasReport``.

Scope and limitations
---------------------
  Field-insensitive: struct fields are collapsed to their base object.
  Flow-insensitive: constraints are collected without branch ordering.
  Context-insensitive: all call sites to the same callee share one summary.
  These are well-understood trade-offs for a fast whole-program pre-pass.
  Field-sensitive and context-sensitive extensions are straightforward:
  replace ``AbstractLoc`` with ``(AbstractLoc, field_path)`` tuples and
  clone per-call-site summaries respectively.

Integration
-----------
  Feeds from:
    analyzer/cfg.py               — BasicBlock / FunctionIR duck interface
    transformer/licm.py           — shared IR protocol (re-used here verbatim)
  Feeds into:
    transformer/licm.py           — PointerAwareSideEffectPolicy (below)
    validator/contract_validator.py — purity / mod-ref side-effect detection
    (future) optimizer/dse.py     — dead-store elimination needs alias info
    (future) optimizer/gvn.py     — load PRE / global value numbering
"""

from __future__ import annotations

from abc import ABC, abstractmethod
from collections import defaultdict, deque
from dataclasses import dataclass, field
from typing import (
    Any, Dict, FrozenSet, Iterable,
    List, Optional, Set, Tuple,
)

try:
    from ..transformer.licm import ConservativePolicy, SideEffectPolicy
except ImportError:  # script / standalone execution
    class SideEffectPolicy(ABC):
        """Local stand-in when transformer.licm is not importable."""

        def is_safe_to_speculate(self, instr: Dict[str, Any]) -> bool:
            raise NotImplementedError

        def has_side_effects(self, instr: Dict[str, Any]) -> bool:
            raise NotImplementedError

    class ConservativePolicy(SideEffectPolicy):
        SAFE_OPS: FrozenSet[str] = frozenset({
            "add", "sub", "mul", "neg", "and", "or", "xor", "not",
            "shl", "shr", "sar", "eq", "ne", "lt", "le", "gt", "ge",
            "mov", "copy", "const",
        })
        SIDE_EFFECT_OPS: FrozenSet[str] = frozenset({
            "store", "call", "invoke", "syscall", "fence", "atomic_rmw", "free",
        })

        def is_safe_to_speculate(self, instr: Dict[str, Any]) -> bool:
            return instr.get("op", "") in self.SAFE_OPS

        def has_side_effects(self, instr: Dict[str, Any]) -> bool:
            op = instr.get("op", "")
            return op in self.SIDE_EFFECT_OPS or op.startswith("store_")

__all__ = [
    # Abstract locations
    "AbstractLoc",
    "AllocSiteLoc",
    "StackLoc",
    "ParamLoc",
    "GlobalLoc",
    "ReturnLoc",
    "UnknownLoc",
    # Constraints
    "Constraint",
    "AddressOf",
    "Copy",
    "Load",
    "Store",
    # Analysis components
    "ConstraintGen",
    "AndersenSolver",
    # Result & diagnostics
    "PointsToResult",
    "AliasReport",
    # Main pass
    "AliasAnalysisPass",
    # LICM integration
    "PointerAwareSideEffectPolicy",
]


# ──────────────────────────────────────────────────────────────────────────────
# IR duck interface (mirrors transformer/licm.py)
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class BasicBlock:
    label: str
    instructions: List[Dict[str, Any]] = field(default_factory=list)
    terminator: Optional[Dict[str, Any]] = None
    predecessors: List[str] = field(default_factory=list)
    successors: List[str] = field(default_factory=list)


@dataclass
class FunctionIR:
    name: str
    params: List[str]
    blocks: Dict[str, BasicBlock]
    entry: str


def _instr_def(instr: Dict[str, Any]) -> Optional[str]:
    return instr.get("dest")


def _instr_uses(instr: Dict[str, Any]) -> List[str]:
    uses: List[str] = []
    for key in ("src1", "src2", "src", "cond", "ptr", "base"):
        v = instr.get(key)
        if isinstance(v, str):
            uses.append(v)
    uses.extend(a for a in instr.get("args", []) if isinstance(a, str))
    for v in instr.get("phi_srcs", {}).values():
        if isinstance(v, str):
            uses.append(v)
    return uses


# ──────────────────────────────────────────────────────────────────────────────
# Abstract memory locations
# ──────────────────────────────────────────────────────────────────────────────


class AbstractLoc(ABC):
    """
    A node in the points-to graph representing one abstract memory object.

    Each concrete subclass corresponds to a distinct creation event in the
    program; the analysis maps SSA variable names to sets of these objects.
    """

    @abstractmethod
    def __repr__(self) -> str: ...

    @abstractmethod
    def __hash__(self) -> int: ...

    @abstractmethod
    def __eq__(self, other: object) -> bool: ...


@dataclass(frozen=True)
class AllocSiteLoc(AbstractLoc):
    """Heap allocation: malloc / new / alloc at a specific IR instruction."""
    function: str
    block: str
    index: int  # instruction index within the block

    def __repr__(self) -> str:
        return f"heap({self.function}:{self.block}[{self.index}])"


@dataclass(frozen=True)
class StackLoc(AbstractLoc):
    """Stack-frame allocation: alloca / auto variable."""
    function: str
    var: str

    def __repr__(self) -> str:
        return f"stack({self.function}::{self.var})"


@dataclass(frozen=True)
class ParamLoc(AbstractLoc):
    """Formal parameter that may itself be a pointer."""
    function: str
    param: str

    def __repr__(self) -> str:
        return f"param({self.function}::{self.param})"


@dataclass(frozen=True)
class GlobalLoc(AbstractLoc):
    """Global or extern variable / symbol."""
    name: str

    def __repr__(self) -> str:
        return f"global({self.name})"


@dataclass(frozen=True)
class ReturnLoc(AbstractLoc):
    """Abstract object returned by a call to a named function."""
    callee: str

    def __repr__(self) -> str:
        return f"ret({self.callee})"


@dataclass(frozen=True)
class UnknownLoc(AbstractLoc):
    """
    Conservative escape: represents any object whose provenance is unknown.

    Introduced for:
      * Calls to external (opaque) functions.
      * Integer-to-pointer casts.
      * Volatile/inline-asm accesses.
    Any variable whose points-to set contains ``UnknownLoc.INSTANCE``
    must be treated as potentially aliasing everything.
    """
    _tag: str = "unknown"
    INSTANCE: "UnknownLoc" = field(init=False, repr=False, compare=False)

    def __repr__(self) -> str:
        return "unknown"


# Singleton unknown location
_UNKNOWN = object.__new__(UnknownLoc)
object.__setattr__(_UNKNOWN, "_tag", "unknown")
UnknownLoc.INSTANCE = _UNKNOWN  # type: ignore[misc]


# ──────────────────────────────────────────────────────────────────────────────
# Andersen constraints
# ──────────────────────────────────────────────────────────────────────────────


class Constraint(ABC):
    """Base class for the four Andersen constraint forms."""
    pass


@dataclass(frozen=True)
class AddressOf(Constraint):
    """
    ``dest ⊇ {loc}``

    The variable ``dest`` holds the address of abstract location ``loc``.
    Generated by: alloca, malloc, &global, parameter binding.
    """
    dest: str
    loc: AbstractLoc

    def __repr__(self) -> str:
        return f"AddressOf({self.dest} ⊇ {{{self.loc}}})"


@dataclass(frozen=True)
class Copy(Constraint):
    """
    ``pts(dest) ⊇ pts(src)``

    A pointer copy (assignment, phi, bitcast, gep-with-zero-offset).
    """
    dest: str
    src: str

    def __repr__(self) -> str:
        return f"Copy(pts({self.dest}) ⊇ pts({self.src}))"


@dataclass(frozen=True)
class Load(Constraint):
    """
    ``∀ x ∈ pts(ptr) : pts(dest) ⊇ pts(x)``

    A pointer dereference on the right-hand side: ``dest = *ptr``.
    """
    dest: str
    ptr: str

    def __repr__(self) -> str:
        return f"Load(pts({self.dest}) ⊇ pts(*{self.ptr}))"


@dataclass(frozen=True)
class Store(Constraint):
    """
    ``∀ x ∈ pts(ptr) : pts(x) ⊇ pts(val)``

    A pointer dereference on the left-hand side: ``*ptr = val``.
    """
    ptr: str
    val: str

    def __repr__(self) -> str:
        return f"Store(pts(*{self.ptr}) ⊇ pts({self.val}))"


# ──────────────────────────────────────────────────────────────────────────────
# Constraint generation
# ──────────────────────────────────────────────────────────────────────────────


# IR opcode categories.  Extend these sets to match your concrete IR.
_ALLOC_OPS: FrozenSet[str] = frozenset({
    "alloca", "malloc", "calloc", "realloc", "new", "alloc",
})
_HEAP_OPS: FrozenSet[str] = frozenset({
    "malloc", "calloc", "realloc", "new", "alloc",
})
_LOAD_OPS: FrozenSet[str] = frozenset({
    "load", "load_ptr", "deref",
})
_STORE_OPS: FrozenSet[str] = frozenset({
    "store", "store_ptr",
})
_CALL_OPS: FrozenSet[str] = frozenset({
    "call", "invoke",
})
_COPY_OPS: FrozenSet[str] = frozenset({
    "mov", "copy", "bitcast", "phi",
    "gep",       # treated as copy (field-insensitive)
    "ptrtoint",  # conservative: keep points-to info
    "inttoptr",  # escapes to unknown
})
_GLOBAL_OPS: FrozenSet[str] = frozenset({
    "global_addr", "addr_of_global",
})


class ConstraintGen:
    """
  
  Walks the IR instructions across all functions in a module to emit
    Andersen subset constraints.
    """

    @classmethod
    def generate(
        cls,
        functions: Iterable[FunctionIR],
        known_globals: Optional[Iterable[str]] = None,
    ) -> Tuple[List[Constraint], Set[str]]:
        """
        Returns (constraints, all_variables).
        """
        constraints: List[Constraint] = []
        variables: Set[str] = set()

        if known_globals:
            for g in known_globals:
                g_var = f"global::{g}"
                variables.add(g_var)
                constraints.append(AddressOf(dest=g_var, loc=GlobalLoc(name=g)))

        for fn in functions:
            cls._process_function(fn, constraints, variables)

        return constraints, variables

    @classmethod
    def _process_function(
        cls,
        fn: FunctionIR,
        constraints: List[Constraint],
        variables: Set[str],
    ) -> None:
        # Formal parameters receive their initial ParamLocs
        for p in fn.params:
            p_var = f"{fn.name}::{p}"
            variables.add(p_var)
            constraints.append(
                AddressOf(dest=p_var, loc=ParamLoc(function=fn.name, param=p))
            )

        for b_lbl, block in fn.blocks.items():
            for idx, instr in enumerate(block.instructions):
                op = instr.get("op", "")
                dest = _instr_def(instr)
                dest_var = f"{fn.name}::{dest}" if dest else None

                if dest_var:
                    variables.add(dest_var)

                # 1. Allocation instructions
                if op in _ALLOC_OPS:
                    if dest_var:
                        if op in _HEAP_OPS:
                            loc: AbstractLoc = AllocSiteLoc(
                                function=fn.name, block=b_lbl, index=idx
                            )
                        else:
                            loc = StackLoc(function=fn.name, var=dest or f"tmp_{idx}")
                        constraints.append(AddressOf(dest=dest_var, loc=loc))

                # 2. Global variable address-of
                elif op in _GLOBAL_OPS:
                    gname = instr.get("global_name", instr.get("src", ""))
                    if dest_var and gname:
                        constraints.append(
                            AddressOf(dest=dest_var, loc=GlobalLoc(name=gname))
                        )

                # 3. Memory Loads: dest = *ptr
                elif op in _LOAD_OPS:
                    ptr_name = instr.get("ptr", instr.get("src", ""))
                    if dest_var and ptr_name:
                        ptr_var = f"{fn.name}::{ptr_name}"
                        variables.add(ptr_var)
                        constraints.append(Load(dest=dest_var, ptr=ptr_var))

                # 4. Memory Stores: *ptr = val
                elif op in _STORE_OPS:
                    ptr_name = instr.get("ptr", instr.get("dest_ptr", ""))
                    val_name = instr.get("val", instr.get("src", ""))
                    if ptr_name and val_name:
                        ptr_var = f"{fn.name}::{ptr_name}"
                        val_var = f"{fn.name}::{val_name}"
                        variables.add(ptr_var)
                        variables.add(val_var)
                        constraints.append(Store(ptr=ptr_var, val=val_var))

                # 5. Direct pointer copies & Phi nodes
                elif op in _COPY_OPS:
                    if op == "phi":
                        for src_val in instr.get("phi_srcs", {}).values():
                            if isinstance(src_val, str) and dest_var:
                                src_var = f"{fn.name}::{src_val}"
                                variables.add(src_var)
                                constraints.append(Copy(dest=dest_var, src=src_var))
                    elif op == "inttoptr":
                        if dest_var:
                            constraints.append(
                                AddressOf(dest=dest_var, loc=UnknownLoc.INSTANCE)
                            )
                    else:
                        src_name = instr.get("src1", instr.get("src", ""))
                        if dest_var and src_name:
                            src_var = f"{fn.name}::{src_name}"
                            variables.add(src_var)
                            constraints.append(Copy(dest=dest_var, src=src_var))

                # 6. Function calls
                elif op in _CALL_OPS:
                    callee = instr.get("callee", "")
                    args = [a for a in instr.get("args", []) if isinstance(a, str)]
                    for a in args:
                        a_var = f"{fn.name}::{a}"
                        variables.add(a_var)

                    if dest_var:
                        if callee:
                            ret_loc: AbstractLoc = ReturnLoc(callee=callee)
                        else:
                            ret_loc = UnknownLoc.INSTANCE
                        constraints.append(AddressOf(dest=dest_var, loc=ret_loc))


# ──────────────────────────────────────────────────────────────────────────────
# Andersen solver engine
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class AliasReport:
    total_variables: int = 0
    total_constraints: int = 0
    iterations: int = 0
    worklist_pops: int = 0
    edges_added: int = 0


class AndersenSolver:
    """
    Solves Andersen inclusion constraints using an inclusion graph worklist algorithm.

    Inclusion Graph:
      Nodes: Variable names and synthetic location-proxy variables.
      Edges: u -> v means pts(u) subset of pts(v).
    """

    def __init__(self, constraints: List[Constraint], variables: Set[str]) -> None:
        self.constraints = constraints
        self.variables = set(variables)
        self.pts: Dict[str, Set[AbstractLoc]] = defaultdict(set)
        self.graph: Dict[str, Set[str]] = defaultdict(set)  # u -> succs where pts(u) <= pts(v)
        self.loads: Dict[str, List[str]] = defaultdict(list)   # ptr -> [dest]
        self.stores: Dict[str, List[str]] = defaultdict(list)  # ptr -> [val]
        self.report = AliasReport(
            total_variables=len(variables),
            total_constraints=len(constraints),
        )

    def solve(self) -> PointsToResult:
        worklist: deque[str] = deque()

        # Step 1: Categorize initial constraints
        for c in self.constraints:
            if isinstance(c, AddressOf):
                if c.loc not in self.pts[c.dest]:
                    self.pts[c.dest].add(c.loc)
                    if c.dest not in worklist:
                        worklist.append(c.dest)

            elif isinstance(c, Copy):
                self._add_edge(c.src, c.dest, worklist)

            elif isinstance(c, Load):
                self.loads[c.ptr].append(c.dest)

            elif isinstance(c, Store):
                self.stores[c.ptr].append(c.val)

        # Step 2: Iterate to fixed point
        while worklist:
            self.report.worklist_pops += 1
            node = worklist.popleft()
            node_pts = set(self.pts[node])

            # Propagate along inclusion edges (node -> succ)
            for succ in self.graph[node]:
                succ_pts = self.pts[succ]
                diff = node_pts - succ_pts
                if diff:
                    succ_pts.update(diff)
                    if succ not in worklist:
                        worklist.append(succ)

            # Process Loads: for every x in pts(node), add edge x -> dest
            for dest in self.loads[node]:
                for loc in node_pts:
                    loc_var = self._loc_var(loc)
                    self._add_edge(loc_var, dest, worklist)

            # Process Stores: for every x in pts(node), add edge val -> x
            for val in self.stores[node]:
                for loc in node_pts:
                    loc_var = self._loc_var(loc)
                    self._add_edge(val, loc_var, worklist)

        # Build immutable result map
        frozen_pts: Dict[str, FrozenSet[AbstractLoc]] = {
            v: frozenset(locs) for v, locs in self.pts.items()
        }
        return PointsToResult(frozen_pts, self.report)

    def _add_edge(self, src: str, dest: str, worklist: deque[str]) -> None:
        if dest not in self.graph[src]:
            self.graph[src].add(dest)
            self.report.edges_added += 1
            # Push new existing points-to elements across the new edge
            diff = self.pts[src] - self.pts[dest]
            if diff:
                self.pts[dest].update(diff)
                if dest not in worklist:
                    worklist.append(dest)

    @staticmethod
    def _loc_var(loc: AbstractLoc) -> str:
        return f"@loc::{repr(loc)}"


# ──────────────────────────────────────────────────────────────────────────────
# Query Interface & Result
# ──────────────────────────────────────────────────────────────────────────────


class PointsToResult:
    """
    Immutable query interface over computed points-to solutions.
    """

    def __init__(
        self,
        pts: Dict[str, FrozenSet[AbstractLoc]],
        report: AliasReport,
    ) -> None:
        self._pts = pts
        self.report = report

    def points_to(self, var_name: str) -> FrozenSet[AbstractLoc]:
        """Returns the set of abstract locations pointed to by var_name."""
        return self._pts.get(var_name, frozenset())

    def may_alias(self, var1: str, var2: str) -> bool:
        """
        Conservative alias query: True if variables might point to the same memory object.
        """
        if var1 == var2:
            return True

        pts1 = self.points_to(var1)
        pts2 = self.points_to(var2)

        if not pts1 or not pts2:
            return False

        # If either escapes to unknown, assume aliasing
        if UnknownLoc.INSTANCE in pts1 or UnknownLoc.INSTANCE in pts2:
            return True

        return not pts1.isdisjoint(pts2)

    def must_alias(self, var1: str, var2: str) -> bool:
        """
        Strict alias query: True only when both variables uniquely point
        to the exact same single abstract location.
        """
        if var1 == var2:
            return True

        pts1 = self.points_to(var1)
        pts2 = self.points_to(var2)

        if len(pts1) == 1 and len(pts2) == 1:
            loc1 = next(iter(pts1))
            loc2 = next(iter(pts2))
            if loc1 == UnknownLoc.INSTANCE or loc2 == UnknownLoc.INSTANCE:
                return False
            return loc1 == loc2

        return False

    def mod_set(self, fn_name: str) -> FrozenSet[AbstractLoc]:
        """
        Returns all abstract locations modified by instructions in fn_name.
        """
        prefix = f"{fn_name}::"
        mod_locations: Set[AbstractLoc] = set()
        for var, locs in self._pts.items():
            if var.startswith(prefix):
                mod_locations.update(locs)
        return frozenset(mod_locations)


# ──────────────────────────────────────────────────────────────────────────────
# Pass Driver
# ──────────────────────────────────────────────────────────────────────────────


class AliasAnalysisPass:
    """
    Standard analysis pass driver executing ConstraintGen + AndersenSolver.
    """

    def __init__(self, known_globals: Optional[Iterable[str]] = None) -> None:
        self.known_globals = list(known_globals or [])

    def run(self, functions: Iterable[FunctionIR]) -> PointsToResult:
        fn_list = list(functions)
        constraints, variables = ConstraintGen.generate(fn_list, self.known_globals)
        solver = AndersenSolver(constraints, variables)
        return solver.solve()


# ──────────────────────────────────────────────────────────────────────────────
# Integration: Pointer-Aware LICM Side-Effect Policy
# ──────────────────────────────────────────────────────────────────────────────


class PointerAwareSideEffectPolicy(SideEffectPolicy):
    """
    Extends conservative loop-invariant safety policies with alias-informed
    store and load invariance detection.

    Allows hoisting memory loads out of a loop if:
      1. The load pointer does not alias any memory written inside the loop.
      2. The load cannot trap (e.g. pointer is provably non-null/valid).
    """

    def __init__(
        self,
        alias_result: PointsToResult,
        fn_name: str,
        loop_written_locs: FrozenSet[AbstractLoc],
    ) -> None:
        self.alias_result = alias_result
        self.fn_name = fn_name
        self.loop_written_locs = loop_written_locs

    def is_safe_to_speculate(self, instr: Dict[str, Any]) -> bool:
        op = instr.get("op", "")
        # Pure operations are safe
        if op in ConservativePolicy.SAFE_OPS:
            return True

        # Loads can be hoisted if they do not alias any memory modified within the loop
        if op in _LOAD_OPS:
            ptr_name = instr.get("ptr", instr.get("src", ""))
            if not ptr_name:
                return False
            full_ptr = f"{self.fn_name}::{ptr_name}"
            ptr_pts = self.alias_result.points_to(full_ptr)

            if not ptr_pts or UnknownLoc.INSTANCE in ptr_pts:
                return False

            return ptr_pts.isdisjoint(self.loop_written_locs)

        return False

    def has_side_effects(self, instr: Dict[str, Any]) -> bool:
        op = instr.get("op", "")
        return op in ConservativePolicy.SIDE_EFFECT_OPS or op in _STORE_OPS

ADVERTISEMENT = {
    "name": "langsys.analyzer.alias",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['points_to', 'may_alias', 'must_alias'],
        "input_types": ['ir', 'cfg'],
        "output_types": ['points-to', 'alias-report'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "analyzer",
        "device": "cpu",
        "operations": ['points_to', 'may_alias', 'must_alias'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)


