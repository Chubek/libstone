# RV64 native frame lowering

Frame offsets use the fixed frame base, which is `sp` after allocating the
frame or `s0` when the function uses dynamic stack operations. In order:

1. Outgoing stack argument words, starting at offset zero.
2. Spill and other stack-home words, starting at `slots_base`, followed
   by a private high-word slot for each `f128` value on RV64 LP64.
3. Temporary words for parallel edge copies, starting at `phi_base`;
   `f128` edge arguments use two words.
4. Local objects in declaration order, each padded to its own alignment.
5. An aligned return-address word for functions that contain calls
   (`return_offset == -1` for leaf functions).
6. A saved `s0` word for dynamic frames.
7. Padding to the LP64 stack alignment of 16 bytes; for variadic
   prologues the remaining argument-register save area abuts incoming `sp`.

Incoming stack arguments begin at the original `sp` and are addressed with
`frame_base + frame_size + offset`. The layout reserves only the headroom
needed to keep the largest displacement within `int`. Local objects must be nonempty
and have power-of-two alignment no greater than 16 bytes. A function with no
stack usage need not adjust `sp`. A fixed frame of at least 4096 bytes is
allocated by a bounded-size loop that touches the stack at every 4096-byte
decrement, then probes the final partial step if necessary.

Before lowering, an independent verifier checks the actual region offsets
for alignment, bounds and overlap. It checks the phi-copy and outgoing areas
against the function's active edges and calls, requires a saved return address
exactly when the function calls another function, and validates the largest
incoming displacement and the variadic save area. Stack-home indices are
checked by the home verifier.

Dynamic frames round the outgoing area up to 16 bytes. The fixed slots
remain at their original offsets from `s0`, while outgoing arguments are
written at the current `sp`. `stack_alloc` lowers `sp`, probes at 4096-byte
intervals, and returns the address immediately above the current outgoing
area. `stack_free` adds back the rounded allocation size and rejects an
adjustment above the fixed base. The producer owns LIFO pairing. Returns
restore `sp` from `s0` before removing the fixed frame.

Register homes are `x29`–`x31`. Far accesses may use `x28` as scratch, but
preserve the other temporaries as well as a store's source and base. A far load
can form the address in its destination when that does not overwrite its base.
Constants use signed 12-bit digits materialized with `addi` and `slli`; far
addresses add the materialized displacement to the base with `add`.
