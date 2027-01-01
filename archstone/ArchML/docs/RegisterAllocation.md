# RV64 native register allocation

`an_allocate` operates on verified MachineIR. A one-word SSA value gets a
home in `t4`–`t6` (`x29`–`x31`) or in an 8-byte stack slot; an RV64 LP64 `f128`
value has the same choice for its low word and a private stack slot for its
high word. `t0`–`t2` are operation temporaries; `t3` is reserved for
frame-address and control-transfer expansion. Frame lowering handles loads,
stores, and register moves at definitions and uses.

The allocator collects all definitions before scanning uses, so layout order
need not follow dominance order. ABI parameters, block parameters, operands
of edge parallel copies, and any value used outside its defining block are
forced to stack. A value used after an intervening call is also forced to
stack: the bank is caller-saved. The indirect callee pointer and all call
arguments, including arguments passed on the stack, are read before the call
clobbers registers. An operand at its final use may stay in a register, and
a call result may start a new register lifetime after the clobber. Conditional
predicates and return values are read at the end of their block.

A linear scan tries the lowest available register for each remaining
instruction definition in block order. Reads at an instruction precede the
definition's write, so an input at its final use may share the output's
home. For a given register, the scan admits a new definition only once the
old interval's last read is at or before the new write, or after evicting
the old interval. The register bank starts empty for each block.

If all three registers are live, the scan chooses the active interval with
the latest last use, breaking ties by lowest register number. The new
interval takes its register only if the new interval ends strictly sooner;
otherwise the new value gets a stack home. Eviction is an offline decision:
the evicted value has one stack home from its definition through its last
use, with no mid-interval spill or allocation state passed across edges.
When the caller supplies a positive `ARCHML_BACKEND_FACT_OBSERVABLE_INPUT`
fact for a value, actual MIR use counts can outweigh the end-position
heuristic. Missing facts do not imply that a value is unused.

Stack homes are unique by default. Spills with a positive observable-input
fact and actual reads are eligible for slot reuse within their defining block.
A slot may be reused only after the previous last read; parameters, edge
sources and cross-block values retain private slots. Assigned stack slots are
compacted in value-ID order. Finding reusable slots scans the block's eligible
spill slots, so this path need not take linear time.

An independent checker simulates ordered reads, writes and call clobbers
against the final homes, resetting register contents at each block and
requiring private stack homes for edge arguments and parameters. It also
checks slot bounds and simulates reads and writes of shared slots. There is no
live-range splitting, coalescing, critical-path weighting, or global liveness
analysis. The allocator polls for cancellation at block boundaries and
periodically within large blocks.
