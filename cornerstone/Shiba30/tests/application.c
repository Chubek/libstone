#include "shiba30_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                          \
            return EXIT_FAILURE;                                                                   \
        }                                                                                          \
    } while (0)

struct buffer {
    char data[4096];
    size_t size;
    int reject;
};

static int read_input(void *user, void *data, size_t capacity, size_t *size) {
    const char **input = user;
    size_t count = strlen(*input);
    if (count > capacity) count = capacity;
    if (count > 3) count = 3;
    memcpy(data, *input, count);
    *input += count;
    *size = count;
    return 1;
}

static int capture(void *user, const void *data, size_t size) {
    struct buffer *buffer = user;
    if (buffer->reject || size >= sizeof buffer->data - buffer->size) return 0;
    memcpy(buffer->data + buffer->size, data, size);
    buffer->size += size;
    buffer->data[buffer->size] = '\0';
    return 1;
}

int main(void) {
    const char *input = "#define V 3\nint x = V;";
    struct buffer out = {0}, err = {0};
    sh_app_io io = {read_input, &input, capture, &out, capture, &err};
    const char *preprocess[] = {"shiba", "-E"};
    CHECK(sh_app_run(2, preprocess, &io) == 0);
    CHECK(strstr(out.data, "int x = 3") && !err.size);

    input = "int x;";
    out.size = 0;
    const char *binary[] = {"shiba", "--format", "bson", "--sink", "stdout", "-"};
    CHECK(sh_app_run(6, binary, &io) == 0);
    CHECK(out.size > 5 && !out.data[out.size - 1] && memchr(out.data, 0, out.size - 1));
    CHECK(!err.size);

    input = "int x;";
    out.size = 0;
    const char *memory[] = {"shiba", "--sink", "memory"};
    CHECK(sh_app_run(3, memory, &io) == 0);
    CHECK(!out.size && !err.size);

    input = "int x;";
    out.reject = 1;
    CHECK(sh_app_run(2, preprocess, &io) == 1);
    CHECK(!out.size && strstr(err.data, "stdout"));

    err.size = 0;
    out.reject = 0;
    input = "int x =;";
    CHECK(sh_app_run(1, preprocess, &io) == 1);
    CHECK(!out.size && strstr(err.data, "<stdin>"));

    err.size = 0;
    const char *help[] = {"shiba", "--help"};
    CHECK(sh_app_run(2, help, &io) == 0);
    CHECK(out.size && strstr(out.data, "--lua-stage") && !err.size);

    input = "#warning from embedded input\nint x;";
    out.size = 0;
    CHECK(sh_app_run(2, preprocess, &io) == 0);
    CHECK(strstr(err.data, "warning: from embedded input"));
    return EXIT_SUCCESS;
}
