"""
inline.py
=========
Function inlining transformer kernel.

``transformer/inline.py``

Concerns
--------
  * Discovers call sites in 3-address IR, decides eligibility via a pluggable
    policy, then splices the callee body directly into the caller CFG.
  * Alpha-renames every SSA temporary in the callee clone to avoid collisions.
  * Splits the call-site block, wires cloned entry/exit edges, and inserts a
    phi node at the post-call join block when the callee has multiple return
    paths.
  * Builds a whole-program call graph with Tarjan SCC detection so the policy
    can reject (or limit) recursive and mutually-recursive inlining.
  * Exposes a fixpoint driver that runs rounds until no more sites are eligible
    or a round limit is reached.

Integration
-----------
  Feeds from:
    analyzer/cfg.py       — BasicBlock / 3-address IR duck interface
    analyzer/type_inference.py — optional: type env for type-directed
                                  heuristics (e.g. monomorphic call detection)
  Feeds into:
    transformer/devirt.py — inlining exposes devirt opportunities
    analyzer/cfg.py       — rebuilt CFG is valid input for further analysis
    validator/flow_validator.py — post-inline SSA dominance / reachability
"""

from __future__ import annotations

from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from typing import (
    Any, Callable, Dict, Iterable,
    Iterator, List, Optional, Set, Tuple,
)

__all__ = [
    # IR representation
    "BasicBlock",
    "FunctionIR",
    # Call site
    "CallSite",
    # Policy
    "InlinePolicy",
    "SizePolicy",
    "InlineAlways",
    "InlineNever",
    "RecursionGuardPolicy",
    "CompositePolicy",
    # Call graph
    "CallGraphEdge",
    "CallGraphNode",
    "CallGraph",
    "CallGraphBuilder",
    # Core transformer
    "InlineCloner",
    "FunctionInliner",
    # Diagnostics
    "InlineDiagnostic",
    "InlineReport",
]


# ──────────────────────────────────────────────────────────────────────────────
# Minimal IR representation
#
# These classes define the duck interface the inliner expects.  Callers using
# the analyzer/cfg.py BasicBlock / CFG objects can either:
#   (a) adapt those objects to match this interface, or
#   (b) convert via the `FunctionIR.from_cfg(cfg)` helper below.
#
# Instruction dict schema (3-address):
#   {op, dest?, src1?, src2?, args?: List[str]}
# Phi instructions:
#   {op: 'phi', dest, phi_srcs: {block_label: var}}
# Call instructions:
#   {op: 'call', dest?: str, fn: str, args: List[str]}
# Terminators:
#   {op: 'jump',   target: str}
#   {op: 'branch', cond: str, true_target: str, false_target: str}
#   {op: 'return', value?: str}
# ──────────────────────────────────────────────────────────────────────────────


@dataclass
class BasicBlock:
    label: str
    instructions: List[Dict[str, Any]] = field(default_factory=list)
    terminator: Optional[Dict[str, Any]] = None
    predecessors: List[str] = field(default_factory=list)
    successors: List[str] = field(default_factory=list)

    def instruction_count(self) -> int:
        """Non-phi instruction count, used for size heuristics."""
        return sum(1 for i in self.instructions if i.get("op") != "phi")


@dataclass
class FunctionIR:
    name: str
    params: List[str]
    blocks: Dict[str, BasicBlock]
    entry: str

    def instruction_count(self) -> int:
        return sum(b.instruction_count() for b in self.blocks.values())

    def call_sites(self) -> Iterator["CallSite"]:
        """Yield every call site across all blocks in definition order."""
        for block in self.blocks.values():
            for idx, instr in enumerate(block.instructions):
                if instr.get("op") == "call":
                    yield CallSite(
                        caller=self.name,
                        block_label=block.label,
                        instr_index=idx,
                        callee_name=instr["fn"],
                        dest=instr.get("dest"),
                        args=list(instr.get("args", [])),
                    )

    def block(self, label: str) -> BasicBlock:
        return self.blocks[label]

    @classmethod
    def from_cfg(cls, cfg: Any) -> "FunctionIR":
        """
        Shallow adapter for analyzer/cfg.py CFG objects.
        Assumes cfg.name, cfg.params, cfg.blocks (dict[str, BasicBlock-like]),
        cfg.entry (str).  Copies block objects by reference; mutations affect
        the original.
        """
        return cls(
            name=getattr(cfg, "name", "<unknown>"),
            params=list(getattr(cfg, "params", [])),
            blocks=dict(cfg.blocks),
            entry=cfg.entry,
        )


# ──────────────────────────────────────────────────────────────────────────────
# Instruction utilities
# ──────────────────────────────────────────────────────────────────────────────


def instr_def(instr: Dict[str, Any]) -> Optional[str]:
    """Return the defined variable of an instruction, or None."""
    return instr.get("dest")


def instr_uses(instr: Dict[str, Any]) -> List[str]:
    """Return all variables read by an instruction."""
    uses: List[str] = []
    for key in ("src1", "src2", "src", "cond"):
        v = instr.get(key)
        if isinstance(v, str):
            uses.append(v)
    uses.extend(instr.get("args", []))
    for v in instr.get("phi_srcs", {}).values():
        if isinstance(v, str):
            uses.append(v)
    return uses


def rename_in_instr(
    instr: Dict[str, Any],
    rn: Callable[[str], str],
) -> Dict[str, Any]:
    """
    Return a shallow-copied instruction with every variable name passed
    through ``rn``.  Keys with ``None`` values are left untouched.
    """
    n = dict(instr)
    for key in ("dest", "src1", "src2", "src", "cond"):
        if isinstance(n.get(key), str):
            n[key] = rn(n[key])
    if "args" in n:
        n["args"] = [rn(a) if isinstance(a, str) else a for a in n["args"]]
    if "phi_srcs" in n:
        n["phi_srcs"] = {
            lbl: (rn(v) if isinstance(v, str) else v)
            for lbl, v in n["phi_srcs"].items()
        }
    return n


# ──────────────────────────────────────────────────────────────────────────────
# Call site
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class CallSite:
    caller: str
    block_label: str
    instr_index: int
    callee_name: str
    dest: Optional[str]      # SSA name that receives the return value; None for void
    args: Tuple[str, ...]    # actual argument SSA names at call site

    def __post_init__(self) -> None:
        object.__setattr__(self, "args", tuple(self.args))

    def __str__(self) -> str:
        ret = f"{self.dest} = " if self.dest else ""
        args = ", ".join(self.args)
        return f"{ret}call {self.callee_name}({args})  [{self.caller}:{self.block_label}#{self.instr_index}]"


# ──────────────────────────────────────────────────────────────────────────────
# Inline policy
# ──────────────────────────────────────────────────────────────────────────────


class InlinePolicy(ABC):
    """
    Abstract decision interface.  ``should_inline`` is called for every
    candidate call site; returning ``True`` commits the inliner to splice the
    callee in-place.
    """

    @abstractmethod
    def should_inline(
        self,
        site: CallSite,
        callee: FunctionIR,
        call_graph: "CallGraph",
        inline_depth: int,
    ) -> bool: ...

    def on_inlined(self, site: CallSite) -> None:
        """Hook called after a successful inline; useful for budget tracking."""


class InlineAlways(InlinePolicy):
    """Inline every non-recursive call regardless of size."""

    def should_inline(self, site, callee, cg, depth) -> bool:
        return not cg.is_recursive(callee.name)


class InlineNever(InlinePolicy):
    def should_inline(self, site, callee, cg, depth) -> bool:
        return False


@dataclass
class SizePolicy(InlinePolicy):
    """
    Classic size + depth heuristic.

    ``max_callee_size``    — reject callees larger than this many non-phi
                             instructions (default 40).
    ``max_depth``          — refuse inlining once we are this many levels deep
                             to prevent call-chain explosion (default 5).
    ``budget``             — total instruction budget across the whole
                             compilation unit; once spent, no more inlining.
    ``bonus_leaf``         — extra budget multiplier for leaf functions (no
                             outgoing calls), encouraging their elimination.
    """
    max_callee_size: int = 40
    max_depth: int = 5
    budget: int = 8_000
    bonus_leaf: float = 2.0

    _spent: int = field(default=0, init=False, repr=False)
    _pending_costs: Dict[CallSite, int] = field(default_factory=dict, init=False, repr=False)

    def should_inline(self, site, callee, cg, depth) -> bool:
        if depth >= self.max_depth:
            return False
        if cg.is_recursive(callee.name):
            return False
        effective_max = (
         
   self.max_callee_size * self.bonus_leaf
            if cg.is_leaf(callee.name)
            else float(self.max_callee_size)
        )
        cost = callee.instruction_count()
        if cost > effective_max:
            return False
        if self._spent + cost > self.budget:
            return False
        self._pending_costs[site] = cost
        return True

    def on_inlined(self, site: CallSite) -> None:
        # We estimate spent cost roughly by callee instruction count
        # (updated externally or via inline loop)
        self._spent += self._pending_costs.pop(site, 0)


@dataclass
class RecursionGuardPolicy(InlinePolicy):
    """
    Guards against infinite inlining recursion by tracking the current call
    ancestor stack for the inlining pass.
    """
    max_inline_depth: int = 4
    active_stack: Set[str] = field(default_factory=set)

    def should_inline(
        self,
        site: CallSite,
        callee: FunctionIR,
        call_graph: "CallGraph",
        inline_depth: int,
    ) -> bool:
        if inline_depth >= self.max_inline_depth:
            return False
        if callee.name in self.active_stack:
            return False
        if call_graph.is_recursive(callee.name):
            return False
        return True


@dataclass
class CompositePolicy(InlinePolicy):
    """Combines multiple policies; all sub-policies must return True."""
    policies: List[InlinePolicy]

    def should_inline(
        self,
        site: CallSite,
        callee: FunctionIR,
        call_graph: "CallGraph",
        inline_depth: int,
    ) -> bool:
        return all(p.should_inline(site, callee, call_graph, inline_depth) for p in self.policies)

    def on_inlined(self, site: CallSite) -> None:
        for p in self.policies:
            p.on_inlined(site)


# ──────────────────────────────────────────────────────────────────────────────
# Call graph & SCC detection (Tarjan)
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class CallGraphEdge:
    caller: str
    callee: str
    call_site: CallSite


@dataclass
class CallGraphNode:
    name: str
    callers: Set[str] = field(default_factory=set)
    callees: Set[str] = field(default_factory=set)
    call_sites: List[CallSite] = field(default_factory=list)


class CallGraph:
    """
    Whole-program or multi-function call graph.

    Computes strongly connected components (SCCs) via Tarjan's algorithm to
    identify directly recursive functions and mutually recursive clusters.
    """

    def __init__(self) -> None:
        self.nodes: Dict[str, CallGraphNode] = {}
        self._sccs: Optional[List[Set[str]]] = None
        self._recursive_funcs: Optional[Set[str]] = None

    def add_node(self, name: str) -> CallGraphNode:
        if name not in self.nodes:
            self.nodes[name] = CallGraphNode(name=name)
            self._invalidate()
        return self.nodes[name]

    def add_call(self, site: CallSite) -> None:
        caller_node = self.add_node(site.caller)
        callee_node = self.add_node(site.callee_name)

        caller_node.callees.add(site.callee_name)
        caller_node.call_sites.append(site)
        callee_node.callers.add(site.caller)
        self._invalidate()

    def _invalidate(self) -> None:
        self._sccs = None
        self._recursive_funcs = None

    def is_leaf(self, name: str) -> bool:
        node = self.nodes.get(name)
        return bool(node and len(node.callees) == 0)

    def is_recursive(self, name: str) -> bool:
        if self._recursive_funcs is None:
            self._compute_sccs()
        assert self._recursive_funcs is not None
        return name in self._recursive_funcs

    def sccs(self) -> List[Set[str]]:
        if self._sccs is None:
            self._compute_sccs()
        assert self._sccs is not None
        return self._sccs

    def _compute_sccs(self) -> None:
        index = 0
        indices: Dict[str, int] = {}
        lowlinks: Dict[str, int] = {}
        on_stack: Set[str] = set()
        stack: List[str] = []
        sccs: List[Set[str]] = []
        recursive_set: Set[str] = set()

        def strongconnect(v: str) -> None:
            nonlocal index
            indices[v] = index
            lowlinks[v] = index
            index += 1
            stack.append(v)
            on_stack.add(v)

            node = self.nodes.get(v)
            if node:
                for w in node.callees:
                    if w not in self.nodes:
                        continue
                    if w not in indices:
                        strongconnect(w)
                        lowlinks[v] = min(lowlinks[v], lowlinks[w])
                    elif w in on_stack:
                        lowlinks[v] = min(lowlinks[v], indices[w])

            if lowlinks[v] == indices[v]:
                scc: Set[str] = set()
                while True:
                    w = stack.pop()
                    on_stack.remove(w)
                    scc.add(w)
                    if w == v:
                        break
                sccs.append(scc)
                # An SCC is recursive if it has >1 member, or 1 member that calls itself
                if len(scc) > 1:
                    recursive_set.update(scc)
                elif len(scc) == 1:
                    member = next(iter(scc))
                    m_node = self.nodes.get(member)
                    if m_node and member in m_node.callees:
                        recursive_set.add(member)

        for node_name in self.nodes:
            if node_name not in indices:
                strongconnect(node_name)

        self._sccs = sccs
        self._recursive_funcs = recursive_set


class CallGraphBuilder:
    """Builds a CallGraph from a dictionary or sequence of FunctionIR instances."""

    @staticmethod
    def build(functions: Iterable[FunctionIR]) -> CallGraph:
        cg = CallGraph()
        for fn in functions:
            cg.add_node(fn.name)
            for site in fn.call_sites():
                cg.add_call(site)
        return cg


# ──────────────────────────────────────────────────────────────────────────────
# Inline cloner (Alpha-renaming & Block Duplication)
# ──────────────────────────────────────────────────────────────────────────────


class InlineCloner:
    """
    Clones callee basic blocks for inlining into a specific caller site.

    Performs:
      1. Alpha-renaming of internal SSA variables with unique suffix.
      2. Binding of formal parameter variables to call-site actual arguments.
      3. Block label renaming to prevent collisions in caller CFG.
      4. Capturing exit return terminators and values.
    """

    def __init__(self, callee: FunctionIR, site: CallSite, unique_id: int) -> None:
        self.callee = callee
        self.site = site
        self.suffix = f"__in_{site.callee_name}_{unique_id}"

        # Mapping: formal parameter -> actual argument
        self.param_map: Dict[str, str] = {}
        for formal, actual in zip(callee.params, site.args):
            self.param_map[formal] = actual

        self.block_label_map: Dict[str, str] = {
            lbl: f"{lbl}{self.suffix}" for lbl in callee.blocks
        }

        self.returns: List[Tuple[str, Optional[str]]] = []  # (renamed_block_label, return_val)

    def rename_var(self, var: str) -> str:
        if var in self.param_map:
            return self.param_map[var]
        return f"{var}{self.suffix}"

    def rename_label(self, label: str) -> str:
        return self.block_label_map.get(label, label)

    def clone_blocks(self) -> Dict[str, BasicBlock]:
        """Produce deep-copied, alpha-renamed blocks of the callee body."""
        cloned: Dict[str, BasicBlock] = {}

        for orig_label, orig_block in self.callee.blocks.items():
            new_label = self.block_label_map[orig_label]
            new_instrs: List[Dict[str, Any]] = []

            for instr in orig_block.instructions:
                new_instr = rename_in_instr(instr, self.rename_var)
                # Labels in phis need block label updating
                if new_instr.get("op") == "phi" and "phi_srcs" in new_instr:
                    new_instr["phi_srcs"] = {
                        self.rename_label(b): v for b, v in new_instr["phi_srcs"].items()
                    }
                new_instrs.append(new_instr)

            # Terminator handling
            new_term: Optional[Dict[str, Any]] = None
            if orig_block.terminator:
                t = dict(orig_block.terminator)
                op = t.get("op")
                if op == "jump":
                    t["target"] = self.rename_label(t["target"])
                    new_term = t
                elif op == "branch":
                    if "cond" in t and isinstance(t["cond"], str):
                        t["cond"] = self.rename_var(t["cond"])
                    t["true_target"] = self.rename_label(t["true_target"])
                    t["false_target"] = self.rename_label(t["false_target"])
                    new_term = t
                elif op == "return":
                    ret_val = t.get("value")
                    if ret_val is not None and isinstance(ret_val, str):
                        ret_val = self.rename_var(ret_val)
                    self.returns.append((new_label, ret_val))
                    # Temporary placeholder; will be rewritten to jump to post-call block
                    new_term = {"op": "jump", "target": "<post_call>"}
                else:
                    new_term = t

            cloned_bb = BasicBlock(
                label=new_label,
                instructions=new_instrs,
                terminator=new_term,
                predecessors=[self.rename_label(p) for p in orig_block.predecessors],
                successors=[self.rename_label(s) for s in orig_block.successors],
            )
            cloned[new_label] = cloned_bb

        return cloned


# ──────────────────────────────────────────────────────────────────────────────
# Diagnostics & Reports
# ──────────────────────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class InlineDiagnostic:
    caller: str
    callee: str
    block_label: str
    message: str
    severity: str = "INFO"

    def __str__(self) -> str:
        return f"[{self.severity}] Inlining {self.callee} into {self.caller}@{self.block_label}: {self.message}"


@dataclass
class InlineReport:
    inlined_sites_count: int = 0
    eliminated_calls_count: int = 0
    rounds_executed: int = 0
    diagnostics: List[InlineDiagnostic] = field(default_factory=list)

    def ok(self) -> bool:
        return not any(d.severity == "ERROR" for d in self.diagnostics)


# ──────────────────────────────────────────────────────────────────────────────
# Core inlining engine
# ──────────────────────────────────────────────────────────────────────────────


class FunctionInliner:
    """
    Main driver that executes function inlining passes across a program unit.

    Performs block splitting at call sites:
      [Pre-call instructions]
         | (jump)
      [Callee Entry Block]
         ...
      [Callee Exit Blocks]
         | (jump to join)
      [Post-call Block (optional Phi for return val)]
         [Remaining instructions]
    """

    def __init__(
        self,
        functions: Dict[str, FunctionIR],
        policy: Optional[InlinePolicy] = None,
    ) -> None:
        self.functions = functions
        self.policy = policy or SizePolicy()
        self._inline_counter = 0

    def run(self, max_rounds: int = 10) -> InlineReport:
        report = InlineReport()

        for round_num in range(1, max_rounds + 1):
            report.rounds_executed = round_num
            cg = CallGraphBuilder.build(self.functions.values())
            progress = False

            for caller_name, caller_fn in list(self.functions.items()):
                # Collect candidate sites for this caller in current round
                sites = list(caller_fn.call_sites())
                for site in sites:
                    callee_fn = self.functions.get(site.callee_name)
                    if not callee_fn:
                        continue

                    if not self.policy.should_inline(site, callee_fn, cg, inline_depth=round_num - 1):
                        continue

                    success = self._inline_call_site(caller_fn, site, callee_fn)
                    if success:
                        self.policy.on_inlined(site)
                        report.inlined_sites_count += 1
                        progress = True
                        report.diagnostics.append(
                            InlineDiagnostic(
                                caller=caller_name,
                                callee=site.callee_name,
                                block_label=site.block_label,
                                message="Successfully inlined callee body",
                            )
                        )
                        # Break out of caller loop to restart scan with updated CFG
                        break

            if not progress:
                break

        return report

    def _inline_call_site(
        self,
        caller: FunctionIR,
        site: CallSite,
        callee: FunctionIR,
    ) -> bool:
        if site.block_label not in caller.blocks:
            return False

        self._inline_counter += 1
        cloner = InlineCloner(callee, site, self._inline_counter)
        cloned_blocks = cloner.clone_blocks()

        call_block = caller.blocks[site.block_label]
        instr_idx = site.instr_index
        call_instr = call_block.instructions[instr_idx]

        # 1. Split call block into pre-call and post-call blocks
        pre_instrs = call_block.instructions[:instr_idx]
        post_instrs = call_block.instructions[instr_idx + 1 :]

        post_label = f"{site.block_label}__post_{self._inline_counter}"
        callee_entry_label = cloner.rename_label(callee.entry)

        # 2. Configure pre-call block (modifying existing call_block in-place)
        call_block.instructions = pre_instrs
        original_successors = list(call_block.successors)
        original_terminator = call_block.terminator

        call_block.terminator = {"op": "jump", "target": callee_entry_label}
        call_block.successors = [callee_entry_label]

        # 3. Create post-call block
        post_block = BasicBlock(
            label=post_label,
            instructions=post_instrs,
            terminator=original_terminator,
            predecessors=[],
            successors=original_successors,
        )

        # Update successors of old call_block to point their predecessors to post_block
        for succ_label in original_successors:
            if succ_label in caller.blocks:
                succ_bb = caller.blocks[succ_label]
                succ_bb.predecessors = [
                    post_label if p == site.block_label else p
                    for p in succ_bb.predecessors
                ]
                # Also update incoming phi edges in successors
                for instr in succ_bb.instructions:
                    if instr.get("op") == "phi" and "phi_srcs" in instr:
                        if site.block_label in instr["phi_srcs"]:
                            val = instr["phi_srcs"].pop(site.block_label)
                            instr["phi_srcs"][post_label] = val

        # 4. Connect callee entry block predecessor
        cloned_entry = cloned_blocks[callee_entry_label]
        cloned_entry.predecessors.append(site.block_label)

        # 5. Connect callee return exits to post-call block
        phi_srcs: Dict[str, str] = {}
        for ret_block_label, ret_val in cloner.returns:
            ret_bb = cloned_blocks[ret_block_label]
            ret_bb.terminator = {"op": "jump", "target": post_label}
            ret_bb.successors = [post_label]
            post_block.predecessors.append(ret_block_label)

            if site.dest is not None and ret_val is not None:
                phi_srcs[ret_block_label] = ret_val

        # If callee had multiple returns and caller expected a return value, insert phi
        if site.dest is not None:
            if len(cloner.returns) == 1:
                # Single return: can simply emit a move or rename
                ret_block_label, ret_val = cloner.returns[0]
                if ret_val is not None:
                    post_block.instructions.insert(
                        0,
                        {"op": "mov", "dest": site.dest, "src": ret_val},
                    )
            elif len(cloner.returns) > 1 and phi_srcs:
                # Multi-return: emit phi node in post-call block
                post_block.instructions.insert(
                    0,
                    {"op": "phi", "dest": site.dest, "phi_srcs": phi_srcs},
                )

        # 6. Add all cloned blocks and post_block to caller
        caller.blocks.update(cloned_blocks)
        caller.blocks[post_label] = post_block

        return True

ADVERTISEMENT = {
    "name": "langsys.transformer.inline",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['inline_functions'],
        "input_types": ['cfg', 'callgraph'],
        "output_types": ['cfg'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "transformer",
        "device": "cpu",
        "operations": ['inline_functions'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)
