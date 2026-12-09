/*
 * Byte-oriented host for Lua emitted by the Tilly QMR frontend.
 * No normal Mune standard libraries, package loading, I/O or native JIT.
 */
#define MULIB_IMPL_MUNE
#define MULIB_IMPL_DYNLOAD
#define MULIB_IMPL_MIR
#define MULIB_IMPL_VMWEAVE
#define MULIB_IMPL_EGRAPH
#define MULIB_IMPL_REWRITE
#define MULIB_IMPL_DYNCALL
#define MULIB_IMPL_JIT
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_PARSER
#define MULIB_IMPL_PEG
#define MULIB_IMPL_AST
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_GLOB
#include "mulib-mune.h"

#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { max_source = 1024 * 1024, max_output = 1024 * 1024, max_items = 4096 };
/* The real Mune formats diagnostics with the first source line. Supply a
 * synthetic first line so it never previews the data prelude. */
static const char source_prefix[] = "-- QMR generated source\n";
#define SOURCE_PREFIX_SIZE (sizeof source_prefix - 1u)

typedef struct host {
    char message[200];
    size_t work_left;
} host;
typedef mulib_mune_state_t vm;
typedef mulib_mune_value_t value;
typedef mulib_mune_result_t result;
typedef mulib_mune_status_t status;

static status push(result *out, value v)
{
    return mulib_mune_result_push(out, v) ? MULIB_MUNE_OK : MULIB_MUNE_MEMORY;
}

static status push_string(vm *s, result *out, const char *p, size_t n)
{
    value v;
    status rc = mulib_mune_make_string(s, p, n, &v);
    return rc == MULIB_MUNE_OK ? push(out, v) : rc;
}

static status charge(void *u, size_t n)
{
    host *h = u;
    if (n > h->work_left) {
        snprintf(h->message, sizeof h->message, "QMR host operation budget exhausted");
        return MULIB_MUNE_LIMIT;
    }
    h->work_left -= n;
    return MULIB_MUNE_OK;
}

static const char *scalar(value v, char buf[64], size_t *n)
{
    const char *text;
    int len;
    switch (v.type) {
    case MULIB_MUNE_STRING: return mulib_mune_value_string(v, n);
    case MULIB_MUNE_INTEGER:
        len = snprintf(buf, 64, "%" PRId64, v.as.integer);
        if (len < 0 || len >= 64) return NULL;
        *n = (size_t)len;
        return buf;
    case MULIB_MUNE_NUMBER:
        if (!isfinite(v.as.number)) return NULL;
        len = snprintf(buf, 64, "%.17g", v.as.number);
        if (len < 0 || len >= 64) return NULL;
        *n = (size_t)len;
        return buf;
    case MULIB_MUNE_NIL: text = "nil"; break;
    case MULIB_MUNE_BOOLEAN: text = v.as.boolean ? "true" : "false"; break;
    default: return NULL;
    }
    *n = strlen(text);
    return text;
}

static status base_tostring(vm *s, const value *in, size_t n, result *out, void *u)
{
    char buf[64];
    size_t len;
    const char *p = n == 1 ? scalar(in[0], buf, &len) : NULL;
    status rc;
    if (!p) return MULIB_MUNE_INVALID;
    if (in[0].type == MULIB_MUNE_STRING) return push(out, in[0]);
    rc = charge(u, len + 1);
    return rc == MULIB_MUNE_OK ? push_string(s, out, p, len) : rc;
}

static status base_type(vm *s, const value *in, size_t n, result *out, void *u)
{
    const char *name;
    (void)u;
    if (n != 1) return MULIB_MUNE_INVALID;
    switch (in[0].type) {
    case MULIB_MUNE_NIL: name = "nil"; break;
    case MULIB_MUNE_BOOLEAN: name = "boolean"; break;
    case MULIB_MUNE_INTEGER:
    case MULIB_MUNE_NUMBER: name = "number"; break;
    case MULIB_MUNE_STRING: name = "string"; break;
    case MULIB_MUNE_TABLE: name = "table"; break;
    case MULIB_MUNE_FUNCTION: name = "function"; break;
    case MULIB_MUNE_USERDATA: name = "userdata"; break;
    case MULIB_MUNE_THREAD: name = "thread"; break;
    default: return MULIB_MUNE_INVALID;
    }
    return push_string(s, out, name, strlen(name));
}

static status base_error(vm *s, const value *in, size_t n, result *out, void *u)
{
    host *h = u;
    char buf[64];
    size_t len = 0, i;
    const char *text = n ? scalar(in[0], buf, &len) : NULL;
    (void)s;
    (void)out;
    if (!text) {
        snprintf(h->message, sizeof h->message, "QMR template error");
    } else {
        for (i = 0; i < len && i < sizeof h->message - 1; ++i) {
            unsigned char c = (unsigned char)text[i];
            h->message[i] = c >= 32 && c != 127 ? (char)c : ' ';
        }
        h->message[i] = '\0';
    }
    return MULIB_MUNE_RUNTIME;
}

static status base_assert(vm *s, const value *in, size_t n, result *out, void *u)
{
    size_t i;
    if (!n || in[0].type == MULIB_MUNE_NIL ||
        (in[0].type == MULIB_MUNE_BOOLEAN && !in[0].as.boolean)) {
        value fallback;
        status rc;
        if (n > 1) return base_error(s, in + 1, n - 1, out, u);
        rc = mulib_mune_make_string(s, "assertion failed", sizeof("assertion failed") - 1,
                                    &fallback);
        return rc == MULIB_MUNE_OK ? base_error(s, &fallback, 1, out, u) : rc;
    }
    for (i = 0; i < n; ++i)
        if (push(out, in[i]) != MULIB_MUNE_OK) return MULIB_MUNE_MEMORY;
    return MULIB_MUNE_OK;
}

static status base_tonumber(vm *s, const value *in, size_t n, result *out, void *u)
{
    char buf[129], *end;
    const char *p;
    size_t len;
    double d;
    long long i;
    (void)s;
    (void)u;
    if (n != 1) return MULIB_MUNE_INVALID; /* one-argument subset */
    if (in[0].type == MULIB_MUNE_INTEGER || in[0].type == MULIB_MUNE_NUMBER)
        return push(out, in[0]);
    p = mulib_mune_value_string(in[0], &len);
    if (!p || !len || len >= sizeof buf || memchr(p, 0, len))
        return push(out, mulib_mune_nil());
    memcpy(buf, p, len);
    buf[len] = '\0';
    errno = 0;
    i = strtoll(buf, &end, 10);
    if (!errno && end == buf + len && i >= INT64_MIN && i <= INT64_MAX)
        return push(out, mulib_mune_integer((int64_t)i));
    errno = 0;
    d = strtod(buf, &end);
    if (errno || end != buf + len || !isfinite(d))
        return push(out, mulib_mune_nil());
    return push(out, mulib_mune_number(d));
}

/* Lua-style relative string index, normalized without signed overflow. */
static int64_t index_for(int64_t index, size_t len)
{
    return index < 0 ? (int64_t)len + index + 1 : index;
}

static status string_sub(vm *s, const value *in, size_t n, result *out, void *u)
{
    const char *p;
    size_t len, count;
    int64_t from, to;
    status rc;
    if ((n != 2 && n != 3) || in[1].type != MULIB_MUNE_INTEGER ||
        (n == 3 && in[2].type != MULIB_MUNE_INTEGER))
        return MULIB_MUNE_INVALID;
    p = mulib_mune_value_string(in[0], &len);
    if (!p || len > INT64_MAX) return MULIB_MUNE_INVALID;
    from = index_for(in[1].as.integer, len);
    to = n == 3 ? index_for(in[2].as.integer, len) : (int64_t)len;
    if (from < 1) from = 1;
    if (to > (int64_t)len) to = (int64_t)len;
    if (from > to) return push_string(s, out, "", 0);
    count = (size_t)(to - from + 1);
    rc = charge(u, count + 1);
    return rc == MULIB_MUNE_OK ? push_string(s, out, p + (size_t)(from - 1), count) : rc;
}

static status string_byte(vm *s, const value *in, size_t n, result *out, void *u)
{
    const char *p;
    size_t len, i;
    int64_t from, to;
    (void)s;
    if (n < 1 || n > 3 || (n > 1 && in[1].type != MULIB_MUNE_INTEGER) ||
        (n == 3 && in[2].type != MULIB_MUNE_INTEGER))
        return MULIB_MUNE_INVALID;
    p = mulib_mune_value_string(in[0], &len);
    if (!p || len > INT64_MAX) return MULIB_MUNE_INVALID;
    from = n > 1 ? index_for(in[1].as.integer, len) : 1;
    to = n == 3 ? index_for(in[2].as.integer, len) : from;
    if (from < 1) from = 1;
    if (to > (int64_t)len) to = (int64_t)len;
    if (from > to) return MULIB_MUNE_OK; /* empty result list */
    if (to - from >= max_items || charge(u, (size_t)(to - from + 1)) != MULIB_MUNE_OK)
        return MULIB_MUNE_LIMIT;
    for (i = (size_t)(from - 1); i < (size_t)to; ++i)
        if (push(out, mulib_mune_integer((unsigned char)p[i])) != MULIB_MUNE_OK)
            return MULIB_MUNE_MEMORY;
    return MULIB_MUNE_OK;
}

static status string_char(vm *s, const value *in, size_t n, result *out, void *u)
{
    char buf[max_items];
    size_t i;
    status rc;
    if (n > sizeof buf) return MULIB_MUNE_LIMIT;
    rc = charge(u, n + 1);
    if (rc != MULIB_MUNE_OK) return rc;
    for (i = 0; i < n; ++i) {
        if (in[i].type != MULIB_MUNE_INTEGER || in[i].as.integer < 0 ||
            in[i].as.integer > UCHAR_MAX) return MULIB_MUNE_INVALID;
        buf[i] = (char)(unsigned char)in[i].as.integer;
    }
    return push_string(s, out, buf, n);
}

static status table_concat(vm *s, const value *in, size_t n, result *out, void *u)
{
    char *buf = NULL;
    const char *sep = "";
    size_t cap = 0, used = 0, seplen = 0;
    int64_t i;
    status rc = MULIB_MUNE_INVALID;
    if ((n != 1 && n != 2) || in[0].type != MULIB_MUNE_TABLE)
        return rc;
    if (n == 2 && !(sep = mulib_mune_value_string(in[1], &seplen))) return rc;
    for (i = 1; i <= 100000; ++i) {
        char scratch[64];
        const char *p;
        size_t len, sepbytes, next_size;
        value item;
        rc = charge(u, 1);
        if (rc != MULIB_MUNE_OK) goto done;
        rc = mulib_mune_raw_get(s, in[0], mulib_mune_integer(i), &item);
        if (rc != MULIB_MUNE_OK) goto done;
        if (item.type == MULIB_MUNE_NIL) {
            rc = push_string(s, out, buf ? buf : "", used);
            goto done;
        }
        p = scalar(item, scratch, &len);
        if (!p || (item.type != MULIB_MUNE_STRING && item.type != MULIB_MUNE_INTEGER &&
                   item.type != MULIB_MUNE_NUMBER)) {
            rc = MULIB_MUNE_INVALID;
            goto done;
        }
        sepbytes = i == 1 ? 0 : seplen;
        if (sepbytes > max_output - used || len > max_output - used - sepbytes) {
            rc = MULIB_MUNE_LIMIT;
            goto done;
        }
        next_size = used + sepbytes + len;
        /* Charge scanned bytes, even if they don't appear in final output. */
        rc = charge(u, sepbytes + len);
        if (rc != MULIB_MUNE_OK) goto done;
        if (next_size > cap) {
            char *new_buf;
            cap = cap ? cap : 64;
            while (cap < next_size) cap *= 2;
            new_buf = realloc(buf, cap);
            if (!new_buf) {
                rc = MULIB_MUNE_MEMORY;
                goto done;
            }
            buf = new_buf;
        }
        if (sepbytes) memcpy(buf + used, sep, sepbytes);
        if (len) memcpy(buf + used + sepbytes, p, len);
        used = next_size;
    }
    rc = MULIB_MUNE_LIMIT;
done:
    free(buf);
    return rc;
}

static status ipairs_iter(vm *s, const value *in, size_t n, result *out, void *u)
{
    value key, v;
    status rc;
    if (n != 2 || in[0].type != MULIB_MUNE_TABLE || in[1].type != MULIB_MUNE_INTEGER ||
        in[1].as.integer < 0 || in[1].as.integer == INT64_MAX)
        return MULIB_MUNE_INVALID;
    rc = charge(u, 1);
    if (rc != MULIB_MUNE_OK) return rc;
    key = mulib_mune_integer(in[1].as.integer + 1);
    rc = mulib_mune_raw_get(s, in[0], key, &v);
    if (rc != MULIB_MUNE_OK) return rc;
    if (v.type == MULIB_MUNE_NIL) return push(out, v);
    rc = push(out, key);
    return rc == MULIB_MUNE_OK ? push(out, v) : rc;
}

static int key_equal(value a, value b)
{
    if (a.type != b.type) {
        if (a.type == MULIB_MUNE_NUMBER && b.type == MULIB_MUNE_INTEGER) {
            value t = a;
            a = b;
            b = t;
        }
        if (a.type == MULIB_MUNE_INTEGER && b.type == MULIB_MUNE_NUMBER &&
            b.as.number >= -0x1p63 && b.as.number < 0x1p63) {
            int64_t i = (int64_t)b.as.number;
            return (double)i == b.as.number && i == a.as.integer;
        }
        return 0;
    }
    switch (a.type) {
    case MULIB_MUNE_NIL: return 1;
    case MULIB_MUNE_BOOLEAN: return a.as.boolean == b.as.boolean;
    case MULIB_MUNE_INTEGER: return a.as.integer == b.as.integer;
    case MULIB_MUNE_NUMBER: return a.as.number == b.as.number;
    case MULIB_MUNE_STRING: {
        size_t an, bn;
        const char *ap = mulib_mune_value_string(a, &an);
        const char *bp = mulib_mune_value_string(b, &bn);
        return ap && bp && an == bn && (!an || !memcmp(ap, bp, an));
    }
    default: return a.as.object == b.as.object;
    }
}

static status base_next(vm *s, const value *in, size_t n, result *out, void *u)
{
    size_t cursor = 0, prev = 0;
    value search, key, v;
    int seen, rc;
    if (n < 1 || n > 2 || in[0].type != MULIB_MUNE_TABLE) return MULIB_MUNE_INVALID;
    search = n == 2 ? in[1] : mulib_mune_nil();
    seen = search.type == MULIB_MUNE_NIL;
    while ((rc = mulib_mune_table_next(s, in[0], &cursor, &key, &v)) > 0) {
        size_t cost = cursor - prev;
        if (search.type == MULIB_MUNE_STRING && key.type == MULIB_MUNE_STRING) {
            size_t len;
            (void)mulib_mune_value_string(key, &len);
            cost += len;
        }
        if (charge(u, cost) != MULIB_MUNE_OK) return MULIB_MUNE_LIMIT;
        prev = cursor;
        if (seen) {
            status st = push(out, key);
            return st == MULIB_MUNE_OK ? push(out, v) : st;
        }
        if (key_equal(key, search)) seen = 1;
    }
    if (charge(u, cursor - prev) != MULIB_MUNE_OK) return MULIB_MUNE_LIMIT;
    return rc == 0 && seen ? push(out, mulib_mune_nil()) : MULIB_MUNE_INVALID;
}

static status make_iter(vm *s, const value *in, size_t n, result *out,
                        void *u, mulib_mune_native_fn iterator, value first)
{
    value f;
    status rc;
    if (n != 1 || in[0].type != MULIB_MUNE_TABLE) return MULIB_MUNE_INVALID;
    rc = mulib_mune_make_function(s, iterator, u, &f);
    if (rc == MULIB_MUNE_OK) rc = push(out, f);
    if (rc == MULIB_MUNE_OK) rc = push(out, in[0]);
    if (rc == MULIB_MUNE_OK) rc = push(out, first);
    return rc;
}

static status base_ipairs(vm *s, const value *in, size_t n, result *out, void *u)
{
    return make_iter(s, in, n, out, u, ipairs_iter, mulib_mune_integer(0));
}

static status base_pairs(vm *s, const value *in, size_t n, result *out, void *u)
{
    return make_iter(s, in, n, out, u, base_next, mulib_mune_nil());
}

typedef struct binding {
    const char *name;
    mulib_mune_native_fn call;
} binding;

static status install_library(vm *s, const char *name, const binding *bindings,
                              size_t count, host *ctx)
{
    value t;
    size_t i;
    status rc = mulib_mune_make_table(s, &t);
    /* Pin the table before allocating and installing its fields. */
    if (rc == MULIB_MUNE_OK) rc = mulib_mune_set_global(s, name, t);
    for (i = 0; rc == MULIB_MUNE_OK && i < count; ++i) {
        value f;
        rc = mulib_mune_make_function(s, bindings[i].call, ctx, &f);
        if (rc == MULIB_MUNE_OK) rc = mulib_mune_set_field(s, t, bindings[i].name, f);
    }
    return rc;
}

static status install(vm *s, host *ctx)
{
    static const binding base[] = {
        { "type", base_type }, { "tostring", base_tostring },
        { "tonumber", base_tonumber }, { "error", base_error },
        { "assert", base_assert }, { "next", base_next },
        { "pairs", base_pairs }, { "ipairs", base_ipairs },
    };
    static const binding strings[] = {
        { "sub", string_sub }, { "byte", string_byte }, { "char", string_char },
    };
    static const binding tables[] = { { "concat", table_concat } };
    size_t i;
    status rc = MULIB_MUNE_OK;
    for (i = 0; rc == MULIB_MUNE_OK && i < sizeof base / sizeof *base; ++i)
        rc = mulib_mune_bind(s, base[i].name, base[i].call, ctx);
    if (rc == MULIB_MUNE_OK)
        rc = install_library(s, "string", strings, sizeof strings / sizeof *strings, ctx);
    if (rc == MULIB_MUNE_OK)
        rc = install_library(s, "table", tables, sizeof tables / sizeof *tables, ctx);
    return rc;
}

static int read_source(const char *name, char **bytes, size_t *len)
{
    FILE *f = fopen(name, "rb");
    int ok;
    if (!f) {
        fprintf(stderr, "qmr-mune: cannot open generated source\n");
        return 0;
    }
    *bytes = malloc(SOURCE_PREFIX_SIZE + max_source + 1u);
    if (!*bytes) {
        fclose(f);
        fprintf(stderr, "qmr-mune: cannot allocate source buffer\n");
        return 0;
    }
    memcpy(*bytes, source_prefix, SOURCE_PREFIX_SIZE);
    *len = fread(*bytes + SOURCE_PREFIX_SIZE, 1, max_source + 1u, f);
    ok = !ferror(f);
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        fprintf(stderr, "qmr-mune: could not read generated source\n");
        return 0;
    }
    if (*len > max_source) {
        fprintf(stderr, "qmr-mune: generated source exceeds %d bytes\n", max_source);
        return 0;
    }
    return 1;
}

static void diagnostic(const char *phase, const char *source, size_t n,
                       mulib_mune_error_t err, const char *override)
{
    const char prefix[] = "[string \"-- QMR generated source...\"]:";
    const char *detail = err.message ? err.message : "Mune error";
    size_t i, line = 1, col = 1;
    size_t offset = err.offset > SOURCE_PREFIX_SIZE ? err.offset - SOURCE_PREFIX_SIZE : 0;
    for (i = 0; i < offset && i < n; ++i) {
        if (source[SOURCE_PREFIX_SIZE + i] == '\n') {
            ++line;
            col = 1;
        } else {
            ++col;
        }
    }
    if (!strncmp(detail, prefix, sizeof prefix - 1)) {
        const char *p = detail + sizeof prefix - 1;
        while (*p >= '0' && *p <= '9') ++p;
        if (p[0] == ':' && p[1] == ' ') detail = p + 2;
    }
    fprintf(stderr, "qmr-mune: %s:%zu:%zu: %s\n", phase, line, col,
            *override ? override : detail);
}

int main(int argc, char **argv)
{
    const mulib_mune_parse_options_t frontend = {
        .source_bytes = max_source + SOURCE_PREFIX_SIZE, .tokens = 100000u, .nodes = 100000u,
        .symbols = 100000u, .steps = 8000000u,
    };
    const mulib_mune_runtime_options_t runtime = {
        .memory_bytes = 16u * 1024u * 1024u, .steps = 4000000u, .call_depth = 160u,
        .results = max_items,
    };
    char *source = NULL;
    size_t len = 0, out_len;
    const char *output;
    mulib_mune_chunk_t *chunk = NULL;
    mulib_mune_error_t err = {0};
    vm *s = NULL;
    result *out = NULL;
    host ctx = { .work_left = 16u * 1024u * 1024u };
    int rc = 1;
    if (argc != 2) {
        fprintf(stderr, "usage: qmr-mune-runner GENERATED_LUA\n");
        return 2;
    }
    if (!read_source(argv[1], &source, &len)) goto done;
    chunk = mulib_mune_parse(source, len + SOURCE_PREFIX_SIZE, &frontend, &err);
    if (!chunk) {
        diagnostic("parse", source, len, err, "");
        goto done;
    }
    s = mulib_mune_state_create_bare(&runtime);
    if (!s || install(s, &ctx) != MULIB_MUNE_OK) {
        fprintf(stderr, "qmr-mune: cannot initialize bare Mune\n");
        goto done;
    }
    if (mulib_mune_run(s, chunk, &out, &err) != MULIB_MUNE_OK) {
        diagnostic("runtime", source, len, err, ctx.message);
        goto done;
    }
    if (mulib_mune_result_count(out) != 1 ||
        !(output = mulib_mune_value_string(mulib_mune_result_get(out, 0), &out_len))) {
        fprintf(stderr, "qmr-mune: expected exactly one rendered string\n");
        goto done;
    }
    if (out_len > max_output) {
        fprintf(stderr, "qmr-mune: rendered output exceeds %d bytes\n", max_output);
        goto done;
    }
    if (fwrite(output, 1, out_len, stdout) != out_len || fflush(stdout) != 0) {
        fprintf(stderr, "qmr-mune: could not write rendered bytes\n");
        goto done;
    }
    rc = 0;
done:
    mulib_mune_result_destroy(out);
    mulib_mune_state_destroy(s);
    mulib_mune_chunk_destroy(chunk);
    free(source);
    return rc;
}
