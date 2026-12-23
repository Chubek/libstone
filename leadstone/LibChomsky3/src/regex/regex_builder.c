#include "chomsky3/regex_builder.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    EMPTY_BRANCH,
    REPEATABLE,
    NOT_REPEATABLE,
} branch_tail_t;

struct chomsky3_regex_builder {
    char *pattern;
    size_t length;
    size_t capacity;
    size_t open_groups;
    uint32_t captures;
    branch_tail_t tail;
};

chomsky3_regex_builder_t *chomsky3_regex_builder_new(void) {
    return calloc(1, sizeof(chomsky3_regex_builder_t));
}

void chomsky3_regex_builder_free(chomsky3_regex_builder_t *builder) {
    if (builder) {
        free(builder->pattern);
        free(builder);
    }
}

static chomsky3_error_t reserve(chomsky3_regex_builder_t *builder, size_t extra) {
    if (extra > (size_t)PTRDIFF_MAX - builder->length - 1) {
        return CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE;
    }
    size_t needed = builder->length + extra + 1;
    if (needed <= builder->capacity) {
        return CHOMSKY3_OK;
    }

    size_t capacity = builder->capacity ? builder->capacity : 32;
    while (capacity < needed) {
        capacity = capacity > (size_t)PTRDIFF_MAX / 2 ? needed : capacity * 2;
    }
    char *pattern = realloc(builder->pattern, capacity);
    if (!pattern) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    builder->pattern = pattern;
    builder->capacity = capacity;
    return CHOMSKY3_OK;
}

static void finish_append(chomsky3_regex_builder_t *builder, char *end,
                          branch_tail_t tail) {
    *end = '\0';
    builder->length = (size_t)(end - builder->pattern);
    builder->tail = tail;
}

static chomsky3_error_t append(chomsky3_regex_builder_t *builder,
                              const char *text, branch_tail_t tail) {
    size_t length = strlen(text);
    chomsky3_error_t error = reserve(builder, length);
    if (error == CHOMSKY3_OK) {
        char *start = builder->pattern + builder->length;
        memcpy(start, text, length);
        finish_append(builder, start + length, tail);
    }
    return error;
}

static char *write_hex_byte(char *output, unsigned char byte) {
    static const char digits[] = "0123456789ABCDEF";
    *output++ = '\\';
    *output++ = 'x';
    *output++ = digits[byte >> 4];
    *output++ = digits[byte & 15];
    return output;
}

chomsky3_error_t chomsky3_regex_builder_literal(
    chomsky3_regex_builder_t *builder, const char *bytes, size_t length) {
    if (!builder || (!bytes && length)) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (length == 0) {
        return CHOMSKY3_OK;
    }
    if (length > ((size_t)PTRDIFF_MAX - 5) / 4) {
        return CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE;
    }

    bool grouped = length > 1;
    size_t max_length = 4 * length + (grouped ? 4 : 0);
    /* Encode before growing the builder: bytes may point to its current ERE. */
    char buffer[128];
    char *text = max_length < sizeof(buffer) ? buffer : malloc(max_length + 1);
    if (!text) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    char *output = text;
    if (grouped) {
        memcpy(output, "(?:", 3);
        output += 3;
    }
    for (size_t i = 0; i < length; ++i) {
        unsigned char byte = (unsigned char)bytes[i];
        /* Escape digits as well, so they cannot extend a preceding \N. */
        if (byte < ' ' || byte > '~' || (byte >= '0' && byte <= '9') ||
            strchr("\\.^$|?*+()[]{}", byte)) {
            output = write_hex_byte(output, byte);
        } else {
            *output++ = (char)byte;
        }
    }
    if (grouped) {
        *output++ = ')';
    }
    *output = '\0';
    chomsky3_error_t error = append(builder, text, REPEATABLE);
    if (text != buffer) {
        free(text);
    }
    return error;
}

chomsky3_error_t chomsky3_regex_builder_char_class(
    chomsky3_regex_builder_t *builder, const chomsky3_regex_byte_range_t *ranges,
    size_t count, bool negated) {
    if (!builder || !ranges || count == 0) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (count > ((size_t)PTRDIFF_MAX - 4) / 9) {
        return CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE;
    }
    for (size_t i = 0; i < count; ++i) {
        if (ranges[i].first > ranges[i].last) {
            return CHOMSKY3_ERROR_PARSE_INVALID_RANGE;
        }
    }
    chomsky3_error_t error = reserve(builder, count * 9 + 3);
    if (error != CHOMSKY3_OK) {
        return error;
    }
    char *output = builder->pattern + builder->length;
    *output++ = '[';
    if (negated) {
        *output++ = '^';
    }
    for (size_t i = 0; i < count; ++i) {
        output = write_hex_byte(output, ranges[i].first);
        if (ranges[i].first != ranges[i].last) {
            *output++ = '-';
            output = write_hex_byte(output, ranges[i].last);
        }
    }
    *output++ = ']';
    finish_append(builder, output, REPEATABLE);
    return CHOMSKY3_OK;
}

chomsky3_error_t chomsky3_regex_builder_token(
    chomsky3_regex_builder_t *builder, chomsky3_regex_token_t token) {
    static const struct {
        const char *text;
        branch_tail_t tail;
    } tokens[] = {
        [CHOMSKY3_REGEX_TOKEN_DOT] = {".", REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_START] = {"^", NOT_REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_END] = {"$", NOT_REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_WORD_BOUNDARY] = {"\\b", NOT_REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_NON_WORD_BOUNDARY] = {"\\B", NOT_REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_DIGIT] = {"\\d", REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_NON_DIGIT] = {"\\D", REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_WORD] = {"\\w", REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_NON_WORD] = {"\\W", REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_SPACE] = {"\\s", REPEATABLE},
        [CHOMSKY3_REGEX_TOKEN_NON_SPACE] = {"\\S", REPEATABLE},
    };
    if (!builder || (unsigned)token >= sizeof(tokens) / sizeof(tokens[0])) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    return append(builder, tokens[token].text, tokens[token].tail);
}

chomsky3_error_t chomsky3_regex_builder_begin_group(
    chomsky3_regex_builder_t *builder, bool capturing) {
    if (!builder) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (capturing && builder->captures == UINT32_MAX) {
        return CHOMSKY3_ERROR_LIMIT_CAPTURE_GROUPS;
    }
    chomsky3_error_t error = append(builder, capturing ? "(" : "(?:", EMPTY_BRANCH);
    if (error == CHOMSKY3_OK) {
        ++builder->open_groups;
        if (capturing) {
            ++builder->captures;
        }
    }
    return error;
}

chomsky3_error_t chomsky3_regex_builder_end_group(chomsky3_regex_builder_t *builder) {
    if (!builder) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (!builder->open_groups) {
        return CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN;
    }
    if (builder->tail == EMPTY_BRANCH) {
        return builder->pattern[builder->length - 1] == '|'
            ? CHOMSKY3_ERROR_PARSE_SYNTAX : CHOMSKY3_ERROR_PARSE_EMPTY_GROUP;
    }

    chomsky3_error_t error = append(builder, ")", REPEATABLE);
    if (error == CHOMSKY3_OK) {
        --builder->open_groups;
    }
    return error;
}

chomsky3_error_t chomsky3_regex_builder_alternate(chomsky3_regex_builder_t *builder) {
    if (!builder) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (builder->tail == EMPTY_BRANCH) {
        return CHOMSKY3_ERROR_PARSE_SYNTAX;
    }
    return append(builder, "|", EMPTY_BRANCH);
}

chomsky3_error_t chomsky3_regex_builder_backref(
    chomsky3_regex_builder_t *builder, uint32_t group_id) {
    if (!builder) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (!group_id || group_id > builder->captures) {
        return CHOMSKY3_ERROR_PARSE_INVALID_BACKREF;
    }
    char text[sizeof("\\4294967295")];
    snprintf(text, sizeof(text), "\\%" PRIu32, group_id);
    return append(builder, text, REPEATABLE);
}

chomsky3_error_t chomsky3_regex_builder_repeat(
    chomsky3_regex_builder_t *builder, uint32_t min, uint32_t max, bool greedy) {
    if (!builder) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (builder->tail != REPEATABLE || min > max) {
        return CHOMSKY3_ERROR_PARSE_INVALID_QUANTIFIER;
    }

    char text[sizeof("{4294967295,4294967295}?")];
    const char *suffix = greedy ? "" : "?";
    if (max == UINT32_MAX) {
        snprintf(text, sizeof(text), "{%" PRIu32 ",}%s", min, suffix);
    } else if (min == max) {
        snprintf(text, sizeof(text), "{%" PRIu32 "}%s", min, suffix);
    } else {
        snprintf(text, sizeof(text), "{%" PRIu32 ",%" PRIu32 "}%s", min, max, suffix);
    }
    return append(builder, text, NOT_REPEATABLE);
}

const char *chomsky3_regex_builder_pattern(
    const chomsky3_regex_builder_t *builder, chomsky3_error_t *error) {
    chomsky3_error_t status = CHOMSKY3_OK;
    if (!builder) {
        status = CHOMSKY3_ERROR_INVALID_ARGUMENT;
    } else if (builder->open_groups) {
        status = CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN;
    } else if (builder->length && builder->tail == EMPTY_BRANCH) {
        status = CHOMSKY3_ERROR_PARSE_SYNTAX;
    }
    if (error) {
        *error = status;
    }
    if (status != CHOMSKY3_OK) {
        return NULL;
    }
    return builder->pattern ? builder->pattern : "";
}

chomsky3_pattern_t *chomsky3_regex_builder_compile(
    const chomsky3_regex_builder_t *builder, chomsky3_context_t *ctx,
    chomsky3_target_t target, chomsky3_flags_t flags, chomsky3_error_t *error) {
    const char *pattern = chomsky3_regex_builder_pattern(builder, error);
    return pattern ? chomsky3_compile(ctx, pattern, target, flags, error) : NULL;
}
