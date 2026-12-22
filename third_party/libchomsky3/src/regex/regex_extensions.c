#include "chomsky3/regex_extensions.h"

#include <stdlib.h>
#include <string.h>

/* A flat expanded pattern can become a deeply recursive compiler AST. */
enum { MAX_EXPANSION_DEPTH = 64, MAX_EXPANDED_BYTES = 8 * 1024 };

struct definition {
    struct definition *next;
    size_t name_length;
    /* The NUL-terminated name, followed by the NUL-terminated ERE fragment. */
    char text[];
};

struct chomsky3_regex_extensions {
    struct definition *definitions;
};

static bool name_start(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool name_continue(char c) {
    return name_start(c) || (c >= '0' && c <= '9');
}

static const struct definition *find_definition(
    const chomsky3_regex_extensions_t *extensions, const char *name, size_t length
) {
    for (const struct definition *entry = extensions->definitions; entry; entry = entry->next) {
        if (entry->name_length == length && memcmp(entry->text, name, length) == 0) {
            return entry;
        }
    }
    return NULL;
}

chomsky3_regex_extensions_t *chomsky3_regex_extensions_new(void) {
    return calloc(1, sizeof(chomsky3_regex_extensions_t));
}

void chomsky3_regex_extensions_free(chomsky3_regex_extensions_t *extensions) {
    if (!extensions) {
        return;
    }
    while (extensions->definitions) {
        struct definition *entry = extensions->definitions;
        extensions->definitions = entry->next;
        free(entry);
    }
    free(extensions);
}

chomsky3_error_t chomsky3_regex_extensions_define(
    chomsky3_regex_extensions_t *extensions, const char *name, const char *fragment
) {
    if (!extensions || !name || !name_start(*name) || !fragment || !*fragment) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    size_t name_length = 1;
    while (name_continue(name[name_length])) {
        ++name_length;
    }
    if (name[name_length]) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (find_definition(extensions, name, name_length)) {
        return CHOMSKY3_ERROR_REGEX_DUPLICATE_DEFINITION;
    }
    size_t fragment_length = strlen(fragment);
    if (name_length > MAX_EXPANDED_BYTES || fragment_length > MAX_EXPANDED_BYTES) {
        return CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE;
    }

    struct definition *entry = malloc(sizeof(*entry) + name_length + fragment_length + 2);
    if (!entry) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    entry->next = extensions->definitions;
    entry->name_length = name_length;
    memcpy(entry->text, name, name_length + 1);
    memcpy(entry->text + name_length + 1, fragment, fragment_length + 1);
    extensions->definitions = entry;
    return CHOMSKY3_OK;
}

struct expansion {
    char *text;
    size_t length;
    size_t capacity;
    const struct definition *active[MAX_EXPANSION_DEPTH];
};

static chomsky3_error_t append(struct expansion *output, const char *text, size_t length) {
    if (length > MAX_EXPANDED_BYTES - output->length) {
        return CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE;
    }
    size_t required = output->length + length + 1;
    if (required > output->capacity) {
        size_t capacity = output->capacity ? 2 * output->capacity : 64;
        if (capacity < required) {
            capacity = required;
        }
        char *larger = realloc(output->text, capacity);
        if (!larger) {
            return CHOMSKY3_ERROR_OUT_OF_MEMORY;
        }
        output->text = larger;
        output->capacity = capacity;
    }
    memcpy(output->text + output->length, text, length);
    output->length += length;
    output->text[output->length] = '\0';
    return CHOMSKY3_OK;
}

/* Find the end of an ERE bracket class. A leading ']' is a class member. */
static const char *class_end(const char *p) {
    if (*p == '^') {
        ++p;
    }
    if (*p == ']') {
        ++p;
    }
    while (*p && *p != ']') {
        if (*p++ == '\\' && *p) {
            ++p;
        }
    }
    return *p ? p + 1 : NULL;
}

static chomsky3_error_t expand(
    const chomsky3_regex_extensions_t *extensions, const char *pattern,
    struct expansion *output, size_t depth
) {
    const char *literal = pattern;
    const char *p = pattern;
    size_t groups = 0;
    while (*p) {
        char c = *p++;
        if (c == '\\') {
            if (!*p) {
                return CHOMSKY3_ERROR_PARSE_UNEXPECTED_END;
            }
            ++p;
        } else if (c == '[') {
            p = class_end(p);
            if (!p) {
                return CHOMSKY3_ERROR_PARSE_UNMATCHED_BRACKET;
            }
        } else if (c == '(') {
            ++groups;
        } else if (c == ')') {
            if (!groups) {
                return CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN;
            }
            --groups;
        } else if (c == '{' && name_start(*p)) {
            const char *name = p++;
            while (name_continue(*p)) {
                ++p;
            }
            if (*p != '}') {
                return CHOMSKY3_ERROR_PARSE_SYNTAX;
            }
            const struct definition *entry = find_definition(extensions, name, (size_t)(p - name));
            if (!entry) {
                return CHOMSKY3_ERROR_REGEX_UNDEFINED_DEFINITION;
            }
            for (size_t i = 0; i < depth; ++i) {
                if (output->active[i] == entry) {
                    return CHOMSKY3_ERROR_REGEX_CYCLIC_DEFINITION;
                }
            }
            if (depth == MAX_EXPANSION_DEPTH) {
                return CHOMSKY3_ERROR_PARSE_RECURSION_LIMIT;
            }
            CHOMSKY3_RETURN_IF_ERROR(append(output, literal, (size_t)((name - 1) - literal)));
            CHOMSKY3_RETURN_IF_ERROR(append(output, "(?:", 3));
            output->active[depth] = entry;
            CHOMSKY3_RETURN_IF_ERROR(expand(extensions, entry->text + entry->name_length + 1,
                                          output, depth + 1));
            CHOMSKY3_RETURN_IF_ERROR(append(output, ")", 1));
            literal = ++p;
        }
    }
    if (groups) {
        return CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN;
    }
    return append(output, literal, (size_t)(p - literal));
}

char *chomsky3_regex_extensions_expand(
    const chomsky3_regex_extensions_t *extensions, const char *pattern,
    chomsky3_error_t *error
) {
    struct expansion output = {0};
    chomsky3_error_t status = CHOMSKY3_ERROR_INVALID_ARGUMENT;
    if (extensions && pattern) {
        status = expand(extensions, pattern, &output, 0);
    }
    if (error) {
        *error = status;
    }
    if (status != CHOMSKY3_OK) {
        free(output.text);
        return NULL;
    }
    return output.text;
}

void chomsky3_regex_extensions_free_pattern(char *pattern) {
    free(pattern);
}
