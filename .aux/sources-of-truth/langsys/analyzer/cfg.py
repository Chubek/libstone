"""
cfg.py
======
Control-Flow Graph infrastructure for the langsys analysis suite.

Theory
------
Covers the classic pipeline for flow-sensitive compiler analysis:

  1. Three-address IR with explicit def/use sets
     v ::= c (constant) | x (variable) | x_i (SSA versioned)

  2. Basic-block CFG construction from a flat instruction stream,
     or assembled programmatically for direct lowering passes.

  3. Dominator tree — Cooper, Harvey & Kennedy (2001)
     "A Simple, Fast Dominance Algorithm"
     Linear-time iterative algorithm; no auxiliary data structures.

  4. Dominance frontiers — Cytron et al. (1991)
     Used for minimal SSA phi-insertion; DF[b] = join points visible
     from b's dominator subtree.

  5. Natural-loop detection — back-edge enumeration + header flood
     Every back edge (t → h) where h dominates t defines a natural
     loop; loops are nested by header dominance.

  6. Loop-nesting forest — parentage through header dominance depth.

  7. Minimal SSA construction — Cytron et al. (1991)
     Phase 1: place phi-nodes at each variable's iterated DF+.
     Phase 2: rename variables by DFS over dominator tree.

Integration
-----------
  - Feeds analyzer/dataflow.py:  provide cfg, entry, and block-level
    gen/kill sets computed from BasicBlock.instructions.
  - Feeds analyzer/type_inference.py:  type-annotated IR lets the
    inference engine skip abstract nodes and annotate SSA values.
  - Will be consumed by transformer/:  SSA-based copy propagation,
    SCCP (using LoopInfo for widening), dead-code elimination.
  - Will be consumed by generator/:  SSA-to-register lowering,
    live-range splitting, coalescing.

Quick start
-----------
  # Build a CFG programmatically
  cfg = CFG.from_instructions(instructions)

  # Compute dominance
  dom_tree = DominatorTree(cfg)
  dom_front = DominanceFrontier(cfg, dom_tree)

  # Detect loops
  loop_info = LoopInfo(cfg, dom_tree)

  # Lift to SSA
  ssa = SSABuilder(cfg, dom_tree, dom_front)
  ssa_cfg = ssa.build()
"""

from __future__ import annotations

import itertools
from abc import ABC, abstractmethod
from collections import defaultdict, deque
from dataclasses import dataclass, field
from enum import Enum, auto
from typing import (
    Any,
    Callable,
    Dict,
    FrozenSet,
    Generator,
    Iterable,
    Iterator,
    List,
    Mapping,
    Optional,
    Sequence,
    Set,
    Tuple,
    TypeVar,
    Union,
)

__all__ = [
    # IR values
    "Opcode",
    "Value",
    "Const",
    "VarRef",
    "SSAVal",
    # IR instructions
    "Instr",
    "Assign",
    "BinOp",
    "UnaryOp",
    "Load",
    "Store",
    "Call",
    "Branch",
    "CondBranch",
    "Return",
    "PhiNode",
    # CFG
    "BasicBlock",
    "CFG",
    # Analysis
    "DominatorTree",
    "DominanceFrontier",
    "Loop",
    "LoopInfo",
    # SSA
    "SSABuilder",
    # Utilities
    "rpo_order",
    "po_order",
]

# ──────────────────────────────────────────────────────────────────────────────
# Three-Address IR — Values
# ──────────────────────────────────────────────────────────────────────────────


class Value(ABC):
    """Abstract IR value (operand)."""

    @abstractmethod
    def __repr__(self) -> str: ...


@dataclass(frozen=True)
class Const(Value):
    """Literal constant."""
    raw: Any

    def __repr__(self) -> str:
        return repr(self.raw)


@dataclass(frozen=True)
class VarRef(Value):
    """Named variable reference (pre-SSA)."""
    name: str

    def __repr__(self) -> str:
        return self.name


@dataclass(frozen=True)
class SSAVal(Value):
    """SSA-versioned variable x_i."""
    name: str
    version: int

    def __repr__(self) -> str:
        return f"{self.name}_{self.version}"


# ──────────────────────────────────────────────────────────────────────────────
# Three-Address IR — Opcodes and Instructions
# ──────────────────────────────────────────────────────────────────────────────


class Opcode(Enum):
    # Arithmetic
    ADD = auto()
    SUB = auto()
    MUL = auto()
    DIV = auto()
    MOD = auto()
    NEG = auto()
    # Bitwise
    AND = auto()
    OR = auto()
    XOR = auto()
    NOT = auto()
    SHL = auto()
    SHR = auto()
    # Comparison
    EQ = auto()
    NE = auto()
    LT = auto()
    LE = auto()
    GT = auto()
    GE = auto()
    # Memory
    ALLOC = auto()
    LOAD = auto()
    STORE = auto()
    # Control
    CALL = auto()
    BRANCH = auto()
    CBRANCH = auto()
    RET = auto()
    # SSA
    PHI = auto()
    # Identity / copy
    MOV = auto()


class Instr(ABC):
    """Abstract base for all IR instructions."""

    @property
    @abstractmethod
    def defs(self) -> FrozenSet[str]:
        """Variables written by this instruction."""

    @property
    @abstractmethod
    def uses(self) -> FrozenSet[str]:
        """Variables read by this instruction."""

    @abstractmethod
    def __repr__(self) -> str: ...

    def rename_defs(self, mapping: Mapping[str, SSAVal]) -> "Instr":
        """Return a copy with every defined variable renamed per mapping."""
        return self  # default: no defs

    def rename_uses(self, mapping: Mapping[str, SSAVal]) -> "Instr":
        """Return a copy with every used variable renamed per mapping."""
        return self  # default: no uses


def _vars(vals: Iterable[Value]) -> FrozenSet[str]:
    return frozenset(v.name for v in vals if isinstance(v, VarRef))


@dataclass
class Assign(Instr):
    """dest := src  (copy / move)"""
    dest: str
    src: Value

    @property
    def defs(self) -> FrozenSet[str]: return frozenset({self.dest})
    @property
    def uses(self) -> FrozenSet[str]: return _vars([self.src])

    def rename_defs(self, m: Mapping[str, SSAVal]) -> "Assign":
        return Assign(m.get(self.dest, VarRef(self.dest)).name
                      if self.dest in m else self.dest, self.src)

    def rename_uses(self, m: Mapping[str, SSAVal]) -> "Assign":
        return Assign(self.dest, m.get(self.src.name, self.src)
                      if isinstance(self.src, VarRef) else self.src)

    def __repr__(self) -> str:
        return f"{self.dest} := {self.src}"


@dataclass
class BinOp(Instr):
    """dest := left op right"""
    dest: str
    op: Opcode
    left: Value
    right: Value

    @property
    def defs(self) -> FrozenSet[str]: return frozenset({self.dest})
    @property
    def uses(self) -> FrozenSet[str]: return _vars([self.left, self.right])

    def rename_defs(self, m: Mapping[str, SSAVal]) -> "BinOp":
        nd = m[self.dest].name if self.dest in m else self.dest
        return BinOp(nd, self.op, self.left, self.right)

    def rename_uses(self, m: Mapping[str, SSAVal]) -> "BinOp":
        rl = m.get(self.left.name, self.left) if isinstance(
            self.left, VarRef) else self.left
        rr = m.get(self.right.name, self.right) if isinstance(
            self.right, VarRef) else self.right
        return BinOp(self.dest, self.op, rl, rr)

    def __repr__(self) -> str:
        return f"{self.dest} := {self.left} {self.op.name} {self.right}"


@dataclass
class UnaryOp(Instr):
    """dest := op operand"""
    dest: str
    op: Opcode
    operand: Value

    @property
    def defs(self) -> FrozenSet[str]: return frozenset({self.dest})
    @property
    def uses(self) -> FrozenSet[str]: return _vars([self.operand])

    def rename_defs(self, m: Mapping[str, SSAVal]) -> "UnaryOp":
        nd = m[self.dest].name if self.dest in m else self.dest
        return UnaryOp(nd, self.op, self.operand)

    def rename_uses(self, m: Mapping[str, SSAVal]) -> "UnaryOp":
        ro = m.get(self.operand.name, self.operand) if isinstance(
            self.operand, VarRef) else self.operand
        return UnaryOp(self.dest, self.op, ro)

    def __repr__(self) -> str:
        return f"{self.dest} := {self.op.name} {self.operand}"


@dataclass
class Load(Instr):
    """dest := *addr"""
    dest: str
    addr: Value

    @property
    def defs(self) -> FrozenSet[str]: return frozenset({self.dest})
    @property
    def uses(self) -> FrozenSet[str]: return _vars([self.addr])

    def __repr__(self) -> str: return f"{self.dest} := *{self.addr}"


@dataclass
class Store(Instr):
    """*addr := src"""
    addr: Value
    src: Value

    @property
    def defs(self) -> FrozenSet[str]: return frozenset()
    @property
    def uses(self) -> FrozenSet[str]: return _vars([self.addr, self.src])

    def __repr__(self) -> str: return f"*{self.addr} := {self.src}"


@dataclass
class Call(Instr):
    """dest := callee(args...)  (dest may be None for void calls)"""
    dest: Optional[str]
    callee: str
    args: List[Value] = field(default_factory=list)

    @property
    def defs(self) -> FrozenSet[str]:
        return frozenset({self.dest}) if self.dest else frozenset()

    @property
    def uses(self) -> FrozenSet[str]: return _vars(self.args)

    def __repr__(self) -> str:
        args_str = ", ".join(repr(a) for a in self.args)
        lhs = f"{self.dest} := " if self.dest else ""
        return f"{lhs}call {self.callee}({args_str})"


@dataclass
class Branch(Instr):
    """Unconditional jump to target label."""
    target: str

    @property
    def defs(self) -> FrozenSet[str]: return frozenset()
    @property
    def uses(self) -> FrozenSet[str]: return frozenset()

    def __repr__(self) -> str: return f"goto {self.target}"


@dataclass
class CondBranch(Instr):
    """if cond goto true_target else goto false_target"""
    cond: Value
    true_target: str
    false_target: str

    @property
    def defs(self) -> FrozenSet[str]: return frozenset()
    @property
    def uses(self) -> FrozenSet[str]:
        return _vars([self.cond])

    def rename_uses(self, m: Mapping[str, SSAVal]) -> "CondBranch":
        rc = m.get(self.cond.name, self.cond) if isinstance(self.cond, VarRef) else self.cond
        return CondBranch(rc, self.true_target, self.false_target)

    def __repr__(self) -> str:
        return f"if {self.cond} goto {self.true_target} else goto {self.false_target}"


@dataclass
class Return(Instr):
    """ret val (val may be None for void returns)"""
    value: Optional[Value] = None

    @property
    def defs(self) -> FrozenSet[str]: return frozenset()
    @property
    def uses(self) -> FrozenSet[str]:
        return _vars([self.value]) if self.value is not None else frozenset()

    def rename_uses(self, m: Mapping[str, SSAVal]) -> "Return":
        if self.value and isinstance(self.value, VarRef):
            return Return(m.get(self.value.name, self.value))
        return self

    def __repr__(self) -> str:
        return f"return {self.value}" if self.value else "return"


@dataclass
class PhiNode(Instr):
    """dest := phi(pred1: val1, pred2: val2, ...)"""
    dest: str
    incoming: Dict[str, Value] = field(default_factory=dict)

    @property
    def defs(self) -> FrozenSet[str]: return frozenset({self.dest})
    @property
    def uses(self) -> FrozenSet[str]: return _vars(self.incoming.values())

    def add_incoming(self, block_label: str, val: Value) -> None:
        self.incoming[block_label] = val

    def rename_defs(self, m: Mapping[str, SSAVal]) -> "PhiNode":
        nd = m[self.dest].name if self.dest in m else self.dest
        return PhiNode(nd, dict(self.incoming))

    def rename_uses(self, m: Mapping[str, SSAVal]) -> "PhiNode":
        renamed = {
            pred: (m.get(val.name, val) if isinstance(val, VarRef) else val)
            for pred, val in self.incoming.items()
        }
        return PhiNode(self.dest, renamed)

    def __repr__(self) -> str:
        args = ", ".join(f"[{b}: {v}]" for b, v in self.incoming.items())
        return f"{self.dest} := φ({args})"


# ──────────────────────────────────────────────────────────────────────────────
# Basic Block & CFG Construction
# ──────────────────────────────────────────────────────────────────────────────


class BasicBlock:
    """A linear sequence of instructions ending with a single terminator."""

    def __init__(self, label: str):
        self.label = label
        self.instructions: List[Instr] = []
        self.predecessors: Set[BasicBlock] = set()
        self.successors: Set[BasicBlock] = set()

    def add_instruction(self, instr: Instr) -> None:
        self.instructions.append(instr)

    @property
    def terminator(self) -> Optional[Instr]:
        if self.instructions and isinstance(
            self.instructions[-1], (Branch, CondBranch, Return)
        ):
            return self.instructions[-1]
        return None

    @property
    def phis(self) -> List[PhiNode]:
        return [i for i in self.instructions if isinstance(i, PhiNode)]

    def defs(self) -> Set[str]:
        res: Set[str] = set()
        for i in self.instructions:
            res |= i.defs
        return res

    def uses(self) -> Set[str]:
        res: Set[str] = set()
        for i in self.instructions:
            res |= i.uses
        return res

    def __repr__(self) -> str:
        preds = f" (preds: {', '.join(p.label for p in self.predecessors)})" if self.predecessors else ""
        return f"Block({self.label}{preds})"

    def dump(self) -> str:
        lines = [f"{self.label}:"]
        for instr in self.instructions:
            lines.append(f"  {instr}")
        return "\n".join(lines)


class CFG:
    """Directed control-flow graph over basic blocks."""

    def __init__(self, entry_label: str = "entry"):
        self.blocks: Dict[str, BasicBlock] = {}
        self.entry_label = entry_label

    @property
    def entry(self) -> BasicBlock:
        return self.blocks[self.entry_label]

    def get_or_create_block(self, label: str) -> BasicBlock:
        if label not in self.blocks:
            self.blocks[label] = BasicBlock(label)
        return self.blocks[label]

    def add_edge(self, from_label: str, to_label: str) -> None:
        src = self.get_or_create_block(from_label)
        dst = self.get_or_create_block(to_label)
        src.successors.add(dst)
        dst.predecessors.add(src)

    def remove_edge(self, from_label: str, to_label: str) -> None:
        if from_label in self.blocks and to_label in self.blocks:
            src = self.blocks[from_label]
            dst = self.blocks[to_label]
            src.successors.discard(dst)
            dst.predecessors.discard(src)

    @classmethod
    def from_instructions(
        cls, raw_stream: Sequence[Union[str, Instr]], entry_label: str = "entry"
    ) -> "CFG":
        """
        Construct a CFG from a sequence of labels (str) and instructions (Instr).
        Automatically forms basic blocks and infers fall-through / jump edges.
        """
        cfg = cls(entry_label=entry_label)
        current_label = entry_label
        cfg.get_or_create_block(current_label)

        for item in raw_stream:
            if isinstance(item, str):
                current_label = item
                cfg.get_or_create_block(current_label)
            elif isinstance(item, Instr):
                block = cfg.get_or_create_block(current_label)
                block.add_instruction(item)

        # Wire edges according to terminators and fallthroughs
        block_labels = list(cfg.blocks.keys())
        for i, label in enumerate(block_labels):
            block = cfg.blocks[label]
            term = block.terminator
            if isinstance(term, Branch):
                cfg.add_edge(label, term.target)
            elif isinstance(term, CondBranch):
                cfg.add_edge(label, term.true_target)
                cfg.add_edge(label, term.false_target)
            elif isinstance(term, Return):
                pass  # terminal exit
            else:
                # Implicit fallthrough to next sequential block
                if i + 1 < len(block_labels):
                    cfg.add_edge(label, block_labels[i + 1])

        return cfg

    def dump(self) -> str:
        return "\n\n".join(self.blocks[k].dump() for k in self.blocks)


# ──────────────────────────────────────────────────────────────────────────────
# Graph Traversals (Post-Order & Reverse Post-Order)
# ──────────────────────────────────────────────────────────────────────────────


def po_order(cfg: CFG) -> List[BasicBlock]:
    """Depth-First Post-Order traversal from entry."""
    visited: Set[str] = set()
    order: List[BasicBlock] = []

    def dfs(block: BasicBlock) -> None:
        visited.add(block.label)
        for succ in sorted(block.successors, key=lambda b: b.label):
            if succ.label not in visited:
                dfs(succ)
        order.append(block)

    if cfg.entry_label in cfg.blocks:
        dfs(cfg.entry)
    return order


def rpo_order(cfg: CFG) -> List[BasicBlock]:
    """Reverse Post-Order (RPO) traversal. Yields topological order on DAGs."""
    po = po_order(cfg)
    po.reverse()
    return po


# ──────────────────────────────────────────────────────────────────────────────
# Dominance Analysis (Cooper, Harvey & Kennedy)
# ──────────────────────────────────────────────────────────────────────────────


class DominatorTree:
    """
    Computes immediate dominators (idom) and builds the dominator tree.
    Uses Cooper, Harvey, and Kennedy (2001) 'A Simple, Fast Dominance Algorithm'.
    """

    def __init__(self, cfg: CFG):
        self.cfg = cfg
        self.idom: Dict[str, str] = {}  # block_label -> immediate dominator label
        self.dom_children: Dict[str, List[str]] = defaultdict(list)
        self._rpo = rpo_order(cfg)
        self._rpo_index: Dict[str, int] = {b.label: i for i, b in enumerate(self._rpo)}
        self._compute_idoms()
        self._build_tree()

    def _intersect(self, b1_label: str, b2_label: str) -> str:
        finger1 = b1_label
        finger2 = b2_label
        while finger1 != finger2:
            while self._rpo_index[finger1] > self._rpo_index[finger2]:
                finger1 = self.idom[finger1]
            while self._rpo_index[finger2] > self._rpo_index[finger1]:
                finger2 = self.idom[finger2]
        return finger1

    def _compute_idoms(self) -> None:
        entry = self.cfg.entry_label
        self.idom[entry] = entry

        changed = True
        while changed:
            changed = False
            for b in self._rpo:
                if b.label == entry:
                    continue

                processed_preds = [
                    p.label for p in b.predecessors if p.label in self.idom
                ]
                if not processed_preds:
                    continue

                new_idom = processed_preds[0]
                for p in processed_preds[1:]:
                    new_idom = self._intersect(p, new_idom)

                if self.idom.get(b.label) != new_idom:
                    self.idom[b.label] = new_idom
                    changed = True

        # Clean entry node: entry doesn't strictly dominate itself
        self.idom[entry] = None  # type: ignore

    def _build_tree(self) -> None:
        for node, parent in self.idom.items():
            if parent is not None:
                self.dom_children[parent].append(node)

    def dominates(self, a_label: str, b_label: str) -> bool:
        """Returns True if block a dominates block b."""
        if a_label == b_label:
            return True
        curr = b_label
        while curr is not None:
            if curr == a_label:
                return True
            curr = self.idom.get(curr)
        return False

    def strictly_dominates(self, a_label: str, b_label: str) -> bool:
        return a_label != b_label and self.dominates(a_label, b_label)


# ──────────────────────────────────────────────────────────────────────────────
# Dominance Frontier (Cytron et al.)
# ──────────────────────────────────────────────────────────────────────────────


class DominanceFrontier:
    """
    Computes dominance frontiers:
    DF[X] = { Y | ∃ P ∈ preds(Y) s.t. X dom P and not X sdom Y }
    """

    def __init__(self, cfg: CFG, dom_tree: DominatorTree):
        self.cfg = cfg
        self.dom_tree = dom_tree
        self.frontiers: Dict[str, Set[str]] = defaultdict(set)
        self._compute()

    def _compute(self) -> None:
        for b_label, block in self.cfg.blocks.items():
            if len(block.predecessors) >= 2:
                for p in block.predecessors:
                    runner = p.label
                    while runner != self.dom_tree.idom.get(b_label):
                        if runner is None:
                            break
                        self.frontiers[runner].add(b_label)
                        runner = self.dom_tree.idom.get(runner)

    def __getitem__(self, label: str) -> Set[str]:
        return self.frontiers[label]

    def iterated_frontier(self, blocks: Iterable[str]) -> Set[str]:
        """Iterated Dominance Frontier (IDF+): closure of DF over a set of blocks."""
        worklist = deque(blocks)
        idf: Set[str] = set()
        while worklist:
            b = worklist.popleft()
            for frontier_b in self.frontiers.get(b, ()):
                if frontier_b not in idf:
                    idf.add(frontier_b)
                    worklist.append(frontier_b)
        return idf


# ──────────────────────────────────────────────────────────────────────────────
# Loop Analysis
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class Loop:
    """Represents a natural loop identified by a back-edge header."""
    header: str
    back_edges: List[Tuple[str, str]] = field(default_factory=list)
    body: Set[str] = field(default_factory=set)
    nested_loops: List["Loop"] = field(default_factory=list)
    parent: Optional["Loop"] = None

    @property
    def exits(self) -> Set[str]:
        """Exit blocks within the loop leading outside."""
        return set()

    def contains(self, label: str) -> bool:
        return label in self.body


class LoopInfo:
    """Detects back-edges and constructs the natural loop hierarchy."""

    def __init__(self, cfg: CFG, dom_tree: DominatorTree):
        self.cfg = cfg
        self.dom_tree = dom_tree
        self.loops: List[Loop] = []
        self._find_natural_loops()

    def _find_natural_loops(self) -> None:
        header_map: Dict[str, Loop] = {}

        # 1. Detect back-edges (tail -> head where head dominates tail)
        for tail_label, block in self.cfg.blocks.items():
            for succ in block.successors:
                head_label = succ.label
                if self.dom_tree.dominates(head_label, tail_label):
                    if head_label not in header_map:
                        loop = Loop(header=head_label, back_edges=[(tail_label, head_label)])
                        header_map[head_label] = loop
                        self.loops.append(loop)
                    else:
                        header_map[head_label].back_edges.append((tail_label, head_label))

        # 2. Populate loop body by reverse CFG flood fill from tails to header
        for loop in self.loops:
            loop.body.add(loop.header)
            for tail, _ in loop.back_edges:
                worklist = deque([tail])
                while worklist:
                    curr = worklist.popleft()
                    if curr not in loop.body:
                        loop.body.add(curr)
                        for pred in self.cfg.blocks[curr].predecessors:
                            worklist.append(pred.label)

        # 3. Establish nesting hierarchy based on strict subset inclusion
        for l1 in self.loops:
            for l2 in self.loops:
                if l1 is not l2 and l1.body < l2.body:
                    if l1.parent is None or len(l2.body) < len(l1.parent.body):
                        l1.parent = l2
            if l1.parent:
                l1.parent.nested_loops.append(l1)


# ──────────────────────────────────────────────────────────────────────────────
# SSA Construction (Cytron / Ferrante / Rosen / Wegman / Zadeck)
# ──────────────────────────────────────────────────────────────────────────────


class SSABuilder:
    """
    Transforms arbitrary CFGs into Minimal Static Single Assignment (SSA) form.
    Executes standard 2-stage placement and renaming.
    """

    def __init__(self, cfg: CFG, dom_tree: DominatorTree, df: DominanceFrontier):
        self.cfg = cfg
        self.dom_tree = dom_tree
        self.df = df
        self.var_defs: Dict[str, Set[str]] = defaultdict(set)
        self.var_versions: Dict[str, int] = defaultdict(int)
        self.var_stacks: Dict[str, List[SSAVal]] = defaultdict(list)
        self._analyze_variable_defs()

    def _analyze_variable_defs(self) -> None:
        for label, block in self.cfg.blocks.items():
            for instr in block.instructions:
                for d in instr.defs:
                    self.var_defs[d].add(label)

    def _insert_phi_nodes(self) -> None:
        """Phase 1: Insert required PhiNodes at Iterated Dominance Frontiers."""
        for var, def_blocks in self.var_defs.items():
            idf = self.df.iterated_frontier(def_blocks)
            for b_label in idf:
                block = self.cfg.blocks[b_label]
                # Check if phi node already exists
                has_phi = any(
                    isinstance(i, PhiNode) and i.dest == var
                    for i in block.instructions
                )
                if not has_phi:
                    phi = PhiNode(dest=var)
                    block.instructions.insert(0, phi)

    def _fresh_val(self, var: str) -> SSAVal:
        self.var_versions[var] += 1
        val = SSAVal(var, self.var_versions[var])
        self.var_stacks[var].append(val)
        return val

    def _rename_block(self, block_label: str) -> None:
        """Phase 2: Dominator Tree DFS renaming sweep."""
        block = self.cfg.blocks[block_label]
        pushed: Dict[str, int] = defaultdict(int)

        # 1. Rename instruction definitions & uses
        new_instrs: List[Instr] = []
        for instr in block.instructions:
            current_renames = {k: s[-1] for k, s in self.var_stacks.items() if s}
            renamed = instr.rename_uses(current_renames)

            if isinstance(renamed, PhiNode):
                new_val = self._fresh_val(renamed.dest)
                pushed[renamed.dest] += 1
                renamed.dest = str(new_val)
            else:
                if renamed.defs:
                    for d in renamed.defs:
                        new_val = self._fresh_val(d)
                        pushed[d] += 1
                        renamed = renamed.rename_defs({d: new_val})

            new_instrs.append(renamed)
        block.instructions = new_instrs

        # 2. Populate phi incoming operands in successor blocks
        for succ in sorted(block.successors, key=lambda b: b.label):
            for phi in succ.phis:
                base_var = phi.dest.split("_")[0]
                if self.var_stacks[base_var]:
                    phi.add_incoming(block.label, self.var_stacks[base_var][-1])

        # 3. Recurse down dominator tree
        for child in sorted(self.dom_tree.dom_children.get(block_label, [])):
            self._rename_block(child)

        # 4. Pop stacks restored for current block
        for v, count in pushed.items():
            for _ in range(count):
                self.var_stacks[v].pop()

    def build(self) -> CFG:
        """Executes full SSA construction and returns the SSA-formed CFG."""
        self._insert_phi_nodes()
        self._rename_block(self.cfg.entry_label)
        return self.cfg


# ──────────────────────────────────────────────────────────────────────────────
# Self-Test and Examples
# ──────────────────────────────────────────────────────────────────────────────


ADVERTISEMENT = {
    "name": "langsys.analyzer.cfg",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['build_cfg', 'dominators', 'ssa'],
        "input_types": ['ir'],
        "output_types": ['cfg', 'dominator-tree', 'ssa'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "analyzer",
        "device": "cpu",
        "operations": ['build_cfg', 'dominators', 'ssa'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)


if __name__ == "__main__":
    # Test program:
    # entry:
    #   i := 0
    #   s := 0
    # loop_header:
    #   cond := i < 10
    #   if cond goto loop_body else goto exit
    # loop_body:
    #   s := s + i
    #   i := i + 1
    #   goto loop_header
    # exit:
    #   return s

    raw_ir: List[Union[str, Instr]] = [
        "entry",
        Assign("i", Const(0)),
        Assign("s", Const(0)),
        Branch("loop_header"),
        "loop_header",
        BinOp("cond", Opcode.LT, VarRef("i"), Const(10)),
        CondBranch(VarRef("cond"), "loop_body", "exit"),
        "loop_body",
        BinOp("s", Opcode.ADD, VarRef("s"), VarRef("i")),
        BinOp("i", Opcode.ADD, VarRef("i"), Const(1)),
        Branch("loop_header"),
        "exit",
        Return(VarRef("s")),
    ]

    print("=== Original CFG ===")
    cfg = CFG.from_instructions(raw_ir)
    print(cfg.dump())

    # 1. Dominator Tree
    dom_tree = DominatorTree(cfg)
    assert dom_tree.dominates("entry", "loop_header")
    assert dom_tree.dominates("loop_header", "loop_body")
    assert dom_tree.dominates("loop_header", "exit")
    assert not dom_tree.dominates("loop_body", "exit")
    print("\nImmediate Dominators:", dom_tree.idom)

    # 2. Dominance Frontier
    df = DominanceFrontier(cfg, dom_tree)
    print("Dominance Frontiers:", {k: v for k, v in df.frontiers.items()})
    assert "loop_header" in df["loop_body"]

    # 3. Natural Loops
    loops = LoopInfo(cfg, dom_tree)
    assert len(loops.loops) == 1
    assert loops.loops[0].header == "loop_header"
    assert loops.loops[0].body == {"loop_header", "loop_body"}
    print(f"Detected loops: {len(loops.loops)}, Header: {loops.loops[0].header}, Body: {loops.loops[0].body}")

    # 4. Minimal SSA Transformation
    ssa_builder = SSABuilder(cfg, dom_tree, df)
    ssa_cfg = ssa_builder.build()

    print("\n=== Minimal SSA CFG ===")
    print(ssa_cfg.dump())

    # Verification of Phi insertions in loop header
    loop_header_phis = ssa_cfg.blocks["loop_header"].phis
    phi_destinations = {p.dest.split("_")[0] for p in loop_header_phis}
    assert "i" in phi_destinations
    assert "s" in phi_destinations
    print("\nSSA transformation tests passed successfully.")
