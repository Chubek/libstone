#include "sequentir/embed.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct buffer { char bytes[256]; size_t size; };
static int collect(void *user, const char *bytes, size_t size) {
    struct buffer *b = user;
    assert(bytes != NULL);
    assert(size <= sizeof(b->bytes) - b->size);
    memcpy(b->bytes + b->size, bytes, size);
    b->size += size;
    return 0;
}
static int reject(void *user, const char *bytes, size_t size) {
    (void)user; (void)bytes; (void)size;
    return 7;
}
static int echo(seq_context *ctx, const char *input, seq_sink out, void *user) {
    (void)ctx;
    return out(user, input, strlen(input));
}
static int twice(void *user, const uint32_t *args, size_t count, uint32_t *result) {
    (void)user;
    if (count != 1) return 1;
    *result = args[0] * 2;
    return 0;
}
static int core(seq_context *c, const char *op, const char *input, struct buffer *b) {
    b->size = 0;
    return seq_core(c, op, input, collect, b);
}
int main(void) {
    struct buffer b = {{0}, 0};
    seq_context *c = seq_create();
    assert(c && seq_version() == SEQ_ABI_VERSION);
    assert(seq_register(c, "std.version.get", echo));
    assert(*seq_error(c));
    assert(!seq_register(c, "user.echo", echo));
    assert(!*seq_error(c));
    assert(seq_bind_foreign(c, "", twice, NULL));
    assert(!seq_bind_foreign(c, "twice", twice, NULL));
    assert(!*seq_error(c));
    assert(seq_bind_foreign(c, "twice", twice, NULL));
    assert(!seq_invoke(c, "user.echo", "abc", collect, &b));
    assert(b.size == 3 && !memcmp(b.bytes, "abc", 3));
    assert(seq_invoke(c, "missing", "", collect, &b));
    assert(strstr(seq_error(c), "unknown native"));
    assert(seq_core(c, "version", "", reject, NULL));
    assert(strstr(seq_error(c), "sink"));
    seq_set_sink(c, collect, &b);
    b.size = 0;
    assert(!seq_send(c, NULL, 0));
    assert(seq_send(c, NULL, 1));
    seq_set_sink(c, reject, NULL);
    assert(!seq_core(c, "version", "", collect, &b));
    assert(seq_send(c, "x", 1) == 7);
    assert(strstr(seq_error(c), "sink"));
    assert(!core(c, "memory.allocate", "3", &b));
    assert(b.size == 1 && b.bytes[0] == '1');
    assert(!core(c, "memory.read", "1 0\n3", &b));
    assert(b.size == 3 && !memcmp(b.bytes, "\0\0\0", 3));
    assert(!core(c, "memory.write", "1 0\nabc", &b));
    assert(!core(c, "memory.read", "1 0\n3", &b));
    assert(b.size == 3 && !memcmp(b.bytes, "abc", 3));
    assert(core(c, "memory.read", "1 2\n2", &b));
    assert(!core(c, "memory.release", "1", &b));
    assert(core(c, "memory.read", "1 0\n0", &b));
    assert(!core(c, "memory.used", "", &b));
    assert(b.size == 1 && b.bytes[0] == '0');
    assert(!core(c, "run",
        "f 21\nsequent 1\nextern twice u32 twice_native custom twice_native u32\n"
        "func f u32\njoin entry x:u32\ncut call.twice x -> y:u32\nreturn y\nend\n", &b));
    assert(b.size == 2 && !memcmp(b.bytes, "42", 2));
    seq_destroy(c);
    assert(seq_send(NULL, "x", 1));
    assert(!strcmp(seq_error(NULL), "null context"));
    seq_destroy(NULL);
    puts("worker4 C embedding tests passed");
    return 0;
}
