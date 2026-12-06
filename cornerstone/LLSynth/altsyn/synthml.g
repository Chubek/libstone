/*
 * SynthML: an alternative concrete syntax for LLSynth.
 *
 * The grammar is scannerless.  Spaces and tabs are skipped globally; newlines
 * and comments are explicit layout so action bodies can retain their line
 * structure.  Braced action bodies are captured with a balanced-brace
 * subgrammar and returned as text to the AST.
 */

%{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "synthml_ast.h"

static synthml_arena g_synthml_arena;
static const char *g_synthml_input;

void synthml_set_input(const char *text) { g_synthml_input = text; }
synthml_arena *synthml_arena_get(void) { return &g_synthml_arena; }

typedef struct synthml_list {
    void **items;
    size_t length;
    size_t capacity;
} synthml_list;

static synthml_list *synthml_list_new(void)
{
    synthml_list *list = (synthml_list *)calloc(1, sizeof(*list));
    return list;
}

static void synthml_list_push(synthml_list *list, void *item)
{
    if (!list) return;
    if (list->length == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 8;
        void **items = (void **)realloc(list->items, capacity * sizeof(*items));
        if (!items) return;
        list->items = items;
        list->capacity = capacity;
    }
    list->items[list->length++] = item;
}

static void synthml_list_free(synthml_list *list)
{
    if (!list) return;
    free(list->items);
    free(list);
}

static char *synthml_copy_text(const char *text, size_t length)
{
    char *copy = (char *)synthml_arena_alloc(&g_synthml_arena, length + 1);
    if (!copy) return NULL;
    if (length) memcpy(copy, text, length);
    copy[length] = 0;
    return copy;
}

static char *synthml_take(char *token)
{
    char *copy;
    size_t length;
    if (!token) return synthml_copy_text("", 0);
    length = strlen(token);
    copy = synthml_copy_text(token, length);
    free(token);
    return copy;
}

static char *synthml_take_trimmed(char *token)
{
    size_t begin = 0, end, length;
    char *copy;
    if (!token) return synthml_copy_text("", 0);
    end = strlen(token);
    while (begin < end && isspace((unsigned char)token[begin])) begin++;
    while (end > begin && isspace((unsigned char)token[end - 1])) end--;
    length = end - begin;
    copy = synthml_copy_text(token + begin, length);
    free(token);
    return copy;
}

static char *synthml_take_unquoted(char *token)
{
    size_t length;
    char *copy;
    if (!token) return synthml_copy_text("", 0);
    length = strlen(token);
    if (length >= 2) copy = synthml_copy_text(token + 1, length - 2);
    else copy = synthml_copy_text("", 0);
    free(token);
    return copy;
}

static char *synthml_take_unslashed(char *token)
{
    size_t length;
    char *copy;
    if (!token) return synthml_copy_text("", 0);
    length = strlen(token);
    if (length >= 2) copy = synthml_copy_text(token + 1, length - 2);
    else copy = synthml_copy_text("", 0);
    free(token);
    return copy;
}

static char *synthml_concat2(const char *a, const char *b)
{
    size_t na = a ? strlen(a) : 0, nb = b ? strlen(b) : 0;
    char *copy = (char *)synthml_arena_alloc(&g_synthml_arena, na + nb + 1);
    if (!copy) return NULL;
    if (na) memcpy(copy, a, na);
    if (nb) memcpy(copy + na, b, nb);
    copy[na + nb] = 0;
    return copy;
}

static char *synthml_concat3(const char *a, const char *b, const char *c)
{
    char *head = synthml_concat2(a, b);
    return synthml_concat2(head, c);
}

static synthml_location_t synthml_location(size_t offset)
{
    size_t i;
    long line = 1, column = 1;
    if (g_synthml_input) {
        for (i = 0; i < offset && g_synthml_input[i]; i++) {
            if (g_synthml_input[i] == '\n') { line++; column = 1; }
            else column++;
        }
    }
    return synthml_make_location(&g_synthml_arena, (synthml_int_t)offset,
                                 (synthml_int_t)line, (synthml_int_t)column);
}

static synthml_string_t synthml_s(const char *text)
{
    return synthml_string_view(text ? text : "", text ? strlen(text) : 0);
}

static synthml_string_opt synthml_some(const char *text)
{
    return synthml_string_some(synthml_s(text));
}

static synthml_string_opt synthml_none(void)
{
    return synthml_string_none();
}

static synthml_string_seq synthml_strings(synthml_list *list)
{
    synthml_string_seq seq = synthml_string_seq_new(&g_synthml_arena, list ? list->length : 0);
    size_t i;
    for (i = 0; i < seq.length; i++) {
        const char *text = (const char *)list->items[i];
        seq.items[i] = synthml_s(text);
    }
    synthml_list_free(list);
    return seq;
}

static synthml_declaration_seq synthml_declarations(synthml_list *list)
{
    synthml_declaration_seq seq = synthml_declaration_seq_new(&g_synthml_arena, list ? list->length : 0);
    size_t i;
    for (i = 0; i < seq.length; i++) seq.items[i] = (synthml_declaration_t)list->items[i];
    synthml_list_free(list);
    return seq;
}

static synthml_member_seq synthml_members(synthml_list *list)
{
    synthml_member_seq seq = synthml_member_seq_new(&g_synthml_arena, list ? list->length : 0);
    size_t i;
    for (i = 0; i < seq.length; i++) seq.items[i] = (synthml_member_t)list->items[i];
    synthml_list_free(list);
    return seq;
}

static synthml_facet_seq synthml_facets(synthml_list *list)
{
    synthml_facet_seq seq = synthml_facet_seq_new(&g_synthml_arena, list ? list->length : 0);
    size_t i;
    for (i = 0; i < seq.length; i++) seq.items[i] = (synthml_facet_t)list->items[i];
    synthml_list_free(list);
    return seq;
}

static synthml_ir_op_seq synthml_ops(synthml_list *list)
{
    synthml_ir_op_seq seq = synthml_ir_op_seq_new(&g_synthml_arena, list ? list->length : 0);
    size_t i;
    for (i = 0; i < seq.length; i++) seq.items[i] = (synthml_ir_op_t)list->items[i];
    synthml_list_free(list);
    return seq;
}
%}

%start synthml_file

%skip /[ \t]+/

synthml_file:
    layout decl_list
    {
        $$ = synthml_make_file(&g_synthml_arena, synthml_declarations((synthml_list *)$2),
                               synthml_location(0));
    }
    ;

decl_list:
    %empty
    {
        $$ = synthml_list_new();
    }
    | decl_list decl
    {
        $$ = $1;
        synthml_list_push((synthml_list *)$1, $2);
    }
    ;

decl:
    decl_body semi_opt layout
    {
        $$ = $1;
    }
    ;

semi_opt:
    %empty { $$ = NULL; }
    | ';' { $$ = NULL; }
    ;

layout:
    %empty
    {
        $$ = NULL;
    }
    | layout_item layout
    {
        $$ = NULL;
    }
    ;

layout_item:
    nl
    {
        $$ = NULL;
    }
    | line_comment
    {
        $$ = NULL;
    }
    ;

nl: /\r?\n/ ;
line_comment: /#[^\n]*/ | /\/\/[^\n]*/ ;

decl_body:
    import_decl        { $$ = $1; }
    | language_decl    { $$ = $1; }
    | summary_decl     { $$ = $1; }
    | version_decl     { $$ = $1; }
    | start_decl       { $$ = $1; }
    | option_decl      { $$ = $1; }
    | precedence_decl  { $$ = $1; }
    | skip_decl        { $$ = $1; }
    | token_decl       { $$ = $1; }
    | literal_decl     { $$ = $1; }
    | state_decl       { $$ = $1; }
    | symtbl_decl      { $$ = $1; }
    | exception_decl   { $$ = $1; }
    | type_alias_decl  { $$ = $1; }
    | product_decl     { $$ = $1; }
    | sum_decl         { $$ = $1; }
    | rule_decl        { $$ = $1; }
    | function_decl    { $$ = $1; }
    | macro_decl       { $$ = $1; }
    | template_decl    { $$ = $1; }
    | init_decl        { $$ = $1; }
    | ir_decl          { $$ = $1; }
    | raw_decl         { $$ = $1; }
    | library_decl     { $$ = $1; }
    | module_decl      { $$ = $1; }
    ;

/* ---- lexical helpers ---- */

ident: /[A-Za-z_][A-Za-z0-9_]*/ { $$ = synthml_take($TOKEN); };

dotted: /[A-Za-z_][A-Za-z0-9_.]*/ { $$ = synthml_take($TOKEN); };

string: /"([^"\\]|\\.)*"/ { $$ = synthml_take_unquoted($TOKEN); };

regex_lit: /\/([^\/\\]|\\.)*\// { $$ = synthml_take_unslashed($TOKEN); };

type_text: /[^;}]+/ { $$ = synthml_take_trimmed($TOKEN); };

token_type_text: /[^=;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

member_type: /[^;}\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

signature_text: /[^{\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

syntax_text: /[^;\n}]+/ { $$ = synthml_take_trimmed($TOKEN); };

option_value: /[^;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

state_type_text: /[^=;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

state_init_text: /[^;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

symtbl_type_text: /[^;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

ir_signature_text: /[^;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

template_text: /[^;\n]+/ { $$ = synthml_take_trimmed($TOKEN); };

params_opt:
    %empty { $$ = synthml_copy_text("", 0); }
    | /[^)]+/ { $$ = synthml_take_trimmed($TOKEN); }
    ;

/* ---- declarations ---- */

import_qualified:
    'qualified' { $$ = (void *)1; }
    ;

import_qualified_opt:
    %empty { $$ = NULL; }
    | import_qualified { $$ = $1; }
    ;

import_alias:
    'as' ident { $$ = $2; }
    ;

import_alias_opt:
    %empty { $$ = NULL; }
    | import_alias { $$ = $1; }
    ;

import_path:
    string { $$ = $1; }
    | dotted { $$ = $1; }
    ;

import_decl:
    'import' import_qualified_opt import_path import_alias_opt
    {
        $$ = synthml_Import(&g_synthml_arena, synthml_s((const char *)$3),
                            $4 ? synthml_some((const char *)$4) : synthml_none(),
                            $2 ? 1 : 0, synthml_location($OFFSET));
    }
    ;

language_decl:
    'language' string
    {
        $$ = synthml_Language(&g_synthml_arena, synthml_s((const char *)$2),
                              synthml_location($OFFSET));
    }
    | 'language' string '{' layout decl_list '}'
    {
        $$ = synthml_LanguageBlock(&g_synthml_arena, synthml_s((const char *)$2),
                                   synthml_declarations((synthml_list *)$5),
                                   synthml_location($OFFSET));
    }
    ;

summary_decl:
    'summary' string
    {
        $$ = synthml_Summary(&g_synthml_arena, synthml_s((const char *)$2),
                             synthml_location($OFFSET));
    }
    ;

version_decl:
    'version' string
    {
        $$ = synthml_Version(&g_synthml_arena, synthml_s((const char *)$2),
                             synthml_location($OFFSET));
    }
    ;

start_value:
    ident { $$ = $1; }
    | string { $$ = $1; }
    ;

start_decl:
    'start' start_value
    {
        $$ = synthml_Start(&g_synthml_arena, synthml_s((const char *)$2),
                           synthml_location($OFFSET));
    }
    ;

option_decl:
    'option' ident '=' option_value
    {
        $$ = synthml_Option(&g_synthml_arena, synthml_s((const char *)$2),
                            synthml_s((const char *)$4), synthml_location($OFFSET));
    }
    ;

precedence_assoc:
    'left' { $$ = (void *)"left"; }
    | 'right' { $$ = (void *)"right"; }
    | 'nonassoc' { $$ = (void *)"nonassoc"; }
    ;

precedence_term:
    ident { $$ = $1; }
    | string { $$ = synthml_concat3("\"", (const char *)$1, "\""); }
    ;

precedence_terms:
    precedence_term
    {
        synthml_list *list = synthml_list_new();
        synthml_list_push(list, $1);
        $$ = list;
    }
    | precedence_terms precedence_term
    {
        $$ = $1;
        synthml_list_push((synthml_list *)$1, $2);
    }
    ;

precedence_decl:
    'precedence' precedence_assoc precedence_terms
    {
        $$ = synthml_Precedence(&g_synthml_arena, synthml_s((const char *)$2),
                                synthml_strings((synthml_list *)$3),
                                synthml_location($OFFSET));
    }
    ;

skip_decl:
    'skip' regex_lit
    {
        $$ = synthml_Skip(&g_synthml_arena, synthml_s((const char *)$2),
                          synthml_location($OFFSET));
    }
    ;

token_type_opt:
    %empty { $$ = NULL; }
    | ':' token_type_text { $$ = $2; }
    ;

token_decl:
    'token' ident token_type_opt '=' regex_lit
    {
        $$ = synthml_Token(&g_synthml_arena, synthml_s((const char *)$2),
                           $3 ? synthml_some((const char *)$3) : synthml_none(),
                           synthml_s((const char *)$5), synthml_location($OFFSET));
    }
    ;

literal_decl:
    'literal' ident '=' string
    {
        $$ = synthml_Literal(&g_synthml_arena, synthml_s((const char *)$2),
                             synthml_s((const char *)$4), synthml_location($OFFSET));
    }
    ;

state_type_opt:
    %empty { $$ = NULL; }
    | ':' state_type_text { $$ = $2; }
    ;

state_init_opt:
    %empty { $$ = NULL; }
    | '=' state_init_text { $$ = $2; }
    ;

state_decl:
    'state' '@' ident state_type_opt state_init_opt
    {
        $$ = synthml_State(&g_synthml_arena, synthml_s((const char *)$3),
                           $4 ? synthml_some((const char *)$4) : synthml_none(),
                           $5 ? synthml_some((const char *)$5) : synthml_none(),
                           synthml_location($OFFSET));
    }
    ;

symtbl_type_opt:
    %empty { $$ = NULL; }
    | ':' symtbl_type_text { $$ = $2; }
    ;

symtbl_decl:
    'symtbl' '#' ident symtbl_type_opt
    {
        $$ = synthml_Symtbl(&g_synthml_arena, synthml_s((const char *)$3),
                            $4 ? synthml_some((const char *)$4) : synthml_none(),
                            synthml_location($OFFSET));
    }
    ;

exception_params_opt:
    %empty { $$ = NULL; }
    | '(' params_opt ')'
    {
        $$ = ($2 && ((const char *)$2)[0]) ? $2 : NULL;
    }
    ;

exception_decl:
    'exception' '!' ident exception_params_opt string
    {
        $$ = synthml_Exception(&g_synthml_arena, synthml_s((const char *)$3),
                               $4 ? synthml_some((const char *)$4) : synthml_none(),
                               synthml_s((const char *)$5), synthml_location($OFFSET));
    }
    ;

alias_body_opt:
    %empty { $$ = NULL; }
    | '=' type_text { $$ = $2; }
    ;

type_alias_decl:
    'type' '%' ident alias_body_opt
    {
        $$ = synthml_TypeAlias(&g_synthml_arena, synthml_s((const char *)$3),
                               $4 ? synthml_some((const char *)$4) : synthml_none(),
                               synthml_location($OFFSET));
    }
    ;

member:
    ident ':' member_type semi_opt layout
    {
        $$ = synthml_make_member(&g_synthml_arena, synthml_s((const char *)$1),
                                 synthml_s((const char *)$3), synthml_location($OFFSET));
    }
    ;

member_list:
    %empty
    {
        $$ = synthml_list_new();
    }
    | member_list member
    {
        $$ = $1;
        synthml_list_push((synthml_list *)$1, $2);
    }
    ;

product_decl:
    'product' '%' ident '{' layout member_list '}'
    {
        $$ = synthml_ProductType(&g_synthml_arena, synthml_s((const char *)$3),
                                 synthml_members((synthml_list *)$6),
                                 synthml_location($OFFSET));
    }
    | 'prodtype' '%' ident '{' layout member_list '}'
    {
        $$ = synthml_ProductType(&g_synthml_arena, synthml_s((const char *)$3),
                                 synthml_members((synthml_list *)$6),
                                 synthml_location($OFFSET));
    }
    ;

sum_decl:
    'sum' '%' ident '{' layout member_list '}'
    {
        $$ = synthml_SumType(&g_synthml_arena, synthml_s((const char *)$3),
                             synthml_members((synthml_list *)$6),
                             synthml_location($OFFSET));
    }
    | 'sumtype' '%' ident '{' layout member_list '}'
    {
        $$ = synthml_SumType(&g_synthml_arena, synthml_s((const char *)$3),
                             synthml_members((synthml_list *)$6),
                             synthml_location($OFFSET));
    }
    ;

/* ---- rules and facets ---- */

facet_spec:
    ident ':' syntax_text ';'
    {
        $$ = synthml_make_facet(&g_synthml_arena, synthml_s((const char *)$1),
                                synthml_s((const char *)$3), synthml_location($OFFSET));
    }
    | ident braced_body
    {
        $$ = synthml_make_facet(&g_synthml_arena, synthml_s((const char *)$1),
                                synthml_s((const char *)$2), synthml_location($OFFSET));
    }
    ;

facet:
    facet_spec layout
    {
        $$ = $1;
    }
    ;

facet_list:
    %empty
    {
        $$ = synthml_list_new();
    }
    | facet_list facet
    {
        $$ = $1;
        synthml_list_push((synthml_list *)$1, $2);
    }
    ;

rule_decl:
    'rule' ident '{' layout facet_list '}'
    {
        $$ = synthml_Rule(&g_synthml_arena, synthml_s((const char *)$2),
                          synthml_facets((synthml_list *)$5),
                          synthml_location($OFFSET));
    }
    ;

/* ---- functions, macros, templates ---- */

function_decl:
    'function' ident signature_text braced_body
    {
        $$ = synthml_Function(&g_synthml_arena, synthml_s((const char *)$2),
                              synthml_s((const char *)$3), synthml_s((const char *)$4),
                              synthml_location($OFFSET));
    }
    ;

macro_decl:
    'macro' ident '(' params_opt ')' braced_body
    {
        $$ = synthml_Macro(&g_synthml_arena, synthml_s((const char *)$2),
                           synthml_s((const char *)$4), synthml_s((const char *)$6),
                           synthml_location($OFFSET));
    }
    ;

template_decl:
    'template' ident '(' params_opt ')' '=' template_text
    {
        $$ = synthml_Template(&g_synthml_arena, synthml_s((const char *)$2),
                              synthml_s((const char *)$4), synthml_s((const char *)$6),
                              0, synthml_location($OFFSET));
    }
    | 'template' ident '(' params_opt ')' braced_body
    {
        $$ = synthml_Template(&g_synthml_arena, synthml_s((const char *)$2),
                              synthml_s((const char *)$4), synthml_s((const char *)$5),
                              1, synthml_location($OFFSET));
    }
    ;

/* ---- init, IR, raw ---- */

init_decl:
    'init' braced_body
    {
        $$ = synthml_Init(&g_synthml_arena, synthml_s((const char *)$2),
                          synthml_location($OFFSET));
    }
    ;

ir_params_opt:
    %empty { $$ = NULL; }
    | '(' params_opt ')'
    {
        $$ = ($2 && ((const char *)$2)[0]) ? $2 : NULL;
    }
    ;

ir_op:
    'op' ident ir_params_opt ':' ir_signature_text ';' layout
    {
        $$ = synthml_make_ir_op(&g_synthml_arena, synthml_s((const char *)$2),
                                $3 ? synthml_some((const char *)$3) : synthml_none(),
                                synthml_s((const char *)$5),
                                synthml_location($OFFSET));
    }
    ;

ir_op_list:
    %empty
    {
        $$ = synthml_list_new();
    }
    | ir_op_list ir_op
    {
        $$ = $1;
        synthml_list_push((synthml_list *)$1, $2);
    }
    ;

ir_decl:
    'ir' ident '{' layout ir_op_list '}'
    {
        $$ = synthml_IrBlock(&g_synthml_arena, synthml_s((const char *)$2),
                             synthml_ops((synthml_list *)$5),
                             synthml_location($OFFSET));
    }
    ;

raw_decl:
    'raw' braced_body
    {
        $$ = synthml_Raw(&g_synthml_arena, synthml_s((const char *)$2),
                         synthml_location($OFFSET));
    }
    ;

/* ---- library / module wrappers ---- */

library_decl:
    'library' string '{' layout decl_list '}'
    {
        $$ = synthml_Library(&g_synthml_arena, synthml_s((const char *)$2),
                             synthml_declarations((synthml_list *)$5),
                             synthml_location($OFFSET));
    }
    ;

module_decl:
    'module' ident '{' layout decl_list '}'
    {
        $$ = synthml_Module(&g_synthml_arena, synthml_s((const char *)$2),
                            synthml_declarations((synthml_list *)$5),
                            synthml_location($OFFSET));
    }
    ;

/* ---- balanced brace bodies ---- */

braced_body:
    '{' body '}'
    {
        $$ = $2;
    }
    ;

body:
    %empty
    {
        $$ = synthml_copy_text("", 0);
    }
    | body_item body
    {
        $$ = synthml_concat2((const char *)$1, (const char *)$2);
    }
    ;

body_item:
    body_brace
    {
        $$ = $1;
    }
    | body_dquote
    {
        $$ = $1;
    }
    | body_squote
    {
        $$ = $1;
    }
    | body_apostrophe
    {
        $$ = $1;
    }
    | body_quote
    {
        $$ = $1;
    }
    | body_hash_comment %prefer
    {
        $$ = $1;
    }
    | body_slash_comment %prefer
    {
        $$ = $1;
    }
    | body_slash_text
    {
        $$ = $1;
    }
    | body_text
    {
        $$ = $1;
    }
    ;

body_brace:
    '{' body '}'
    {
        $$ = synthml_concat3("{", (const char *)$2, "}");
    }
    ;

body_dquote: /"([^"\\\n]|\\.)*"/ { $$ = synthml_take($TOKEN); };
body_hash_comment: /#[^\n]*/ { $$ = synthml_take($TOKEN); };
body_slash_comment: /\/\/[^\n]*/ { $$ = synthml_take($TOKEN); };
body_slash_text: /\/[^{}"'#/]*/ { $$ = synthml_take($TOKEN); };
body_squote: /'([^'\\\n]|\\.)*'/ { $$ = synthml_take($TOKEN); };
body_apostrophe: "'" { $$ = synthml_copy_text("'", 1); };
body_quote: '"' { $$ = synthml_copy_text("\"", 1); };
body_text: /[^{}"'#/]+/ { $$ = synthml_take($TOKEN); };

%%
