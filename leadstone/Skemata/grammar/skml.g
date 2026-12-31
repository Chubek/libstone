%{
#include "parser_bridge.h"
#include "skml_ast.h"

typedef struct skml_aspect_link {
    skml_aspect_t aspect;
    struct skml_aspect_link *previous;
} skml_aspect_link;

struct skml_parse_tree {
    skml_arena arena;
    skml_format_spec_t root;
};

typedef struct {
    skml_arena *arena;
    skml_aspect_link *last;
    size_t count;
    skml_parse_error error;
} skml_parse_context;

/* Aurocks actions have no user-data parameter. Each call installs its own
 * context, and the parser evaluates actions only for the accepted tree. */
static _Thread_local skml_parse_context *skml_context;

static skml_string_t *skml_string_token(char *token, size_t offset)
{
    skml_parse_context *context = skml_context;
    skml_string_t *value = NULL;
    if (context && !context->error.message) {
        size_t end = strlen(token) - 1;
        size_t written = 0;
        char *data = skml_arena_alloc(context->arena, end);

        for (size_t i = 1; data && i < end; ++i) {
            char byte = token[i];
            if (byte == '\\') {
                switch (token[++i]) {
                case '"': byte = '"'; break;
                case '\\': byte = '\\'; break;
                case 'b': byte = '\b'; break;
                case 'f': byte = '\f'; break;
                case 'n': byte = '\n'; break;
                case 'r': byte = '\r'; break;
                case 't': byte = '\t'; break;
                default:
                    context->error = (skml_parse_error){offset + i - 1, "invalid string escape"};
                    data = NULL;
                    break;
                }
            }
            if (data)
                data[written++] = byte;
        }
        if (data) {
            data[written] = '\0';
            value = skml_arena_alloc(context->arena, sizeof(*value));
            if (value)
                *value = skml_string_view(data, written);
        }
    }
    aurocks_free(token);
    return value;
}

static skml_aspect_t skml_aspect_token(char *key, const skml_string_t *value, size_t offset)
{
    skml_aspect_t aspect = NULL;
    if (skml_context && value) {
        skml_arena *arena = skml_context->arena;
        skml_string_t name = skml_string_copy(arena, key, strlen(key));
        aspect = skml_make_aspect(arena, name, *value, (skml_int_t)offset);
    }
    aurocks_free(key);
    return aspect;
}

static void skml_append_aspect(skml_aspect_t aspect)
{
    if (aspect) {
        skml_aspect_link *link = skml_arena_alloc(skml_context->arena, sizeof(*link));
        if (link) {
            *link = (skml_aspect_link){aspect, skml_context->last};
            skml_context->last = link;
            ++skml_context->count;
        }
    }
}

static skml_format_spec_t skml_format_token(char *name)
{
    skml_parse_context *context = skml_context;
    skml_format_spec_t format = NULL;
    if (context && !context->error.message) {
        skml_string_t format_name = skml_string_copy(context->arena, name, strlen(name));
        skml_aspect_seq aspects = skml_aspect_seq_new(context->arena, context->count);
        skml_aspect_link *link = context->last;
        for (size_t i = aspects.length; i > 0; --i) {
            aspects.items[i - 1] = link->aspect;
            link = link->previous;
        }
        format = skml_make_format_spec(context->arena, format_name, aspects);
    }
    aurocks_free(name);
    return format;
}
%}

%start skml_document
%backend portable
%skip /([[:space:]]|#[^\r\n]*)+/

%%

skml_document: /format\b/ /[A-Za-z_][A-Za-z_0-9]*/ '{' aspects '}'
    { $$ = skml_format_token($2); };

aspects: %empty
       | aspects aspect { skml_append_aspect($2); }
       ;

aspect: /[A-Za-z_][A-Za-z_0-9]*/ '=' quoted ';'
    { $$ = skml_aspect_token($1, $3, $OFFSET); };

quoted: /"([^"\\[:cntrl:]]|\\[^\r\n])*"/
    { $$ = skml_string_token($TOKEN, $OFFSET); };

%%

skml_parse_tree *skml_parse_tree_create(const char *input, skml_parse_error *error)
{
    skml_parse_tree *tree = malloc(sizeof(*tree));
    if (!tree) {
        *error = (skml_parse_error){0, "could not allocate syntax tree"};
        return NULL;
    }

    skml_arena_init(&tree->arena);
    skml_parse_context context = {&tree->arena, NULL, 0, {0, NULL}};
    skml_parse_context *previous_context = skml_context;
    skml_context = &context;
    tree->root = parse_skml_document(input);
    const char *syntax_error = parse_skml_document_error();
    skml_context = previous_context;

    if (tree->root)
        return tree;

    if (context.error.message)
        *error = context.error;
    else if (syntax_error)
        *error = (skml_parse_error){(size_t)(syntax_error - input), "syntax error"};
    else
        *error = (skml_parse_error){0, "could not allocate syntax tree"};
    skml_parse_tree_destroy(tree);
    return NULL;
}

void skml_parse_tree_destroy(skml_parse_tree *tree)
{
    skml_arena_destroy(&tree->arena);
    free(tree);
}

static skml_text_view skml_as_text(skml_string_t value)
{
    return (skml_text_view){value.data, value.length};
}

skml_text_view skml_parse_tree_name(const skml_parse_tree *tree)
{
    return skml_as_text(tree->root->name);
}

size_t skml_parse_tree_aspect_count(const skml_parse_tree *tree)
{
    return tree->root->aspects.length;
}

skml_aspect_view skml_parse_tree_aspect(const skml_parse_tree *tree, size_t index)
{
    skml_aspect_t aspect = tree->root->aspects.items[index];
    return (skml_aspect_view){
        skml_as_text(aspect->key), skml_as_text(aspect->value), (size_t)aspect->offset
    };
}
