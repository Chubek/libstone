#include <kerncc/kerncc.h>
#include <assert.h>
#include <string.h>

struct filter_state { kerncc_context *context; int calls; };
static int prefix(void *user, const char *filename, const void *source, size_t size,
                  kerncc_write write, void *writer) {
    struct filter_state *state = user;
    (void)filename;
    ++state->calls;
    assert(!kerncc_clear_filters(state->context)); /* no callback re-entry */
    return write(writer, "#define VALUE 7\n", 16) && write(writer, source, size);
}
static int overflow(void *user, const char *filename, const void *source, size_t size,
                    kerncc_write write, void *writer) {
    (void)user; (void)filename; (void)source; (void)size;
    assert(!write(writer, NULL, 1));
    return 1; /* Ignoring a writer error must not turn it into success. */
}
int main(void) {
    kerncc_parameters p, before, after;
    kerncc_context *c = kerncc_create(KERNCC_ONE_AND_DONE);
    kerncc_result *r = NULL;
    const char *source = "int f(void){return VALUE;}";
    struct filter_state state = {c, 0};
    assert(c && kerncc_get_parameters(c, &p));
    assert(p.version == KERNCC_ABI_VERSION && p.size == sizeof p);
    assert(p.preset == KERNCC_ONE_AND_DONE);
    p.native_optimization = 2;
    assert(kerncc_configure(c, &p));
    assert(kerncc_get_parameters(c, &before) && before.native_optimization == 2);
    p.max_nodes = 0;
    assert(!kerncc_configure(c, &p) && *kerncc_error(c));
    {
        char small[5], saved[128];
        size_t needed = kerncc_error_copy(c, NULL, 0);
        assert(needed > sizeof small && needed <= sizeof saved);
        assert(kerncc_error_copy(c, NULL, 1) == 0);
        assert(kerncc_error_copy(c, small, sizeof small) == needed);
        assert(small[4] == 0);
        assert(kerncc_error_copy(c, saved, sizeof saved) == needed);
        assert(strcmp(saved, kerncc_error(c)) == 0);
        assert(kerncc_get_parameters(c, &after));
        assert(*kerncc_error(c) == 0 && *saved);
        assert(kerncc_error_copy(NULL, saved, sizeof saved) == strlen("null KernCC context") + 1);
        assert(strcmp(saved, "null KernCC context") == 0);
    }
    assert(kerncc_get_parameters(c, &after));
    assert(after.max_nodes == before.max_nodes && after.native_optimization == 2);
    assert(!kerncc_get_parameters(c, NULL) && *kerncc_error(c));
    assert(kerncc_add_filter(c, "prefix", prefix, &state));
    assert(!kerncc_add_filter(c, "prefix", prefix, &state));
    assert(kerncc_compile(c, "f", "f.h", source, strlen(source), 0, &r));
    assert(state.calls == 1 && r);
    kerncc_result_destroy(r);
    assert(kerncc_clear_filters(c));
    assert(kerncc_clear_filters(c));
    assert(kerncc_add_filter(c, "overflow", overflow, NULL));
    r = (kerncc_result *)c;
    assert(!kerncc_compile(c, "f", "f.h", source, strlen(source), 0, &r));
    assert(!r && *kerncc_error(c));
    assert(kerncc_clear_filters(c));
    assert(kerncc_add_filter(c, "prefix", prefix, &state));
    assert(kerncc_compile(c, "f", "f.h", source, strlen(source), 0, &r));
    assert(state.calls == 2);
    kerncc_destroy(c);
    assert(kerncc_result_size(r));
    kerncc_result_destroy(r);
    return 0;
}
