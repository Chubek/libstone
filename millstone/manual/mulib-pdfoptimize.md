# mulib-pdfoptimize

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFOPTIMIZE` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Compute reachable PDF objects from a root, assign compact replacement object
numbers, and account for retained and dropped bytes before rewriting a file.

## API

```c
typedef struct mulib_pdfoptimize_edge
{
  size_t from, to;
} mulib_pdfoptimize_edge_t;
int mulib_pdfoptimize_reachable(size_t objects,
                                const mulib_pdfoptimize_edge_t *edges,
                                size_t edge_count, size_t root,
                                unsigned char *reachable, size_t capacity);
int mulib_pdfoptimize_relocate(size_t objects,
                               const unsigned char *reachable,
                               size_t *relocate, size_t capacity,
                               size_t *kept);
int mulib_pdfoptimize_savings(size_t objects, const size_t *sizes,
                              const unsigned char *reachable,
                              size_t *kept_bytes, size_t *dropped_bytes);
```

Object numbers are 1-based. `reachable` and `relocate` each need `objects + 1`
entries; index 0 is unused. `mulib_pdfoptimize_reachable` clears the map and
marks every object reachable from `root` through the directed edge list.

`mulib_pdfoptimize_relocate` assigns compact destination numbers in ascending
source order. Unreachable objects map to 0, and `kept` receives the number of
retained objects.

`mulib_pdfoptimize_savings` sums `sizes[1..objects]` into retained or dropped
totals according to the reachability map.

Return 1 on success and 0 on failure. Relocation and savings outputs are
unchanged on failure.

## Behavior and limitations

The caller supplies the object graph, sizes and root. This module does not parse
PDF syntax, decompress object streams, identify duplicate streams, flatten
annotations, subset fonts or rewrite cross-reference tables. Its purpose is the
bookkeeping half of an optimizer; the reader and writer remain separate.

## Integrating with MuLIB

The header includes `mulib-typecore.h` for `size_t` and fixed-width types.
Define `MULIB_IMPL_TYPECORE` once along with `MULIB_IMPL_PDFOPTIMIZE`.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfoptimize.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfoptimize.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare retained-object sets with a mature PDF optimizer.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for cyclic graphs and object streams.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfoptimize.h`](../kernels/mulib-pdfoptimize.h) |
| Implementation switch | `MULIB_IMPL_PDFOPTIMIZE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfoptimize.c`](../examples/mulib-pdfoptimize.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfoptimize.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
