#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tree_sitter/api.h>

const TSLanguage *tree_sitter_sml(void);

enum { source_limit = 8 * 1024 * 1024, node_limit = 100000, depth_limit = 256 };

struct projection {
    const unsigned char *source;
    uint32_t length;
    uint32_t next_id;
    bool concrete;
};

static void hex(const unsigned char *bytes, uint32_t size)
{
    static const char digits[] = "0123456789abcdef";
    if (!size) {
        putchar('-');
        return;
    }
    for (uint32_t i = 0; i < size; ++i) {
        putchar(digits[bytes[i] >> 4]);
        putchar(digits[bytes[i] & 15]);
    }
}

static int syntax_error(uint32_t offset, const char *message)
{
    printf("SHIBA30-TREE/1\nERROR\t%u\t", offset);
    hex((const unsigned char *)message, (uint32_t)strlen(message));
    putchar('\n');
    return 0;
}

static int host_error(const char *message)
{
    fprintf(stderr, "%s\n", message);
    return 1;
}

/* Shiba node texts are NUL-free UTF-8. Reject invalid input before Tree-sitter
   can recover over a bad byte and before taking any source slices. */
static uint32_t valid_prefix(const unsigned char *source, uint32_t length)
{
    uint32_t i = 0;
    while (i < length) {
        unsigned lead = source[i];
        uint32_t count;
        uint32_t code;
        uint32_t minimum;
        if (lead == 0) return i;
        if (lead < 0x80) {
            ++i;
            continue;
        }
        if (lead >= 0xc2 && lead <= 0xdf) {
            count = 2;
            code = lead & 0x1f;
            minimum = 0x80;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            count = 3;
            code = lead & 0x0f;
            minimum = 0x800;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            count = 4;
            code = lead & 7;
            minimum = 0x10000;
        } else {
            return i;
        }
        if (count > length - i) return i;
        for (uint32_t j = 1; j < count; ++j) {
            unsigned byte = source[i + j];
            if ((byte & 0xc0) != 0x80) return i;
            code = (code << 6) | (byte & 0x3f);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            return i;
        i += count;
    }
    return length;
}

static void emit_node(TSTreeCursor *cursor, struct projection *out, uint32_t depth)
{
    TSNode node = ts_tree_cursor_current_node(cursor);
    uint32_t count = 0;
    uint32_t capacity = ts_node_child_count(node);
    uint32_t *children = capacity ? malloc(capacity * sizeof(*children)) : NULL;
    if (depth > depth_limit || (capacity && !children)) {
        free(children);
        exit(host_error("Standard ML tree exceeds the projection limits"));
    }
    if (ts_tree_cursor_goto_first_child(cursor)) {
        do {
            TSNode child = ts_tree_cursor_current_node(cursor);
            if (out->concrete || (ts_node_is_named(child) && !ts_node_is_extra(child))) {
                emit_node(cursor, out, depth + 1);
                children[count++] = out->next_id - 1;
            }
        } while (ts_tree_cursor_goto_next_sibling(cursor));
        ts_tree_cursor_goto_parent(cursor);
    }

    uint32_t begin = depth == 1 ? 0 : ts_node_start_byte(node);
    uint32_t end = depth == 1 ? out->length : ts_node_end_byte(node);
    const char *kind = ts_node_is_named(node) ? ts_node_type(node) : "token";
    printf("N\t%s\t%u\t%u\t", kind, begin, end);
    if (depth > 1 && !capacity)
        hex(out->source + begin, end - begin);
    else
        putchar('-');
    putchar('\t');
    if (!count) putchar('-');
    for (uint32_t i = 0; i < count; ++i)
        printf("%s%u", i ? "," : "", children[i]);
    putchar('\n');
    free(children);
    ++out->next_id;
}

static void emit_tree(TSNode root, const unsigned char *source, uint32_t length, bool concrete)
{
    TSTreeCursor cursor = ts_tree_cursor_new(root);
    struct projection output = {source, length, 0, concrete};
    puts(concrete ? "CST" : "AST");
    emit_node(&cursor, &output, 1);
    printf("R\t%u\n", output.next_id - 1);
    ts_tree_cursor_delete(&cursor);
}

static int report_parse_error(TSNode node)
{
    while (!ts_node_is_missing(node) && !ts_node_is_error(node)) {
        uint32_t count = ts_node_child_count(node);
        uint32_t i;
        for (i = 0; i < count; ++i) {
            TSNode child = ts_node_child(node, i);
            if (ts_node_has_error(child) || ts_node_is_missing(child)) {
                node = child;
                break;
            }
        }
        if (i == count) break;
    }

    const char *message = "invalid Standard ML syntax";
    char missing[320];
    if (ts_node_is_missing(node)) {
        snprintf(missing, sizeof(missing), "expected '%s' in Standard ML source", ts_node_type(node));
        message = missing;
    }
    return syntax_error(ts_node_start_byte(node), message);
}

static TSNode first_rule(TSNode node)
{
    uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i) {
        TSNode child = ts_node_named_child(node, i);
        if (!ts_node_is_extra(child)) return child;
    }
    return (TSNode){0};
}

static bool has_kind(TSNode node, const char *kind)
{
    return !ts_node_is_null(node) && strcmp(ts_node_type(node), kind) == 0;
}

static TSNode invalid_layered_pattern(TSNode root)
{
    TSTreeCursor cursor = ts_tree_cursor_new(root);
    TSNode invalid = {0};
    do {
        TSNode node = ts_tree_cursor_current_node(&cursor);
        if (has_kind(node, "as_pat")) {
            TSNode binding = first_rule(node);
            if (has_kind(binding, "typed_pat")) binding = first_rule(binding);
            if (!has_kind(binding, "vid_pat") ||
                !has_kind(first_rule(first_rule(binding)), "vid")) {
                invalid = node;
                break;
            }
        }
        if (ts_tree_cursor_goto_first_child(&cursor)) continue;
        while (!ts_tree_cursor_goto_next_sibling(&cursor)) {
            if (!ts_tree_cursor_goto_parent(&cursor)) goto done;
        }
    } while (true);

done:
    ts_tree_cursor_delete(&cursor);
    return invalid;
}

int main(void)
{
    unsigned char *source = malloc(source_limit + 1u);
    if (!source) return host_error("could not allocate Standard ML input");
    uint32_t length = (uint32_t)fread(source, 1, source_limit + 1u, stdin);
    if (ferror(stdin) || length > source_limit) {
        free(source);
        return host_error("could not read Standard ML source within the input limit");
    }
    uint32_t valid = valid_prefix(source, length);
    if (valid < length) {
        free(source);
        return syntax_error(valid, "Standard ML source must be NUL-free UTF-8");
    }

    TSParser *parser = ts_parser_new();
    TSTree *tree = NULL;
    if (parser && ts_parser_set_language(parser, tree_sitter_sml()))
        tree = ts_parser_parse_string(parser, NULL, (const char *)source, length);

    int status = 0;
    if (!tree) {
        status = host_error("could not parse with Tree-sitter; check its runtime and grammar ABI");
    } else {
        TSNode root = ts_tree_root_node(tree);
        TSNode last = length ? ts_node_descendant_for_byte_range(root, length - 1, length) : root;
        if (has_kind(last, "unterminated_comment")) {
            status = syntax_error(ts_node_start_byte(last), "unterminated Standard ML block comment");
        } else if (ts_node_has_error(root)) {
            status = report_parse_error(root);
        } else if (ts_node_descendant_count(root) > node_limit) {
            status = host_error("Standard ML tree exceeds the node limit");
        } else {
            TSNode invalid = invalid_layered_pattern(root);
            if (!ts_node_is_null(invalid)) {
                status = syntax_error(ts_node_start_byte(invalid),
                                      "expected an unqualified identifier before 'as'");
            } else {
                puts("SHIBA30-TREE/1");
                emit_tree(root, source, length, false);
                emit_tree(root, source, length, true);
            }
        }
    }
    if (tree) ts_tree_delete(tree);
    if (parser) ts_parser_delete(parser);
    free(source);
    return status || fflush(stdout) == EOF;
}
