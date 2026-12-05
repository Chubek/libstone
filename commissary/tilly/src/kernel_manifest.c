/*
 * kernel_manifest.c - the Cephyr interface unit for the millstone binding.
 *
 * Cephyr's host x86-64 backend intentionally rejects the by-value aggregate
 * ABI that some millstone headers use, and it cannot represent pointer
 * initializers such as a kernel symbol table.  This unit therefore includes
 * exactly the same kernels and the same public declarations as
 * `kernel_bind.c` but defines no table, no function pointer, and no function
 * body:
 *
 *     cephyr --emit-interface=sexp -I include -I ../../millstone/kernels \
 *         src/kernel_manifest.c -o kernel_manifest.sexp
 *
 * The emitted declaration interface is the authoritative catalogue: it proves
 * every kernel symbol exists with the expected prototype and records the
 * target, data model, and calling convention.  The host compiler builds the
 * loadable shim from `kernel_bind.c`; `tilly_kernel_bind_catalogue()` joins
 * the two at runtime.
 *
 * Keep the implementation switches in sync with `src/kernels.c` and
 * `src/kernel_bind.c`.  The file-server, HTTP, and URI switches are kept so
 * the manifest describes the same kernel configuration as the shim, even
 * though those headers are not needed by the binding symbols themselves.
 */
#define _POSIX_C_SOURCE 200809L

#define MULIB_IMPL_YAML
#define MULIB_IMPL_JSON
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_INET4
#define MULIB_IMPL_INET6
#define MULIB_IMPL_URI
#define MULIB_IMPL_HTTP
#define MULIB_IMPL_WEBFRAMEWORK
#define MULIB_IMPL_FILESERVER
#define MULIB_FILESERVER_POSIX
#define MULIB_IMPL_SEXPR
#define MULIB_IMPL_SYSCALL
#include "mulib-sexpr.h"
#include "mulib-syscall.h"
#define MULIB_IMPL_PEG
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_CDD_MARKUP_TREE
#include "mulib-peg.h"
#include "mulib-markup-tree.h"

#include "mulib-json.h"
#include "mulib-yaml.h"

#include "tilly/TillyKernel.h"
