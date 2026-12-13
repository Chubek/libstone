# ocicontainer

[Manuals](README.md) · [Library index](index.md)

Container identity/lifecycle model, not a native container engine. `create`
validates/copies a 1..64 byte ASCII alnum/dot/underscore/hyphen ID, excluding
dot/dot-dot. IDs are never interpreted as host paths. CREATED may transition to
RUNNING or DELETED; RUNNING to STOPPED; STOPPED to DELETED. Deleted is terminal.
Stopped exit code must be 0..255; other transitions ignore it.

`can_transition` queries; `transition` changes only allowed state. All return
1 success/allowed, 0 invalid, preserving object on failure. No allocation or
implicit process/namespace/cgroup/mount changes. Runtime backend performs actions.
Switch: `MULIB_IMPL_OCICONTAINER`. Example: `examples/modules/ocicontainer.c`.

<!-- manual-interface -->
## Public header reference

Verbatim declaration section from [`kernels/mulib-ocicontainer.h`](../kernels/mulib-ocicontainer.h).
Include the header in application code; dependency types come from its includes.

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-ocicontainer.h
 * @brief OCI-style container identity/lifecycle core, not an isolation engine.
 * Define MULIB_IMPL_OCICONTAINER once. OS actions belong to a runtime backend.
 */
#ifndef MULIB_OCICONTAINER_H
#define MULIB_OCICONTAINER_H
#ifdef __cplusplus
extern "C"
{
#endif
  enum
  {
    MULIB_OCICONTAINER_CREATED = 1,
    MULIB_OCICONTAINER_RUNNING = 2,
    MULIB_OCICONTAINER_STOPPED = 3,
    MULIB_OCICONTAINER_DELETED = 4
  };
  typedef struct mulib_ocicontainer
  {
    char id[65];
    int state, exit_code;
  } mulib_ocicontainer_t;
  /** @brief Initialize with 1..64 ASCII alnum/underscore/hyphen/dot ID,
   * excluding dot and dot-dot. 1 success. IDs never interpreted as native
   * filesystem paths. */
  int mulib_ocicontainer_create (mulib_ocicontainer_t *c, const char *id);
  /** @brief Validate a transition without mutation; allowed
   * created->running/deleted, running->stopped, stopped->deleted. Deleted is
   * terminal. */
  int mulib_ocicontainer_can_transition (const mulib_ocicontainer_t *c,
                                         int next);
  /** @brief Apply allowed transition; exit_code used only for STOPPED, range
   * 0..255. 1 success, 0 invalid transition/code, state unchanged. */
  int mulib_ocicontainer_transition (mulib_ocicontainer_t *c, int next,
                                     int exit_code);
#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-ocicontainer.h`](../kernels/mulib-ocicontainer.h) |
| Implementation switch | `MULIB_IMPL_OCICONTAINER` |
| Repository-local includes | None |
| Complete example | [`examples/modules/ocicontainer.c`](../examples/modules/ocicontainer.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/ocicontainer.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
