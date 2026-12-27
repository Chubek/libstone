# Incremental sessions

The C++20 runtime exposes `<edir/stream.hpp>`: a bounded decoder and a
concrete-byte encoder over a regular immutable `Codec`. These APIs do not
provide ISA coverage beyond the selected EDIR profile. Neither session is
internally synchronized; a caller must serialize all access to a session.

## Decoder

Construct `StreamDecoder(codec, max_buffer, initial_offset)` with a
buffer capacity at least the profile's advertised maximum instruction size.
The default capacity is 64 KiB. An unconsumed byte always has an absolute
offset relative to the supplied 64-bit starting offset. The representable
exclusive end offset must not exceed UINT64_MAX; no wrapping is allowed.

```cpp
edir::StreamDecoder reader(codec, 4096, 0x1000);
for (const auto& chunk : input_chunks) {
    // All or nothing: if the returned status is limit, drain outstanding
    // complete records and/or offer a smaller chunk before retrying.
    if (reader.feed(chunk) != edir::Status::ok)
        throw std::runtime_error("feed failed");
    for (;;) {
        const auto candidate = reader.peek();
        if (candidate.result().status == edir::Status::need_more)
            break;
        if (!candidate.result())
            throw std::runtime_error(candidate.result().message);
        process(candidate.offset(), candidate.result());
        if (reader.consume(candidate) != edir::Status::ok)
            throw std::runtime_error("observation no longer current");
    }
}
reader.finish();
const auto end = reader.peek();
if (!end.end_of_stream()) {
    // A truncated final instruction is still need_more; do not silently
    // reinterpret it as a shorter encoding or discard its bytes.
    throw std::runtime_error(end.result().message);
}
```

- `feed` accepts arbitrary chunk boundaries, including empty chunks. It
  does not alter the decoder's current absolute offset; nonempty successful
  feed invalidates observations and failed feed leaves them current.
- `peek` returns an owning copy of the decode result, including original
  instruction bytes and any examined lookahead. It never advances the input.
- `consume` advances exactly the decoded instruction's length only for a
  successful, still-current observation. Old and foreign observations return
  `not_found`; failed observations return their original status unchanged.
  The observation's private identity cannot be forged via public members.
- `discard(n)` provides explicit recovery of exactly n buffered bytes.
  Discarding more than the buffered size returns `bad_operands`. No
  automatic byte swallowing or resynchronization happens on invalid,
  unsupported, ambiguous, reserved or incomplete records.
- `finish()` declares EOF, seals input and invalidates pre-EOF observations.
  A subsequent `peek()` with no bytes reports `end_of_stream()` (the
  embedded status is `need_more`, required=0; EOF is not an instruction).
  With nonempty bytes and `need_more`, `truncated()` becomes true.
  Otherwise diagnostics are preserved. Finish is idempotent and complete
  buffered instructions may still be consumed.
- `set_context` is transactional and only permitted before EOF with no input
  pending. End the old session or explicitly consume/discard outstanding bytes
  before changing mode or feature configuration. A bad context returns
  `bad_profile` and leaves the old codec intact.
- `snapshot()` returns an owning copy of unread bytes; no memory references
  into the movable queue are exposed.

## Encoder

`StreamEncoder(codec, max_buffer, initial_offset)` maintains a bounded
pending output queue and an absolute next-write offset. The output result
includes the original starting offset, status, message and the emitted bytes.
Output is never appended on failure. `take()` transfers queued bytes to the
caller without resetting the absolute offset. `snapshot()` copies them.
A finished session rejects new writes; draining remains permitted.
Context changes require an empty queue and an unsealed session.

`append_form(id, operands)` and `append_mnemonic(mnemonic, operands)` use
ordinary codec encoding (canonical operands; mnemonic selection follows
profile rank). `append_canonical(decoded)` independently validates an
original record and re-encodes its exact form ID; for a different ranked
mnemonic spelling, call `append_mnemonic` explicitly.

`append_exact(decoded)` reproduces the original wire bytes. For a record
that depended on lookahead, however, standalone output might decode as a
different instruction or as a truncated prefix. The encoder deliberately
rejects this case. Use `append_exact_sequence(records)` for a complete group
of decoded records: it verifies each original record, then independently
decodes the concatenated output to verify instruction identities,
boundaries, operand values and actual lookahead. The whole sequence is
appended atomically or not at all. The sequence must include any subsequent
records that supply needed lookahead; the method does not invent filler or
borrow unrelated bytes from another stream. Unknown/raw bytes are not silently
emitted. Use the relocation SDK to resolve symbolic records before concrete
output; unresolved fixups are not accepted here.

Memory allocation errors propagate as C++ exceptions; policy and codec
failures return statuses. A construction-time invalid capacity throws
`std::invalid_argument`. Buffer limits include pending bytes, not prior
committed input/output or caller-owned observation copies.

The existing `edir stream` command is a separate whole-buffer interface:
it reads a bounded file (or hexadecimal literal), decodes sequentially,
prints each successful instruction and stops on the first failure with its
offset. The incremental SDK permits callers to control chunking, recovery
and context transitions without changing that CLI behavior.
