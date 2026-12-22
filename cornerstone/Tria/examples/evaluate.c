#include "tria_sdk.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int evaluate(void *context, const tr_capture *capture, void **out,
                    const char **message) {
    (void)context;
    uintmax_t value = 0;
    if (!strcmp(capture->node->name, "number")) {
        /* Capture text is a span; the next byte may belong to another rule. */
        for (size_t i = 0; i < capture->length; ++i) {
            unsigned digit = (unsigned)(capture->text[i] - '0');
            if (value > (UINTMAX_MAX - digit) / 10) {
                *message = "integer literal is too large";
                return 0;
            }
            value = value * 10 + digit;
        }
    } else {
        /* An atom has one child; a sum has one or more atoms. */
        for (size_t i = 0; i < capture->count; ++i) {
            const uintmax_t *child = capture->children[i];
            if (*child > UINTMAX_MAX - value) {
                *message = "sum is too large";
                return 0;
            }
            value += *child;
        }
    }

    uintmax_t *result = malloc(sizeof *result);
    if (!result) {
        *message = "out of memory";
        return 0;
    }
    *result = value;
    *out = result;
    return 1;
}

static void release(void *context, void *value) {
    (void)context;
    free(value);
}

int main(int argc, char **argv) {
    const char *input = argc > 1 ? argv[1] : "7+(12+3)";
    tr_error error;
    tr_grammar *grammar = tr_compile(
        "sum <- atom ('+' atom)*;"
        "atom <- number / '(' sum ')';"
        "number <- [0-9]+;", &error);
    if (!grammar) {
        fprintf(stderr, "grammar %zu:%zu: %s\n", error.line, error.column, error.message);
        return 1;
    }

    tr_document *doc = tr_document_parse(grammar, NULL, input, strlen(input), &error);
    tr_free(grammar);
    void *result;
    int ok = doc && tr_document_fold(doc, evaluate, release, NULL, &result, &error);
    tr_document_free(doc);
    if (!ok) {
        fprintf(stderr, "%zu:%zu: %s\n", error.line, error.column, error.message);
        return 1;
    }

    printf("%" PRIuMAX "\n", *(uintmax_t *)result);
    free(result);
    return 0;
}
