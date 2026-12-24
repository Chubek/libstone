#include "sequentir/embed.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

struct buffer { unsigned char data[32]; size_t size; };
static int collect(void *user, const char *data, size_t length) {
    struct buffer *b = user;
    assert(data && length <= sizeof b->data);
    memcpy(b->data, data, length);
    b->size = length;
    return 0;
}
static int reject(void *user, const char *data, size_t length) {
    (void)user; (void)data; (void)length;
    return 7;
}
int main(void) {
    seq_context *c = seq_create();
    struct buffer b = {{0}, 0};
    const unsigned char value[] = {0, 0xff, '\n', 0x80};
    assert(c);
    assert(!seq_core(c, "memory.allocate", "4", collect, &b));
    assert(b.size == 1 && b.data[0] == '1');
    assert(!seq_memory_write(c, 1, 0, value, sizeof value));
    assert(!seq_memory_read(c, 1, 0, sizeof value, collect, &b));
    assert(b.size == sizeof value && !memcmp(b.data, value, sizeof value));
    assert(!seq_memory_write(c, 1, 4, NULL, 0));
    assert(!seq_memory_read(c, 1, 4, 0, collect, &b) && !b.size);
    assert(seq_memory_write(c, 1, 0, NULL, 1));
    assert(seq_memory_write(c, 1, SIZE_MAX, value, sizeof value));
    assert(seq_memory_read(c, 1, 3, 2, collect, &b));
    assert(seq_memory_read(c, 1, 0, 1, NULL, NULL));
    assert(seq_memory_read(c, 1, 0, 1, reject, NULL));
    assert(strstr(seq_error(c), "sink"));
    assert(!seq_memory_read(c, 1, 0, 4, collect, &b));
    assert(!memcmp(b.data, value, sizeof value));
    assert(!*seq_error(c));
    assert(!seq_core(c, "memory.release", "1", collect, &b));
    assert(seq_memory_read(c, 1, 0, 0, collect, &b));
    seq_set_sink(c, reject, NULL);
    assert(seq_send(c, "x", 1) == 7);
    assert(strstr(seq_error(c), "sink"));
    seq_set_sink(c, collect, &b);
    assert(!seq_send(c, "x", 1));
    assert(!*seq_error(c));
    assert(seq_memory_write(NULL, 1, 0, value, sizeof value));
    assert(seq_memory_read(NULL, 1, 0, 0, collect, &b));
    seq_destroy(c);
    return 0;
}
