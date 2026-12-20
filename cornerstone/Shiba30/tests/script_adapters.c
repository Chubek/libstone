/* Standalone: cc -Iinclude tests/script_adapters.c -L<build> -lshiba30
 * Run with the build directory on the dynamic loader's library path. */
#include "shiba30.h"
#include <assert.h>
#include <string.h>

struct buffer {
    char data[256];
    size_t size;
    int fail;
};

static int write_buffer(void *user, const void *data, size_t size) {
    struct buffer *b = user;
    if (b->fail || size > sizeof b->data - b->size) return 0;
    memcpy(b->data + b->size, data, size);
    b->size += size;
    return 1;
}

int main(void) {
    sh_context *context = sh_new();
    assert(context);
    const char input[] = {'a', '\0', 'b'};
    sh_script_data data = {"test.c", "", "", 7, context, input, sizeof input};
    struct buffer out = {{0}, 0, 0};
    char error[512];

    assert(sh_tcl("puts -nonewline $shiba_data; chan puts stdout ok; "
                  "chan pu -nonewline stdout x; chan names",
                  &data, write_buffer, &out, error, sizeof error));
    assert(out.size == 7 && !memcmp(out.data, "a\0bok\nx", 7));
    out.size = 0;
    assert(sh_lua("print(shiba.line); lshiba30.write(shiba.data)",
                  &data, write_buffer, &out, error, sizeof error));
    assert(out.size == 5 && !memcmp(out.data, "7\na\0b", 5));

    out.fail = 1;
    assert(!sh_tcl("catch {chan puts hello}", &data, write_buffer, &out, error, sizeof error));
    assert(strstr(error, "writer failed"));
    assert(!sh_lua("pcall(function() print('hello') end)",
                   &data, write_buffer, &out, error, sizeof error));
    assert(strstr(error, "writer failed"));
    sh_free(context);
    return 0;
}
