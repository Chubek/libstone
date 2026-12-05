/*
 * kernel_bind.c - the loadable millstone kernel shim.
 *
 * This translation unit is compiled by the host C compiler into a
 * self-contained shared object (build/tilly-kernels.so).  It includes the
 * selected millstone kernels with their implementation switches and exports
 * one versioned, immutable descriptor table:
 *
 *     const tilly_kernel_table_type *tilly_kernel_table_v1(void);
 *
 * Nothing here interprets a kernel: every entry is a TILLY_KERNEL_RAW symbol
 * whose address the library resolves itself.  The Tilly SDK copies the names
 * and signatures and never calls through a raw address.
 *
 * It is also the unit Cephyr compiles with --emit-interface=sexp so the
 * declaration interface is the authoritative proof that each kernel symbol
 * exists with the expected prototype.
 */
#define _POSIX_C_SOURCE 200809L

/* Kernel implementation switches: the same set src/kernels.c selects. */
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

#include <stdint.h>

/*
 * TillyKernel.h spells the table type and the exported accessor identically.
 * C keeps typedef names and function names in one namespace, so a definition
 * of `tilly_kernel_table_v1` cannot coexist with the typedef.  Rename the type
 * (the layout and the exported symbol are unchanged) for this unit only.
 */
#define tilly_kernel_table_v1 tilly_kernel_table_type
#include "tilly/TillyKernel.h"
#undef tilly_kernel_table_v1

/* Generated inventory of every known millstone kernel.  Included after the
 * table-type rename above so TillyKernel.h is processed exactly once. */
#include "kernel_inventory.h"

/*
 * One row of the exported table.
 *
 * The address is cast through uintptr_t because these kernels do not have the
 * tilly_intrin_fn signature; TILLY_KERNEL_RAW tells the SDK to treat the
 * address as opaque.  Casting through an integer keeps the definition clean
 * under -Wall and friends.
 */
#define TILLY_KERNEL_SYMBOL(tilly_name, signature, kernel_flags, function)     \
    {                                                                          \
        sizeof(tilly_kernel_symbol_t),                                         \
        { (tilly_name), sizeof(tilly_name) - 1 },                              \
        { (signature), sizeof(signature) - 1 },                                \
        (uint32_t)(kernel_flags),                                              \
        (void *)(uintptr_t)(function)                                          \
    }

static const tilly_kernel_symbol_t tilly_kernel_symbols[] = {
    /* PEG compiler and parser. */
    TILLY_KERNEL_SYMBOL("kernel.peg.compile",
                        "(const char*, size_t, peg_error*) -> peg*",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_PURE,
                        mulib_peg_compile),
    TILLY_KERNEL_SYMBOL("kernel.peg.run",
                        "(const peg*, const char*, const char*, size_t, int, "
                        "const parsec_options*, parsec_result*) -> int",
                        TILLY_KERNEL_RAW, mulib_peg_run),
    TILLY_KERNEL_SYMBOL("kernel.peg.destroy",
                        "(peg*) -> void",
                        TILLY_KERNEL_RAW, mulib_peg_destroy),
    TILLY_KERNEL_SYMBOL("kernel.peg.rule_name",
                        "(const peg*, size_t) -> const char*",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_PURE,
                        mulib_peg_rule_name),
    /* Parsec capture results. */
    TILLY_KERNEL_SYMBOL("kernel.parsec.free",
                        "(parsec_result*) -> void",
                        TILLY_KERNEL_RAW, mulib_parsec_result_free),
    /* Markup tree construction. */
    TILLY_KERNEL_SYMBOL("kernel.markup.add",
                        "(tree*, size_t, int, const char*, const void*, size_t, "
                        "size_t, size_t, size_t*) -> int",
                        TILLY_KERNEL_RAW, mulib_mkir_tree_add),
    TILLY_KERNEL_SYMBOL("kernel.markup.attach",
                        "(tree*, size_t, size_t) -> int",
                        TILLY_KERNEL_RAW, mulib_mkir_tree_attach),
    TILLY_KERNEL_SYMBOL("kernel.markup.attr",
                        "(tree*, size_t, const char*, const char*) -> int",
                        TILLY_KERNEL_RAW, mulib_mkir_tree_attr),
    TILLY_KERNEL_SYMBOL("kernel.markup.free",
                        "(tree*) -> void",
                        TILLY_KERNEL_RAW, mulib_mkir_tree_free),
    /* S-expressions. */
    TILLY_KERNEL_SYMBOL("kernel.sexpr.parse",
                        "(const char*, const char**) -> sexpr*",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_PURE,
                        mulib_sexpr_parse),
    TILLY_KERNEL_SYMBOL("kernel.sexpr.render",
                        "(const sexpr*) -> char*",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_PURE,
                        mulib_sexpr_render),
    TILLY_KERNEL_SYMBOL("kernel.sexpr.destroy",
                        "(sexpr*) -> void",
                        TILLY_KERNEL_RAW, mulib_sexpr_destroy),
    /* YAML/JSON documents. */
    TILLY_KERNEL_SYMBOL("kernel.yaml.parse",
                        "(const char*, size_t, yaml_error*) -> json*",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_PURE,
                        mulib_yaml_parse),
    TILLY_KERNEL_SYMBOL("kernel.json.stringify",
                        "(const json*, int) -> char*",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_PURE,
                        mulib_json_stringify),
    TILLY_KERNEL_SYMBOL("kernel.json.destroy",
                        "(json*) -> void",
                        TILLY_KERNEL_RAW, mulib_json_destroy),
    /* POSIX descriptor operations. */
    TILLY_KERNEL_SYMBOL("kernel.syscall.read",
                        "(int, void*, size_t, size_t*) -> int",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_HOST,
                        mulib_syscall_read),
    TILLY_KERNEL_SYMBOL("kernel.syscall.write",
                        "(int, const void*, size_t, size_t*) -> int",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_HOST,
                        mulib_syscall_write),
    TILLY_KERNEL_SYMBOL("kernel.syscall.close",
                        "(int) -> int",
                        TILLY_KERNEL_RAW | TILLY_KERNEL_HOST,
                        mulib_syscall_close),
};

#define TILLY_KERNEL_SYMBOL_COUNT                                              \
    (sizeof(tilly_kernel_symbols) / sizeof(tilly_kernel_symbols[0]))

/*
 * The versioned table.  `source_digest` is empty because the shim is built
 * from source, not from a content-addressed archive.
 */
static const tilly_kernel_table_type tilly_kernel_table = {
    sizeof(tilly_kernel_table_type),
    TILLY_KERNEL_ABI_VERSION,
    { "millstone/kernels", 17 },
    { "", 0 },
    { "host", 4 },
    TILLY_KERNEL_SYMBOL_COUNT,
    tilly_kernel_symbols
};

const tilly_kernel_table_type *tilly_kernel_table_v1(void)
{
    return &tilly_kernel_table;
}

/* The generated inventory of every millstone kernel known to Tilly.  The
 * sync_kernels.pl script owns the data; this accessor only publishes it. */
const tilly_kernel_inventory_entry_t *tilly_kernel_inventory_v1(size_t *count)
{
    if (count)
        *count = TILLY_KERNEL_INVENTORY_COUNT;
    return tilly_kernel_inventory;
}
