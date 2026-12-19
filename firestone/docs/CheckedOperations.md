# Checked operations and compiler queries

The [C++17 examples](../tests/checked_operations.cpp) exercise the APIs below.
The [synthesis grammar example](../libsynth/tests/holes.cpp) uses C++20.

## Parsing and binding

- `lr::LRTable::expectedTerminals(state)` returns sorted terminal IDs with a
  nonempty action cell. A conflict contributes one ID. This is a local table
  query. Reductions can still lead to an error deeper in the parser stack.
- `front::Span::contains(offset)` uses half-open byte offsets. `overlaps(other)`
  also checks file identity. Empty and inverted spans never overlap.
- `meta::ExpansionManager::clear_stage(stage)` returns the number of removed
  definitions. An active expansion finishes with its original snapshot.
- `sema::SymbolTable::declaring_scope(scope, name)` follows the same shadowing
  rules as `lookup`. It returns an empty optional if the name is unbound.
- `object::ClassHierarchy::find_class(name)` returns an optional ID for callers
  probing a registry where a missing class is expected.
- `type::Layout::array_size(count)` multiplies the padded element size by the
  count and throws `std::overflow_error` if the byte size cannot be represented.

## Analysis and transformation

- `ir::ControlFlowGraph::exit_blocks()` lists blocks without successors,
  including unreachable blocks and blocks still under construction.
- `cps::same_signature(graph, a, b)` compares parameter types in order.
- `rewrite::Term::subterm(path)` borrows a subtree by child indices. An empty
  path selects the root. Invalid indices throw `std::out_of_range`.
- `trs::StringRewriter::is_normal_form(input)` ignores identity rules just as
  `run` does. Use it to inspect a result that exhausted its pass budget.
- `eqsat::EGraph::lookup_term(term)` rebuilds pending merges and returns the
  canonical class if the complete term exists. Missing nodes are never added.
- `isel::Graph::use_counts()` counts operand slots by node ID. An instruction
  using the same node twice contributes two uses.
- `isched::Graph::earliest_starts()` computes lower bounds in topological order
  using dependency delays. It excludes loop-carried edges and resource limits.
  Use a scheduler to obtain a feasible machine schedule.
- `regalloc::intersection(a, b)` returns the nonempty intersection of two
  half-open live ranges. Touching endpoints and empty ranges produce no value.
- `libstone::firestone::synth::grammar::Grammar::productive_holes()` marks holes
  with a finite derivation. It visits each production and operand occurrence
  once, without executing user callbacks. Builders can still reject candidates.

## Runtime operations

- `memory::Buffer::append` supports self-appends across reallocation and reuses
  spare capacity. `erase(offset, bytes)` shifts the tail and retains capacity.
- `concurrency::Channel::receive_for(timeout)` drains queued values after close.
  An empty result means timeout or a closed and drained channel.
- `vm::CallStack::unwind_to(depth)` retains the oldest frames. Attempting to
  grow the stack throws `VMError` before changing any frame.
- `compute::NDRange::work_groups(device)` validates the range against device
  limits before computing the group count along each axis.
- `gfx::Frame::row(y)` validates the frame and returns a borrowed pointer to
  the start of the row. The stride includes padding.
- `intrin::Mask` supports lane-wise XOR and the `none()` predicate.
- `bignum::lcm(a, b)` is nonnegative and returns zero if either input is zero.
