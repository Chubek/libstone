#include <shiba30.h>
#include <shiba30_diag.h>
#include <cassert>
#include <cstring>
#include <string>

static int prepare(sh_context *ctx, const sh_request *request, void *user) {
    const bool mapped = *static_cast<bool *>(user);
    if (mapped) {
        assert(sh_prepare_map(ctx, 1, request->size + 1, 0));
        return request->write(request->writer, "\n", 1) &&
               request->write(request->writer, request->data, request->size);
    }
    const char generated[] = "int x;\nint y = ;";
    return request->write(request->writer, generated, sizeof(generated) - 1);
}

int main() {
    auto *ctx = sh_new();
    assert(ctx);
    bool mapped = true;
    assert(sh_register(ctx, SH_PREPARE, "test", prepare, &mapped));
    assert(sh_set_preparer(ctx, "test"));
    const char source[] = "int x;\nint y = ;";
    sh_options options{};
    assert(!sh_compile(ctx, source, sizeof(source) - 1, "input.c", &options));
    sh_diag_record diag{};
    assert(sh_diag_at(ctx, 0, &diag));
    assert(diag.logical_file && std::string(diag.logical_file) == "input.c");
    assert(diag.logical_line == 2);
    assert(diag.has_span);

    mapped = false;
    assert(!sh_compile(ctx, "unrelated", 9, "input.c", &options));
    assert(sh_diag_at(ctx, 0, &diag));
    assert(diag.logical_file && std::string(diag.logical_file) == "input.c (prepared)");
    assert(diag.logical_line == 2);
    assert(!diag.has_span);
    sh_free(ctx);
}
