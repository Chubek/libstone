#ifndef SKEMATA_PARSER_BRIDGE_H
#define SKEMATA_PARSER_BRIDGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Keep the generated ASDL C11 header on the C side of the frontend. */
typedef struct skml_parse_tree skml_parse_tree;

typedef struct {
    size_t offset;
    const char *message;
} skml_parse_error;

typedef struct {
    const char *data;
    size_t length;
} skml_text_view;

typedef struct {
    skml_text_view key;
    skml_text_view value;
    size_t offset;
} skml_aspect_view;

skml_parse_tree *skml_parse_tree_create(const char *input, skml_parse_error *error);
void skml_parse_tree_destroy(skml_parse_tree *tree);
skml_text_view skml_parse_tree_name(const skml_parse_tree *tree);
size_t skml_parse_tree_aspect_count(const skml_parse_tree *tree);
skml_aspect_view skml_parse_tree_aspect(const skml_parse_tree *tree, size_t index);

#ifdef __cplusplus
}
#endif

#endif
