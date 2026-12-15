"""
dataflow.py
===========
A generic monotone dataflow analysis framework for compiler and static analysis.

Analyses are expressed as monotone functions over partially-ordered sets and
solved to fixed-point by chaotic iteration (worklist algorithm).

Theory
------
  A complete lattice  L = (S, ⊑, ⊥, ⊤, ⊔, ⊓)
    S     carrier set
    ⊑     partial order  (leq)
    ⊥     bottom — least element  (unreachable / undefined)
    ⊤     top   — greatest element  (unknown / overdefined)
    ⊔     join  — least upper bound  (merge at confluences)
    ⊓     meet  — greatest lower bound

  Forward analysis (data flows from entry outward):
      in[n]  = ⊔ { out[p]  |  p ∈ preds(n) }
      out[n] = f_n( in[n] )

  Backward analysis (data flows from exit inward):
      out[n] = ⊔ { in[s]   |  s ∈ succs(n) }
      in[n]  = f_n( out[n] )

  Termination: guaranteed for finite-height lattices; optional widening
  operator is provided for infinite-height lattices (e.g. intervals).

Integration guide
-----------------
  analyzer/    liveness, reaching-defs, alias analysis, type abstraction
  transformer/ dead-code elimination, constant folding, strength reduction
  validator/   null-safety, use-before-init, array-bounds analysis
  generator/   live ranges, interference graphs, instruction scheduling

Quick start
-----------
  # Wire up a CFG
  cfg = CFG()
  b0 = cfg.add_node("entry", data=Block(defs={"x"}, uses=set()))
  b1 = cfg.add_node("loop",  data=Block(defs={"y"}, uses={"x", "y"}))
  b2 = cfg.add_node("exit",  data=Block(defs=set(), uses={"y"}))
  cfg.add_edge(b0, b1); cfg.add_edge(b1, b1); cfg.add_edge(b1, b2)
  cfg.set_exit(b2)

  # Run liveness (backward gen-kill)
  result = WorklistSolver().solve(LivenessAnalysis(), cfg)
  print(result.live_in(b1))   # frozenset({'x', 'y'})
  print(result.live_out(b0))  # frozenset({'x'})
"""

from __future__ import annotations

import collections
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from enum import Enum, auto
from typing import (
    Any,
    Callable,
    ClassVar,
    Dict,
    FrozenSet,
    Generic,
    Hashable,
    Iterable,
    Iterator,
    List,
    Mapping,
    Optional,
    Set,
    Tuple,
    TypeVar,
)

__all__ = [
    # Lattice hierarchy
    "Lattice",
    "PowerSetLattice",
    "FlatValue",
    "FlatLattice",
    "MapLattice",
    # CFG
    "NodeId",
    "CFGNode",
    "CFGEdge",
    "CFG",
    # Analysis machinery
    "Direction",
    "DataflowProblem",
    "DataflowResult",
    "WorklistSolver",
    # Concrete built-in analyses
    "LivenessAnalysis",
    "ReachingDefinitions",
    "ConstantPropagation",
    # Errors
    "DataflowError",
]

# ──────────────────────────────────────────────────────────────────────────────
# Type variables
# ──────────────────────────────────────────────────────────────────────────────

L = TypeVar("L")          # lattice element type
E = TypeVar("E")          # element type for power-set lattice
V = TypeVar("V")          # concrete value type for flat lattice
K = TypeVar("K")          # key type for map lattice


# ──────────────────────────────────────────────────────────────────────────────
# Errors
# ──────────────────────────────────────────────────────────────────────────────


class DataflowError(Exception):
    """Raised for structural problems in the CFG or analysis configuration."""


# ──────────────────────────────────────────────────────────────────────────────
# Lattice ABC and built-in instances
# ──────────────────────────────────────────────────────────────────────────────


class Lattice(ABC, Generic[L]):
    """
    Abstract complete lattice.

    Implementors must supply bottom, top, join, and leq.
    meet defaults to a join-based approximation (sound but possibly imprecise);
    override for efficiency.  widen defaults to join; override for infinite-
    height lattices to ensure termination.
    """

    @abstractmethod
    def bottom(self) -> L:
        """Least element (⊥): represents 'no information yet'."""

    @abstractmethod
    def top(self) -> L:
        """Greatest element (⊤): represents 'all information / overdefined'."""

    @abstractmethod
    def join(self, a: L, b: L) -> L:
        """Least upper bound (a ⊔ b): merge information from two paths."""

    @abstractmethod
    def leq(self, a: L, b: L) -> bool:
        """True iff a ⊑ b (a is 'less informative than or equal to' b)."""

    def meet(self, a: L, b: L) -> L:
        """Greatest lower bound (a ⊓ b). Default: raise; override as needed."""
        raise NotImplementedError(
            f"{type(self).__name__} does not implement meet")

    def widen(self, old: L, new: L) -> L:
        """
        Widening operator for accelerating convergence on infinite lattices.

        Default: identical to join.  Override for interval or other analyses
        that cannot otherwise guarantee termination.
        """
        return self.join(old, new)

    def join_all(self, values: Iterable[L]) -> L:
        """Fold join over a sequence of lattice elements, starting from ⊥."""
        result = self.bottom()
        for v in values:
            result = self.join(result, v)
        return result


# ── Power-set lattice ─────────────────────────────────────────────────────────


class PowerSetLattice(Lattice[FrozenSet[E]], Generic[E]):
    """
    Lattice over subsets of a universe set.

      ⊥  = ∅               (empty set — no elements live/reachable)
      ⊤  = universe         (all elements)
      ⊔  = ∪                (union — union analyses: liveness, reaching defs)
      ⊓  = ∩                (intersection — intersection analyses: available exprs)
      ⊑  = ⊆

    Pass  join_is_union=False  to flip to an intersection-based analysis
    (available expressions, very busy expressions) where:
      ⊥ = universe, ⊤ = ∅, ⊔ = ∩.
    """

    def __init__(
        self,
        universe: Optional[FrozenSet[E]] = None,
        join_is_union: bool = True,
    ):
        self._universe: FrozenSet[E] = universe if universe is not None else frozenset(
        )
        self._join_is_union = join_is_union

    def bottom(self) -> FrozenSet[E]:
        return frozenset() if self._join_is_union else self._universe

    def top(self) -> FrozenSet[E]:
        return self._universe if self._join_is_union else frozenset()

    def join(self, a: FrozenSet[E], b: FrozenSet[E]) -> FrozenSet[E]:
        return a | b if self._join_is_union else a & b

    def meet(self, a: FrozenSet[E], b: FrozenSet[E]) -> FrozenSet[E]:
        return a & b if self._join_is_union else a | b

    def leq(self, a: FrozenSet[E], b: FrozenSet[E]) -> bool:
        return a <= b if self._join_is_union else a >= b


# ── Flat lattice ──────────────────────────────────────────────────────────────


class _FlatKind(Enum):
    BOTTOM = auto()
    CONCRETE = auto()
    TOP = auto()


@dataclass(frozen=True)
class FlatValue(Generic[V]):
    """
    An element of the flat lattice:

      ⊥  (BOTTOM)    — unreachable; no information
      ⟨v⟩ (CONCRETE) — definitely equal to concrete value v
      ⊤  (TOP)       — reachable but value is unknown

    Construct via  FlatValue.bot(), FlatValue.of(v), FlatValue.top().
    """

    _kind: _FlatKind
    _value: Optional[V] = field(default=None, compare=True)

    # ── constructors ─────────────────────────────────────────────────────────

    @classmethod
    def bot(cls) -> "FlatValue[V]":
        return cls(_FlatKind.BOTTOM)

    @classmethod
    def of(cls, value: V) -> "FlatValue[V]":
        return cls(_FlatKind.CONCRETE, value)

    @classmethod
    def top(cls) -> "FlatValue[V]":
        return cls(_FlatKind.TOP)

    # ── predicates ───────────────────────────────────────────────────────────

    @property
    def is_bottom(self) -> bool:
        return self._kind is _FlatKind.BOTTOM

    @property
    def is_top(self) -> bool:
        return self._kind is _FlatKind.TOP

    @property
    def is_concrete(self) -> bool:
        return self._kind is _FlatKind.CONCRETE

    @property
    def value(self) -> V:
        if not self.is_concrete:
            raise ValueError(f"FlatValue is {self._kind.name}, not CONCRETE")
        return self._value  # type: ignore[return-value]

    def __repr__(self) -> str:
        if self._kind is _FlatKind.BOTTOM:
            return "⊥"
        if self._kind is _FlatKind.TOP:
            return "⊤"
        return f"⟨{self._value!r}⟩"


class FlatLattice(Lattice[FlatValue[V]], Generic[V]):
    """
    Flat lattice over concrete values of type V.

      ⊥  ⊑  ⟨v⟩  ⊑  ⊤    for 
every concrete value v.
      ⟨v1⟩ ⊔ ⟨v2⟩ = ⟨v1⟩ if v1 == v2 else ⊤.
    """

    def bottom(self) -> FlatValue[V]:
        return FlatValue.bot()

    def top(self) -> FlatValue[V]:
        return FlatValue.top()

    def join(self, a: FlatValue[V], b: FlatValue[V]) -> FlatValue[V]:
        if a.is_bottom:
            return b
        if b.is_bottom:
            return a
        if a.is_top or b.is_top:
            return FlatValue.top()
        if a.value == b.value:
            return a
        return FlatValue.top()

    def leq(self, a: FlatValue[V], b: FlatValue[V]) -> bool:
        if a.is_bottom:
            return True
        if b.is_top:
            return True
        if a.is_concrete and b.is_concrete:
            return a.value == b.value
        return False


# ── Map lattice ───────────────────────────────────────────────────────────────


class MapLattice(Lattice[Dict[K, L]], Generic[K, L]):
    """
    Pointwise product lattice over mappings K -> L.

    Lifting a single-value lattice to a map of variables/registers.
    Missing keys evaluate implicitly to value_lattice.bottom().
    """

    def __init__(self, value_lattice: Lattice[L], domain: Optional[Iterable[K]] = None):
        self.value_lattice = value_lattice
        self._domain = frozenset(domain) if domain is not None else frozenset()

    def bottom(self) -> Dict[K, L]:
        return {k: self.value_lattice.bottom() for k in self._domain}

    def top(self) -> Dict[K, L]:
        return {k: self.value_lattice.top() for k in self._domain}

    def join(self, a: Dict[K, L], b: Dict[K, L]) -> Dict[K, L]:
        all_keys = set(a.keys()) | set(b.keys())
        result: Dict[K, L] = {}
        for k in all_keys:
            va = a.get(k, self.value_lattice.bottom())
            vb = b.get(k, self.value_lattice.bottom())
            result[k] = self.value_lattice.join(va, vb)
        return result

    def leq(self, a: Dict[K, L], b: Dict[K, L]) -> bool:
        all_keys = set(a.keys()) | set(b.keys())
        for k in all_keys:
            va = a.get(k, self.value_lattice.bottom())
            vb = b.get(k, self.value_lattice.bottom())
            if not self.value_lattice.leq(va, vb):
                return False
        return True


# ──────────────────────────────────────────────────────────────────────────────
# Control Flow Graph (CFG)
# ──────────────────────────────────────────────────────────────────────────────

NodeId = Hashable


@dataclass
class CFGNode:
    """Represents a single basic block or instruction in a CFG."""

    node_id: NodeId
    data: Any = None
    predecessors: Set[NodeId] = field(default_factory=set)
    successors: Set[NodeId] = field(default_factory=set)


@dataclass(frozen=True)
class CFGEdge:
    """A directed edge between two CFG nodes with an optional semantic tag."""

    src: NodeId
    dst: NodeId
    tag: Optional[str] = None


class CFG:
    """
    Control Flow Graph representation with predecessor and successor tracking.
    """

    def __init__(self) -> None:
        self._nodes: Dict[NodeId, CFGNode] = {}
        self._edges: Set[CFGEdge] = set()
        self._entry: Optional[NodeId] = None
        self._exit: Optional[NodeId] = None

    @property
    def entry(self) -> Optional[NodeId]:
        return self._entry

    @property
    def exit(self) -> Optional[NodeId]:
        return self._exit

    def set_entry(self, node_id: NodeId) -> None:
        if node_id not in self._nodes:
            raise DataflowError(f"Entry node {node_id!r} not in CFG")
        self._entry = node_id

    def set_exit(self, node_id: NodeId) -> None:
        if node_id not in self._nodes:
            raise DataflowError(f"Exit node {node_id!r} not in CFG")
        self._exit = node_id

    def add_node(self, node_id: NodeId, data: Any = None) -> NodeId:
        if node_id in self._nodes:
            self._nodes[node_id].data = data
        else:
            self._nodes[node_id] = CFGNode(node_id=node_id, data=data)
        if self._entry is None:
            self._entry = node_id
        return node_id

    def add_edge(self, src: NodeId, dst: NodeId, tag: Optional[str] = None) -> None:
        if src not in self._nodes:
            self.add_node(src)
        if dst not in self._nodes:
            self.add_node(dst)

        self._nodes[src].successors.add(dst)
        self._nodes[dst].predecessors.add(src)
        self._edges.add(CFGEdge(src, dst, tag))

    def node(self, node_id: NodeId) -> CFGNode:
        return self._nodes[node_id]

    def predecessors(self, node_id: NodeId) -> Set[NodeId]:
        return self._nodes[node_id].predecessors

    def successors(self, node_id: NodeId) -> Set[NodeId]:
        return self._nodes[node_id].successors

    def nodes(self) -> Iterable[CFGNode]:
        return self._nodes.values()

    def __iter__(self) -> Iterator[CFGNode]:
        return iter(self._nodes.values())

    def __len__(self) -> int:
        return len(self._nodes)


# ──────────────────────────────────────────────────────────────────────────────
# Analysis Machinery
# ──────────────────────────────────────────────────────────────────────────────


class Direction(Enum):
    FORWARD = auto()
    BACKWARD = auto()


class DataflowProblem(ABC, Generic[L]):
    """
    Abstract specification of a monotone dataflow problem.
    """

    @property
    @abstractmethod
    def direction(self) -> Direction:
        """FORWARD or BACKWARD."""

    @property
    @abstractmethod
    def lattice(self) -> Lattice[L]:
        """The underlying complete lattice."""

    @abstractmethod
    def initial_boundary_value(self) -> L:
        """Value at the entry (forward) or exit (backward) boundary."""

    @abstractmethod
    def transfer(self, node: CFGNode, in_val: L) -> L:
        """Transfer function: out = f_n(in)."""


@dataclass
class DataflowResult(Generic[L]):
    """Stores input and output lattice elements for each CFG node."""

    in_states: Dict[NodeId, L] = field(default_factory=dict)
    out_states: Dict[NodeId, L] = field(default_factory=dict)

    def get_in(self, node_id: NodeId) -> L:
        return self.in_states[node_id]

    def get_out(self, node_id: NodeId) -> L:
        return self.out_states[node_id]

    # Semantic aliases for liveness
    def live_in(self, node_id: NodeId) -> L:
        return self.in_states[node_id]

    def live_out(self, node_id: NodeId) -> L:
        return self.out_states[node_id]


class WorklistSolver:
    """
    Chaotic iteration worklist solver for monotone dataflow frameworks.
    Supports optional widening to accelerate or force termination on infinite lattices.
    """

    def __init__(self, max_iterations: int = 100_000, widen_after: Optional[int] = None):
        self.max_iterations = max_iterations
        self.widen_after = widen_after

    def solve(self, problem: DataflowProblem[L], cfg: CFG) -> DataflowResult[L]:
        if len(cfg) == 0:
            return DataflowResult()

        lattice = problem.lattice
        is_forward = problem.direction == Direction.FORWARD

        boundary_node = cfg.entry if is_forward else cfg.exit
        if boundary_node is None:
            raise DataflowError(
                f"CFG missing boundary node for {problem.direction.name} analysis")

        in_states: Dict[NodeId, L] = {
            n.node_id: lattice.bottom() for n in cfg.nodes()}
        out_states: Dict[NodeId, L] = {
            n.node_id: lattice.bottom() for n in cfg.nodes()}

        if is_forward:
            in_states[boundary_node] = problem.initial_boundary_value()
        else:
            out_states[boundary_node] = problem.initial_boundary_value()

        worklist: collections.deque[NodeId] = collections.deque(
            n.node_id for n in cfg.nodes())
        in_worklist: Set[NodeId] = set(worklist)

        iterations = 0
        iteration_counts: Dict[NodeId, int] = collections.defaultdict(int)

        while worklist:
            iterations += 1
            if iterations > self.max_iterations:
                raise DataflowError(
                    "Dataflow solver exceeded maximum iteration threshold (divergence)")

            u = worklist.popleft()
            in_worklist.remove(u)
            iteration_counts[u] += 1
            node = cfg.node(u)

            if is_forward:
                preds = cfg.predecessors(u)
                if preds:
                    in_val = lattice.join_all(out_states[p] for p in preds)
                else:
                    in_val = in_states[u]

                in_states[u] = in_val
                old_out = out_states[u]
                new_out = problem.transfer(node, in_val)

                if self.widen_after and iteration_counts[u] > self.widen_after:
                    new_out = lattice.widen(old_out, new_out)

                if not lattice.leq(new_out, old_out):
                    out_states[u] = lattice.join(old_out, new_out)
                    for s in cfg.successors(u):
                        if s not in in_worklist:
                            worklist.append(s)
                            in_worklist.add(s)
            else:
                succs = cfg.successors(u)
                if succs:
                    out_val = lattice.join_all(in_states[s] for s in succs)
                else:
                    out_val = out_states[u]

                out_states[u] = out_val
                old_in = in_states[u]
                new_in = problem.transfer(node, out_val)

                if self.widen_after and iteration_counts[u] > self.widen_after:
                    new_in = lattice.widen(old_in, new_in)

                if not lattice.leq(new_in, old_in):
                    in_states[u] = lattice.join(old_in, new_in)
                    for p in cfg.predecessors(u):
                        if p not in in_worklist:
                            worklist.append(p)
                            in_worklist.add(p)

        return DataflowResult(in_states=in_states, out_states=out_states)


# ──────────────────────────────────────────────────────────────────────────────
# Concrete Built-in Analyses
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class Block:
    """Basic container representing a block's definitions and uses."""

    defs: Set[str] = field(default_factory=set)
    uses: Set[str] = field(default_factory=set)


class LivenessAnalysis(DataflowProblem[FrozenSet[str]]):
    """
    Backward live-variable analysis:
      in[n] = use[n] ∪ (out[n] \\ def[n])
    """

    def __init__(self, universe: Optional[FrozenSet[str]] = None):
        self._lattice = PowerSetLattice[str](
            universe=universe, join_is_union=True)

    @property
    def direction(self) -> Direction:
        return Direction.BACKWARD

    @property
    def lattice(self) -> Lattice[FrozenSet[str]]:
        return self._lattice

    def initial_boundary_value(self) -> FrozenSet[str]:
        return frozenset()

    def transfer(self, node: CFGNode, out_val: FrozenSet[str]) -> FrozenSet[str]:
        data: Block = node.data if isinstance(node.data, Block) else Block()
        return frozenset(data.uses) | (out_val - frozenset(data.defs))


@dataclass(frozen=True)
class Definition:
    var: str
    site: NodeId


class ReachingDefinitions(DataflowProblem[FrozenSet[Definition]]):
    """
    Forward reaching definitions analysis:
      out[n] = gen[n] ∪ (in[n] \\ kill[n])
    """

    def __init__(self, universe: Optional[FrozenSet[Definition]] = None):
        self._lattice = PowerSetLattice[Definition](
            universe=universe, join_is_union=True)

    @property
    def direction(self) -> Direction:
        return Direction.FORWARD

    @property
    def lattice(self) -> Lattice[FrozenSet[Definition]]:
        return self._lattice

    def initial_boundary_value(self) -> FrozenSet[Definition]:
        return frozenset()

    def transfer(self, node: CFGNode, in_val: FrozenSet[Definition]) -> FrozenSet[Definition]:
        data: Block = node.data if isinstance(node.data, Block) else Block()
        gen = frozenset(Definition(v, node.node_id) for v in data.defs)
        kill = frozenset(d for d in in_val if d.var in data.defs)
        return gen | (in_val - kill)


@dataclass
class Assignment:
    target: str
    expr: Callable[[Dict[str, FlatValue[int]]], FlatValue[int]]


class ConstantPropagation(DataflowProblem[Dict[str, FlatValue[int]]]):
    """
    Forward constant propagation over the flat integer lattice.
    """

    def __init__(self, variables: Iterable[str]):
        self._variables = list(variables)
        self._val_lat = FlatLattice[int]()
        self._lattice = MapLattice[str, FlatValue[int]](
            self._val_lat, domain=self._variables)

    @property
    def direction(self) -> Direction:
        return Direction.FORWARD

    @property
    def lattice(self) -> Lattice[Dict[str, FlatValue[int]]]:
        return self._lattice

    def initial_boundary_value(self) -> Dict[str, FlatValue[int]]:
        return {v: FlatValue.bot() for v in self._variables}

    def transfer(
        self, node: CFGNode, in_val: Dict[str, FlatValue[int]]
    ) -> Dict[str, FlatValue[int]]:
        out = dict(in_val)
        if isinstance(node.data, Assignment):
            out[node.data.target] = node.data.expr(in_val)
        return out


# ──────────────────────────────────────────────────────────────────────────────
# Verification & Self-Test
# ──────────────────────────────────────────────────────────────────────────────


ADVERTISEMENT = {
    "name": "langsys.analyzer.dataflow",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['liveness', 'reaching_defs', 'constant_propagation'],
        "input_types": ['cfg'],
        "output_types": ['dataflow-result'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "analyzer",
        "device": "cpu",
        "operations": ['liveness', 'reaching_defs', 'constant_propagation'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)


if __name__ == "__main__":
    # ── Test 1: Liveness Analysis on Loop ────────────────────────────────────
    cfg1 = CFG()
    b0 = cfg1.add_node("entry", data=Block(defs={"x"}, uses=set()))
    b1 = cfg1.add_node("loop", data=Block(defs={"y"}, uses={"x", "y"}))
    b2 = cfg1.add_node("exit", data=Block(defs=set(), uses={"y"}))

    cfg1.add_edge(b0, b1)
    cfg1.add_edge(b1, b1)  # self loop
    cfg1.add_edge(b1, b2)
    cfg1.set_entry(b0)
    cfg1.set_exit(b2)

    solver = WorklistSolver()
    res1 = solver.solve(LivenessAnalysis(), cfg1)

    assert res1.live_in(b1) == frozenset({"x", "y"})
    # y is used in the loop before being redefined, so it is live across
    # the back-edge and therefore live-out of the entry block as well.
    assert res1.live_out(b0) == frozenset({"x", "y"})
    assert res1.live_in(b0) == frozenset({"y"})

    # ── Test 2: Constant Propagation ─────────────────────────────────────────
    cfg2 = CFG()
    # x = 5
    n0 = cfg2.add_node("n0", data=Assignment("x", lambda env: FlatValue.of(5)))
    # y = x + 10 -> 15
    n1 = cfg2.add_node(
        "n1",
        data=Assignment(
            "y",
            lambda env: (
                FlatValue.of(env["x"].value + 10)
                if env["x"].is_concrete
                else FlatValue.top()
            ),
        ),
    )
    cfg2.add_edge(n0, n1)
    cfg2.set_entry(n0)
    cfg2.set_exit(n1)

    res2 = solver.solve(ConstantPropagation(["x", "y"]), cfg2)
    assert res2.get_out(n1)["x"] == FlatValue.of(5)
    assert res2.get_out(n1)["y"] == FlatValue.of(15)

    print("All dataflow assertions executed successfully.")
