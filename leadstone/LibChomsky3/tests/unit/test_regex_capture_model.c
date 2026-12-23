/* Standalone: cc -std=c11 -Iinclude tests/unit/test_regex_capture_model.c
 *             src/regex/ere.c -o /tmp/opencode/test_regex_capture_model
 *             && /tmp/opencode/test_regex_capture_model
 */
#include "chomsky3/regex.h"
#include <assert.h>
#include <string.h>

static chomsky3_regex_t *parse(const char *pattern) {
    chomsky3_regex_t *regex = chomsky3_regex_new(pattern, strlen(pattern));
    assert(regex);
    return regex;
}

static void collect(const chomsky3_regex_node_t *node, unsigned *groups,
                    unsigned *refs) {
    if (!node) return;
    if (node->type == CHOMSKY3_NODE_GROUP) {
        assert(node->data.group_id < 8);
        ++groups[node->data.group_id];
    } else if (node->type == CHOMSKY3_NODE_BACKREF) {
        assert(node->data.backref_id < 8);
        ++refs[node->data.backref_id];
    }
    collect(node->left, groups, refs);
    collect(node->right, groups, refs);
}

int main(void) {
    unsigned groups[8] = {0}, refs[8] = {0};
    chomsky3_regex_t *regex = parse("(a(?:b(c)))(?=(d))(e)\\1\\2\\3\\4");
    assert(regex->parse_error == CHOMSKY3_OK);
    assert(regex->num_groups == 4);
    collect(regex->root, groups, refs);
    for (unsigned i = 1; i <= 4; ++i) {
        assert(groups[i] == 1);
        assert(refs[i] == 1);
    }
    assert(groups[0] == 0 && refs[0] == 0);
    chomsky3_regex_free(regex);

    regex = parse("(a)\\2");
    assert(regex->parse_error == CHOMSKY3_ERROR_PARSE_INVALID_BACKREF);
    chomsky3_regex_free(regex);

    regex = parse("(?:a)(b)");
    assert(regex->parse_error == CHOMSKY3_OK);
    assert(regex->num_groups == 1);
    chomsky3_regex_free(regex);
    return 0;
}
