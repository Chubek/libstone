#include "tria_meta.h"
#include "tria_embed.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void report(tr_error *error, const char *source, size_t offset,
                   const char *message) {
    if (!error) return;
    error->offset=offset;
    error->line=error->column=1;
    for (size_t i=0;i<offset;i++) {
        if (source[i]=='\n') {
            error->line++;
            error->column=1;
        } else error->column++;
    }
    snprintf(error->message,sizeof error->message,"%s",message);
}

tr_grammar *tr_meta_compile_with(const tr_grammar *dialect, const char *start,
                                tr_meta_lower_fn lower, void *context,
                                const void *source, size_t length,
                                tr_error *error) {
    if (!lower) {
        report(error,NULL,0,"missing metagrammar lowering callback");
        return NULL;
    }
    tr_document *doc=tr_document_parse(dialect,start,source,length,error);
    if (!doc) return NULL;

    tr_grammar *builder=tr_new();
    if (!builder) {
        report(error,NULL,0,"out of memory");
        tr_document_free(doc);
        return NULL;
    }

    const char *input=tr_document_input(doc,NULL);
    tr_error lowering={0};
    int lowered=lower(builder,input,length,tr_document_tree(doc),context,&lowering);
    int finished=0;
    if (lowered) finished=tr_finish(builder,error);
    else {
        tr_error builder_error;
        const char *message=lowering.message;
        lowering.message[sizeof lowering.message-1]=0;
        if (!message[0]) {
            message=tr_finish(builder,&builder_error)
                ?"metagrammar lowering failed":builder_error.message;
        }
        size_t offset=lowering.offset<=length?lowering.offset:length;
        report(error,input,offset,message);
    }
    tr_document_free(doc);
    if (finished) return builder;
    tr_free(builder);
    return NULL;
}

/* Bootstrap only the fixed dialect with the native grammar reader. The
   caller's source is parsed by the resulting grammar, then lowered below. */
static const char native_dialect[]=
    "grammar = skip definition+ ;"
    "definition = identifier skip ('=' | '<-') skip choice ';' skip ;"
    "choice = sequence ([|/] skip sequence)* ;"
    "sequence = term+ ;"
    "term = prefix term | atom suffix? ;"
    "prefix = [!&] skip ;"
    "suffix = [?*+] skip ;"
    "atom = (group | any | literal | byte_class | identifier) skip ;"
    "group = '(' skip choice ')' ;"
    "any = '.' ;"
    "identifier = [A-Za-z_] [A-Za-z_0-9]* ;"
    "literal = \"'\" ('\\\\' . | !\"'\" .)* \"'\""
    "        | '\"' ('\\\\' . | !'\"' .)* '\"' ;"
    "byte_class = '[' ('\\\\' . | !']' .)* ']' ;"
    "skip = ([ \\t\\r\\n]+ | '#' [^\\n]*)* ;";

typedef struct {
    tr_grammar *builder;
    const char *source;
    const tr_node *nodes;
    tr_error *error;
} native_lowering;

static const tr_node *child(const native_lowering *lowering, const tr_node *node,
                            const char *name) {
    const tr_node *end=lowering->nodes+node->next;
    for (const tr_node *item=node+1;item<end;item=lowering->nodes+item->next)
        if (!strcmp(item->name,name)) return item;
    return NULL;
}

static char *copy_span(const native_lowering *lowering, size_t begin, size_t end) {
    size_t length=end-begin;
    char *text=malloc(length+1);
    if (!text) {
        report(lowering->error,lowering->source,begin,"out of memory");
        return NULL;
    }
    memcpy(text,lowering->source+begin,length);
    text[length]=0;
    return text;
}

static void decode_literal(char *text) {
    const char *read=text;
    char *write=text;
    while (*read) {
        char byte=*read++;
        if (byte=='\\') {
            byte=*read++;
            switch (byte) {
            case 'n': byte='\n'; break;
            case 't': byte='\t'; break;
            case 'r': byte='\r'; break;
            }
        }
        *write++=byte;
    }
    *write=0;
}

static tr_expr *lower_choice(native_lowering *, const tr_node *);

static tr_expr *lower_atom(native_lowering *lowering, const tr_node *capture) {
    tr_grammar *builder=lowering->builder;
    const tr_node *node=capture+1;
    if (!strcmp(node->name,"group"))
        return lower_choice(lowering,child(lowering,node,"choice"));
    if (!strcmp(node->name,"any")) return tr_any(builder);
    if (!strcmp(node->name,"identifier")) {
        char *name=copy_span(lowering,node->begin,node->end);
        if (!name) return NULL;
        tr_expr *expr=tr_ref(builder,name);
        free(name);
        return expr;
    }

    char *text=copy_span(lowering,node->begin+1,node->end-1);
    if (!text) return NULL;
    tr_expr *expr;
    if (!strcmp(node->name,"literal")) {
        decode_literal(text);
        expr=tr_lit(builder,text);
    } else expr=tr_set(builder,text);
    free(text);
    if (!expr) lowering->error->offset=node->begin;
    return expr;
}

static tr_expr *lower_term(native_lowering *lowering, const tr_node *node) {
    tr_grammar *builder=lowering->builder;
    const tr_node *first=node+1;
    const tr_node *next=lowering->nodes+first->next;
    if (!strcmp(first->name,"prefix")) {
        tr_expr *expr=lower_term(lowering,next);
        if (!expr) return NULL;
        return lowering->source[first->begin]=='!'?tr_not(builder,expr):tr_peek(builder,expr);
    }

    tr_expr *expr=lower_atom(lowering,first);
    if (!expr || first->next==node->next) return expr;
    switch (lowering->source[next->begin]) {
    case '*': return tr_many(builder,expr);
    case '+': return tr_some(builder,expr);
    default: return tr_opt(builder,expr);
    }
}

static tr_expr *lower_sequence(native_lowering *lowering, const tr_node *node) {
    const tr_node *end=lowering->nodes+node->next;
    const tr_node *term=node+1;
    tr_expr *expr=lower_term(lowering,term);
    for (term=lowering->nodes+term->next;expr && term<end;term=lowering->nodes+term->next) {
        tr_expr *right=lower_term(lowering,term);
        expr=right?tr_seq(lowering->builder,expr,right):NULL;
    }
    return expr;
}

static tr_expr *lower_choice(native_lowering *lowering, const tr_node *node) {
    const tr_node *end=lowering->nodes+node->next;
    const tr_node *sequence=node+1;
    tr_expr *expr=lower_sequence(lowering,sequence);
    for (sequence=lowering->nodes+sequence->next;expr && sequence<end;
         sequence=lowering->nodes+sequence->next) {
        if (strcmp(sequence->name,"sequence")) continue;
        tr_expr *right=lower_sequence(lowering,sequence);
        expr=right?tr_alt(lowering->builder,expr,right):NULL;
    }
    return expr;
}

static int lower_native(tr_grammar *builder, const char *source, size_t length,
                        const tr_tree *tree, void *context, tr_error *error) {
    (void)length;
    (void)context;
    native_lowering lowering={builder,source,tree->nodes,error};
    const tr_node *nodes=tree->nodes;
    for (size_t i=nodes[1].next;i<tree->count;i=nodes[i].next) {
        const tr_node *identifier=nodes+i+1;
        tr_expr *body=lower_choice(&lowering,child(&lowering,nodes+i,"choice"));
        if (!body) return 0;
        char *name=copy_span(&lowering,identifier->begin,identifier->end);
        if (!name) return 0;
        int added=tr_rule(builder,name,body);
        free(name);
        if (!added) {
            error->offset=identifier->begin;
            return 0;
        }
    }
    return 1;
}

tr_grammar *tr_meta_compile(const void *source, size_t length, tr_error *error) {
    tr_grammar *dialect=tr_compile(native_dialect,error);
    if (!dialect) return NULL;
    tr_grammar *grammar=tr_meta_compile_with(dialect,NULL,lower_native,NULL,
                                            source,length,error);
    tr_free(dialect);
    return grammar;
}
