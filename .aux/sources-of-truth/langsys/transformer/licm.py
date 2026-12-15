"""
licm.py
=======
Loop-Invariant Code Motion (LICM) transformer kernel.

``transformer/licm.py``

Concerns
--------
  * Detects natural loops via DFS back-edge analysis and reverse-reachability.
  * Builds a loop nesting forest and processes inner loops before outer ones
    so invariant values promoted from an inner loop become available candidates
    for the enclosing loop in the same pass.
  * Computes SSA-precise invariance: an SSA definition is loop-invariant iff
    every operand it reads is either a constant, defined outside the loop, or
    is itself (recursively) loop-invariant.
  * Applies a two-tier hoisting safety model:
      SAFE     — instruction dominates all loop exits; hoist unconditionally.
      SPECULATE — instruction is side-effect-free and may not dominate all exits;
                  hoist only when the caller enables speculation.
  * Synthesizes a loop pre-header block when none exists, splitting every
    incoming non-back-edge predecessor edge cleanly.
  * Reports per-loop and aggregate statistics in an ``LICMReport``.

Integration
-----------
  Feeds from:
    analyzer/cfg.py           — BasicBlock / 3-address IR duck interface
    transformer/inline.py     — shared BasicBlock / FunctionIR / rename helpers
  Feeds into:
    transformer/strength_reduction.py — induction variables are now exposed
    validator/flow_validator.py       — pre-header blocks must satisfy CFG
                                        invariants before further validation
"""

from __future__ import annotations

import itertools
from abc import ABC, abstractmethod
from collections import defaultdict, deque
from dataclasses import dataclass, field
from typing import (
    Any, Callable, Dict, FrozenSet, Iterable,
    Iterator, List, Optional, Set, Tuple,
)

__all__ = [
    # Loop representation
    "NaturalLoop",
    "LoopForest",
    # Analysis
    "LoopDetector",
    "DominatorTree",
    "InvariantAnalyzer",
    # Hoisting policy
    "SideEffectPolicy",
    "ConservativePolicy",
    "PureArithmeticPolicy",
    # Core transformer
    "PreHeaderBuilder",
    "LICMPass",
    # Diagnostics
    "HoistRecord",
    "LICMReport",
]


# ──────────────────────────────────────────────────────────────────────────────
# IR duck interface (mirrors transformer/inline.py)
#
# The LICM kernel expects the same BasicBlock / FunctionIR protocol defined in
# inline.py.  Import them from there in real usage; they are re-declared here
# for standalone readability.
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

    def rpo(self) -> List[str]:
        """Reverse post-order traversal labels (entry first)."""
        visited: Set[str] = set()
        post: List[str] = []

        def dfs(label: str) -> None:
            if label in visited or label not in self.blocks:
                return
            visited.add(label)
            for s in self.blocks[label].successors:
                dfs(s)
            post.append(label)

        dfs(self.entry)
        return list(reversed(post))


# ──────────────────────────────────────────────────────────────────────────────
# Instruction helpers
# ──────────────────────────────────────────────────────────────────────────────


def instr_def(instr: Dict[str, Any]) -> Optional[str]:
    return instr.get("dest")


def instr_uses(instr: Dict[str, Any]) -> List[str]:
    uses: List[str] = []
    for key in ("src1", "src2", "src", "cond"):
        v = instr.get(key)
        if isinstance(v, str):
            uses.append(v)
    uses.extend(a for a in instr.get("args", []) if isinstance(a, str))
    for v in instr.get("phi_srcs", {}).values():
        if isinstance(v, str):
            uses.append(v)
    return uses


def is_const(val: str) -> bool:
    """
    Cheap syntactic constant check for SSA names.
    Extend to match your IR's literal representation (e.g. ``#42``, ``$true``).
    """
    if not val:
        return False
    if val.startswith(("#", "$", "%c_")):
        return True
    try:
        float(val)
        return True
    except ValueError:
        return False


# ──────────────────────────────────────────────────────────────────────────────
# Dominator tree  (Cooper / Harvey / Kennedy iterative algorithm)
#
# A self-contained implementation so this kernel has no hard dependency on
# analyzer/cfg.py at import time.  Callers with a pre-computed domtree may
# supply it directly via ``DominatorTree.from_idom_map()``.
# ──────────────────────────────────────────────────────────────────────────────


class DominatorTree:
    """
    Immutable dominator tree for a single function.

    ``idom[b]``  — immediate dominator of ``b`` (``None`` for the entry block).
    """

    def __init__(self, idom: Dict[str, Optional[str]]) -> None:
        self._idom = idom
        # Build children map
        self._children: Dict[str, List[str]] = defaultdict(list)
        for node, parent in idom.items():
            if parent is not None:
                self._children[parent].append(node)

    @classmethod
    def build(cls, fn: FunctionIR) -> "DominatorTree":
        """Run the iterative dataflow algorithm on ``fn``."""
        rpo = fn.rpo()
        if not rpo:
            return cls({})
        entry = rpo[0]
        rpo_index = {lbl: i for i, lbl in enumerate(rpo)}

        idom: Dict[str, Optional[str]] = {entry: None}

        def intersect(b1: str, b2: str) -> str:
            while b1 != b2:
                while rpo_index.get(b1, -1) > rpo_index.get(b2, -1):
                    p = idom.get(b1)
                    if p is None:
                        break
                    b1 = p
                while rpo_index.get(b2, -1) > rpo_index.get(b1, -1):
                    p = idom.get(b2)
                    if p is None:
                        break
                    b2 = p
            return b1

        changed = True
        while changed:
            changed = False
            for b in rpo[1:]:
                block = fn.blocks.get(b)
                if block is None:
                    continue
                processed_preds = [p for p in block.predecessors if p in idom]
                if not processed_preds:
                    continue
                new_idom = processed_preds[0]
                for p in processed_preds[1:]:
                    new_idom = intersect(p, new_idom)
                if idom.get(b) != new_idom:
                    idom[b] = new_idom
                    changed = True

        return cls(idom)

    @classmethod
    def from_idom_map(cls, idom: Dict[str, Optional[str]]) -> "DominatorTree":
        return cls(idom)

    def idom(self, b: str) -> Optional[str]:
        return self._idom.get(b)

    def dominates(self, a: str, b: str) -> bool:
        """Return True iff ``a`` dominates ``b``."""
        if a == b:
            return True
        cur: Optional[str] = b
        while cur is not None:
            cur = self._idom.get(cur)
            if cur == a:
                return True
        return False

    def children(self, b: str) -> List[str]:
        return list(self._children.get(b, []))


# ──────────────────────────────────────────────────────────────────────────────
# Natural loop representation
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class NaturalLoop:
    """
    A single natural loop identified by its header block.

    ``body``        — set of all basic block labels that belong to this loop,
                      including the header.
    ``back_edges``  — list of (tail, header) pairs that define this loop.
    ``exits``       — list of (body_block, outside_block) pairs; every edge
                      leaving the loop body.
    ``pre_header``  — label of the pre-header block (created on demand by
                      ``PreHeaderBuilder``).
    ``depth``       — nesting depth (1 for outermost).
    ``parent``      — header label of the immediately enclosing loop, or None.
    ``children``    — headers of loops directly nested inside this one.
    """
    header: str
    body: Set[str] = field(default_factory=set)
    back_edges: List[Tuple[str, str]] = field(default_factory=list)
    exits: List[Tuple[str, str]] = field(default_factory=list)
    pre_header: Optional[str] = None
    depth: int = 1
    parent: Optional[str] = None
    children: List[str] = field(default_factory=list)

    def contains(self, label: str) -> bool:
        return label in self.body

    def __repr__(self) -> str:
        return (
            f"NaturalLoop(header={self.header!r}, depth={self.depth}, "
            f"body_size={len(self.body)}, exits={len(self.exits)})"
        )


@dataclass
class LoopForest:
    """
    A forest of ``Natura
lLoop`` objects for a single function, arranged by nesting.

    Yielding loops in ``post_order()`` visits innermost loops before enclosing
    outer ones, which is the required traversal order for LICM.
    """
    loops: Dict[str, NaturalLoop] = field(default_factory=dict)
    roots: List[str] = field(default_factory=list)

    def post_order(self) -> List[NaturalLoop]:
        """Innermost loops first (leaves -> roots)."""
        visited: Set[str] = set()
        order: List[NaturalLoop] = []

        def dfs(header: str) -> None:
            if header in visited or header not in self.loops:
                return
            visited.add(header)
            loop = self.loops[header]
            for child_hdr in loop.children:
                dfs(child_hdr)
            order.append(loop)

        for root in self.roots:
            dfs(root)
        return order

    def pre_order(self) -> List[NaturalLoop]:
        """Outermost loops first (roots -> leaves)."""
        visited: Set[str] = set()
        order: List[NaturalLoop] = []

        def dfs(header: str) -> None:
            if header in visited or header not in self.loops:
                return
            visited.add(header)
            loop = self.loops[header]
            order.append(loop)
            for child_hdr in loop.children:
                dfs(child_hdr)

        for root in self.roots:
            dfs(root)
        return order


# ──────────────────────────────────────────────────────────────────────────────
# Loop detection
# ──────────────────────────────────────────────────────────────────────────────


class LoopDetector:
    """
    Identifies all natural loops in a ``FunctionIR`` given its dominator tree.

    Algorithm:
      1. An edge (u -> v) is a back-edge iff v dominates u.
      2. For each back-edge (tail, header), the loop body is found via reverse
         DFS from tail up to header: {header} U {x | x can reach tail without
         going through header}.
      3. Multiple back-edges to the same header are merged into one NaturalLoop.
      4. Exit edges (src in body, dst not in body) are gathered.
      5. Nesting hierarchy is resolved via strict subset checks on loop bodies.
    """

    @classmethod
    def detect(cls, fn: FunctionIR, dom: DominatorTree) -> LoopForest:
        forest = LoopForest()
        back_edges: List[Tuple[str, str]] = []

        # Step 1: Find all back-edges
        for u_lbl, block in fn.blocks.items():
            for v_lbl in block.successors:
                if dom.dominates(v_lbl, u_lbl):
                    back_edges.append((u_lbl, v_lbl))

        if not back_edges:
            return forest

        # Step 2 & 3: Group by header and build loop bodies
        header_to_tails: Dict[str, List[str]] = defaultdict(list)
        for tail, header in back_edges:
            header_to_tails[header].append(tail)

        for header, tails in header_to_tails.items():
            body: Set[str] = {header}
            worklist: deque[str] = deque()

            for t in tails:
                if t not in body:
                    body.add(t)
                    worklist.append(t)

            while worklist:
                node = worklist.popleft()
                node_bb = fn.blocks.get(node)
                if not node_bb:
                    continue
                for pred in node_bb.predecessors:
                    if pred not in body:
                        body.add(pred)
                        worklist.append(pred)

            # Step 4: Find exits
            exits: List[Tuple[str, str]] = []
            for b_lbl in body:
                b_bb = fn.blocks.get(b_lbl)
                if not b_bb:
                    continue
                for succ in b_bb.successors:
                    if succ not in body:
                        exits.append((b_lbl, succ))

            loop = NaturalLoop(
                header=header,
                body=body,
                back_edges=[(t, header) for t in tails],
                exits=exits,
            )
            forest.loops[header] = loop

        # Step 5: Compute nesting hierarchy
        cls._build_hierarchy(forest)
        return forest

    @staticmethod
    def _build_hierarchy(forest: LoopForest) -> None:
        loop_list = list(forest.loops.values())

        # For every loop, find its immediately enclosing parent
        for l1 in loop_list:
            smallest_enclosing: Optional[NaturalLoop] = None
            for l2 in loop_list:
                if l1.header == l2.header:
                    continue
                # l2 encloses l1 if l1.body is a strict subset of l2.body
                if l1.body < l2.body:
                    if (
                        smallest_enclosing is None
                        or len(l2.body) < len(smallest_enclosing.body)
                    ):
                        smallest_enclosing = l2

            if smallest_enclosing is not None:
                l1.parent = smallest_enclosing.header
                smallest_enclosing.children.append(l1.header)
            else:
                forest.roots.append(l1.header)

        # Assign nesting depths
        def set_depth(hdr: str, d: int) -> None:
            lp = forest.loops[hdr]
            lp.depth = d
            for ch in lp.children:
                set_depth(ch, d + 1)

        for root_hdr in forest.roots:
            set_depth(root_hdr, 1)


# ──────────────────────────────────────────────────────────────────────────────
# Side-effect and safety policies
# ──────────────────────────────────────────────────────────────────────────────


class SideEffectPolicy(ABC):
    """Determines whether an instruction may produce side-effects or trap."""

    @abstractmethod
    def is_safe_to_speculate(self, instr: Dict[str, Any]) -> bool:
        """Return True if executing the instruction cannot crash, trap, or write state."""
        ...

    @abstractmethod
    def has_side_effects(self, instr: Dict[str, Any]) -> bool:
        """Return True if the instruction alters memory, I/O, or global state."""
        ...


class ConservativePolicy(SideEffectPolicy):
    """Only basic pure arithmetic/bitwise ops are safe to hoist speculatively."""

    SAFE_OPS: FrozenSet[str] = frozenset({
        "add", "sub", "mul", "neg", "and", "or", "xor", "not",
        "shl", "shr", "sar", "eq", "ne", "lt", "le", "gt", "ge",
        "mov", "copy", "const",
    })

    SIDE_EFFECT_OPS: FrozenSet[str] = frozenset({
        "store", "call", "invoke", "syscall", "fence", "atomic_rmw", "free",
    })

    def is_safe_to_speculate(self, instr: Dict[str, Any]) -> bool:
        op = instr.get("op", "")
        # Division/modulo can divide-by-zero; unsafe unless operands checked
        return op in self.SAFE_OPS

    def has_side_effects(self, instr: Dict[str, Any]) -> bool:
        op = instr.get("op", "")
        return op in self.SIDE_EFFECT_OPS or op.startswith("store_")


class PureArithmeticPolicy(ConservativePolicy):
    """Permits speculation on div/mod if the denominator is known non-zero constant."""

    def is_safe_to_speculate(self, instr: Dict[str, Any]) -> bool:
        op = instr.get("op", "")
        if op in self.SAFE_OPS:
            return True
        if op in ("div", "mod", "sdiv", "udiv", "srem", "urem"):
            src2 = instr.get("src2")
            if isinstance(src2, str) and is_const(src2):
                try:
                    denom = float(src2.lstrip("#$%c_"))
                    return denom != 0.0
                except ValueError:
                    return False
        return False


# ──────────────────────────────────────────────────────────────────────────────
# Pre-header synthesis
# ──────────────────────────────────────────────────────────────────────────────


class PreHeaderBuilder:
    """
    Ensures a single landing pad (pre-header) exists before the loop header.

    If the loop header already has exactly one predecessor from outside the
    loop, that predecessor acts as the pre-header. Otherwise, a new BasicBlock
    is synthesized, and all non-back-edge predecessors to the header are
    redirected into the new pre-header block.
    """

    @staticmethod
    def ensure_pre_header(
        fn: FunctionIR,
        loop: NaturalLoop,
        name_counter: itertools.count,
    ) -> str:
        if loop.pre_header and loop.pre_header in fn.blocks:
            return loop.pre_header

        header_bb = fn.blocks[loop.header]
        back_tails = {t for t, _ in loop.back_edges}
        outside_preds = [p for p in header_bb.predecessors if p not in back_tails]

        # Case 1: Exactly one outside predecessor and it jumps straight to header
        if len(outside_preds) == 1:
            candidate_label = outside_preds[0]
            candidate_bb = fn.blocks[candidate_label]
            if candidate_bb.successors == [loop.header]:
                loop.pre_header = candidate_label
                return candidate_label

        # Case 2: Synthesize a dedicated pre-header block
        ph_label = f"__licm_preheader_{loop.header}_{next(name_counter)}"
        ph_bb = BasicBlock(
            label=ph_label,
            instructions=[],
            terminator={"op": "jump", "target": loop.header},
            predecessors=list(outside_preds),
            successors=[loop.header],
        )

        # Rewire outside predecessors to point to ph_label instead of header
        for p_lbl in outside_preds:
            p_bb = fn.blocks[p_lbl]
            # Update successor lists
            p_bb.successors = [
                ph_label if s == loop.header else s for s in p_bb.successors
            ]
            # Update jump/branch terminator
            if p_bb.terminator:
                t = p_bb.terminator
                if t.get("op") == "jump" and t.get("target") == loop.header:
                    t["target"] = ph_label
                elif t.get("op") == "branch":
                    if t.get("true_target") == loop.header:
                        t["true_target"] = ph_label
                    if t.get("false_target") == loop.header:
                        t["false_target"] = ph_label

        # Update header predecessors
        header_bb.predecessors = [
            p for p in header_bb.predecessors if p in back_tails
        ] + [ph_label]

        # Update phi nodes in header to reflect the redirected incoming blocks
        for instr in header_bb.instructions:
            if instr.get("op") == "phi" and "phi_srcs" in instr:
                phi_srcs: Dict[str, str] = instr["phi_srcs"]
                outside_vals = {
                    src_val
                    for src_blk, src_val in list(phi_srcs.items())
                    if src_blk in outside_preds
                }
                # Remove individual outside predecessor keys
                for op_lbl in outside_preds:
                    phi_srcs.pop(op_lbl, None)

                # If outside incoming values converge to one, map from pre-header
                if len(outside_vals) == 1:
                    phi_srcs[ph_label] = next(iter(outside_vals))
                elif len(outside_vals) > 1:
                    # Intermediate phi required inside the pre-header
                    inter_var = f"{instr['dest']}__ph_merge"
                    ph_phi = {
                        "op": "phi",
                        "dest": inter_var,
                        "phi_srcs": {
                            op_lbl: instr["phi_srcs"].get(op_lbl, inter_var)
                            for op_lbl in outside_preds
                        },
                    }
                    ph_bb.instructions.append(ph_phi)
                    phi_srcs[ph_label] = inter_var

        fn.blocks[ph_label] = ph_bb
        loop.pre_header = ph_label
        return ph_label


# ──────────────────────────────────────────────────────────────────────────────
# Invariance analysis
# ──────────────────────────────────────────────────────────────────────────────


class InvariantAnalyzer:
    """
    Computes the set of loop-invariant SSA variables and instructions in a loop.

    An instruction definition is loop-invariant if:
      - It is not a phi node inside the loop header.
      - It has no unhoistable side effects.
      - Every variable operand it reads is either:
          (a) A constant literal.
          (b) Defined outside the loop body.
          (c) Already identified as loop-invariant within this loop.
    """

    @staticmethod
    def find_invariants(
        fn: FunctionIR,
        loop: NaturalLoop,
        policy: SideEffectPolicy,
    ) -> List[Tuple[str, int, Dict[str, Any]]]:
        """
        Returns list of (block_label, original_index, instruction) in dependency order.
        """
        def_to_block: Dict[str, str] = {}
        for b_lbl in loop.body:
            bb = fn.blocks.get(b_lbl)
            if not bb:
                continue
            for instr in bb.instructions:
                d = instr_def(instr)
                if d:
                    def_to_block[d] = b_lbl

        invariant_defs: Set[str] = set()
        candidate_list: List[Tuple[str, int, Dict[str, Any]]] = []

        changed = True
        while changed:
            changed = False
            for b_lbl in loop.body:
                bb = fn.blocks.get(b_lbl)
                if not bb:
                    continue
                for idx, instr in enumerate(bb.instructions):
                    d = instr_def(instr)
                    if not d or d in invariant_defs:
                        continue
                    if instr.get("op") == "phi":
                        continue
                    if policy.has_side_effects(instr):
                        continue

                    # Check all uses
                    uses = instr_uses(instr)
                    all_uses_invariant = True
                    for u in uses:
                        if is_const(u):
                            continue
                        if u not in def_to_block:
                            # Defined outside loop (or function parameter)
                            continue
                        if u in invariant_defs:
                            continue
                        all_uses_invariant = False
                        break

                    if all_uses_invariant:
                        invariant_defs.add(d)
                        candidate_list.append((b_lbl, idx, instr))
                        changed = True

        return candidate_list


# ──────────────────────────────────────────────────────────────────────────────
# Diagnostics & Reports
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class HoistRecord:
    function: str
    loop_header: str
    target_preheader: str
    var_dest: str
    op: str
    speculative: bool

    def __str__(self) -> str:
        spec_flag = " [SPECULATIVE]" if self.speculative else ""
        return (
            f"Hoisted {self.dest_str()} (op: {self.op}) to pre-header "
            f"'{self.target_preheader}' in '{self.function}' (loop: {self.loop_header}){spec_flag}"
        )

    def dest_str(self) -> str:
        return f"%{self.var_dest}" if self.var_dest else "<side-effect-free>"


@dataclass
class LICMReport:
    hoisted_count: int = 0
    loops_processed: int = 0
    preheaders_created: int = 0
    records: List[HoistRecord] = field(default_factory=list)


# ──────────────────────────────────────────────────────────────────────────────
# Main LICM Pass driver
# ──────────────────────────────────────────────────────────────────────────────


class LICMPass:
    """
    Orchestrates loop detection, invariance analysis, safety validation,
    and hoisting transformations across one or all functions.
    """

    def __init__(
        self,
        policy: Optional[SideEffectPolicy] = None,
        allow_speculation: bool = True,
    ) -> None:
        self.policy = policy or PureArithmeticPolicy()
        self.allow_speculation = allow_speculation
        self._name_counter = itertools.count(1)

    def run_on_function(self, fn: FunctionIR) -> LICMReport:
        report = LICMReport()
        dom = DominatorTree.build(fn)
        forest = LoopDetector.detect(fn, dom)

        if not forest.loops:
            return report

        # Process innermost loops first (post-order traversal)
        for loop in forest.post_order():
            report.loops_processed += 1
            self._process_loop(fn, loop, dom, report)

        return report

    def run_on_module(self, functions: Iterable[FunctionIR]) -> LICMReport:
        aggregate = LICMReport()
        for fn in functions:
            fn_report = self.run_on_function(fn)
            aggregate.hoisted_count += fn_report.hoisted_count
            aggregate.loops_processed += fn_report.loops_processed
            aggregate.preheaders_created += fn_report.preheaders_created
            aggregate.records.extend(fn_report.records)
        return aggregate

    def _process_loop(
        self,
        fn: FunctionIR,
        loop: NaturalLoop,
        dom: DominatorTree,
        report: LICMReport,
    ) -> None:
        invariants = InvariantAnalyzer.find_invariants(fn, loop, self.policy)
        if not invariants:
            return

        # Filter candidates based on safety and dominance
        to_hoist: List[Tuple[str, Dict[str, Any], bool]] = []
        exit_blocks = [exit_pair[0] for exit_pair in loop.exits]

        for b_lbl, _, instr in invariants:
            dest = instr_def(instr)
            if not dest:
                continue

            # Check if block dominates all loop exits
            dominates_all_exits = all(
                dom.dominates(b_lbl, exit_b) for exit_b in exit_blocks
            )

            is_spec = False
            if dominates_all_exits:
                is_safe = True
            elif self.allow_speculation and self.policy.is_safe_to_speculate(instr):
                is_safe = True
                is_spec = True
            else:
                is_safe = False

            if is_safe:
                to_hoist.append((b_lbl, instr, is_spec))

        if not to_hoist:
            return

        # Ensure pre-header exists
        preheader_label = PreHeaderBuilder.ensure_pre_header(
            fn, loop, self._name_counter
        )
        preheader_bb = fn.blocks[preheader_label]

        # Execute instruction movement
        for orig_blk_lbl, instr, is_spec in to_hoist:
            orig_bb = fn.blocks[orig_blk_lbl]
            if instr in orig_bb.instructions:
                orig_bb.instructions.remove(instr)
                preheader_bb.instructions.append(instr)

                dest_name = instr_def(instr) or ""
                report.hoisted_count += 1
                report.records.append(
                    HoistRecord(
                        function=fn.name,
                        loop_header=loop.header,
                        target_preheader=preheader_label,
                        var_dest=dest_name,
                        op=instr.get("op", "<unknown>"),
                        speculative=is_spec,
                    )
                )

ADVERTISEMENT = {
    "name": "langsys.transformer.licm",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['hoist_invariants', 'licm'],
        "input_types": ['cfg', 'loop-forest'],
        "output_types": ['cfg'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "transformer",
        "device": "cpu",
        "operations": ['hoist_invariants', 'licm'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)


