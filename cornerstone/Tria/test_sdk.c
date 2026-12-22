#include "tria_sdk.h"
#include "tria_meta.h"
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>

struct reductions {
    size_t live, calls;
};

static int reduce_pair(void *context,const tr_capture *capture,void **out,
                       const char **message) {
    struct reductions *state=context;
    state->calls++;
    int *value=malloc(sizeof *value);
    if (!value) return 0;
    state->live++;
    *out=value;
    if (!strcmp(capture->node->name,"pair")) {
        assert(capture->count==2);
        const int *first=capture->children[0];
        const int *second=capture->children[1];
        *value=*first*10+*second;
    } else {
        assert(!strcmp(capture->node->name,"digit"));
        assert(capture->length==1 && capture->count==0);
        if (capture->text[0]=='9') {
            *message="digit nine is reserved";
            return 0;
        }
        *value=capture->text[0]-'0';
    }
    return 1;
}

static void release_int(void *context,void *value) {
    struct reductions *state=context;
    assert(state->live);
    state->live--;
    free(value);
}

static void check_fold(void) {
    tr_error error;
    tr_grammar *grammar=tr_compile(
        "pair = discarded '!' | digit '\\n' digit; "
        "discarded = [0-9]; digit = [0-9];",&error);
    assert(grammar);
    tr_document *doc=tr_document_parse(grammar,NULL,"2\n7",3,&error);
    tr_document *rejected=tr_document_parse(grammar,NULL,"9\n7",3,&error);
    tr_free(grammar);
    assert(doc && rejected);

    struct reductions state={0};
    void *result;
    assert(tr_document_fold(doc,reduce_pair,release_int,&state,&result,&error));
    assert(*(int *)result==27 && state.live==1 && state.calls==3);
    release_int(&state,result);
    assert(!state.live);

    state.calls=0;
    assert(!tr_document_fold(rejected,reduce_pair,release_int,&state,&result,
                             &error));
    assert(!result && !state.live && state.calls==2);
    assert(error.offset==0 && error.line==1 && error.column==1);
    assert(!strcmp(error.message,"digit nine is reserved"));
    tr_document_free(rejected);
    tr_document_free(doc);
}

static int lower_assignment(tr_grammar *builder,const char *source,size_t length,
                            const tr_tree *tree,void *context,tr_error *error) {
    (void)length;
    size_t *calls=context;
    (*calls)++;
    assert(tree->count==3 && !strcmp(tree->nodes[0].name,"definition"));
    const tr_node *name=&tree->nodes[1], *text=&tree->nodes[2];
    assert(name->end-name->begin==1 && text->end-text->begin==1);
    if (source[text->begin]=='?') {
        error->offset=text->begin;
        strcpy(error->message,"reserved literal");
        return 0;
    }
    char rule[]={source[name->begin],0}, literal[]={source[text->begin],0};
    return tr_rule(builder,rule,tr_lit(builder,literal));
}

static void check_metagrammar(void) {
    tr_error error;
    tr_tree tree;
    const char native[]="word <- &[a-z] ([a-z]+ / 'x') !.;";
    tr_grammar *grammar=tr_meta_compile(native,sizeof native-1,&error);
    assert(grammar && tr_parse(grammar,NULL,"hello",&tree,&error));
    tr_drop(&tree);
    tr_free(grammar);

    tr_grammar *dialect=tr_compile("definition = name ':\\n' text; "
                                  "name = [a-z]; text = .;",&error);
    assert(dialect);
    size_t calls=0;
    char source[]={'r',':','\n','q'};
    grammar=tr_meta_compile_with(dialect,"definition",lower_assignment,&calls,
                                 source,sizeof source,&error);
    assert(grammar && calls==1);
    assert(!tr_meta_compile_with(dialect,NULL,lower_assignment,&calls,
                                 "r:\n",3,&error));
    assert(calls==1 && error.offset==3 && error.line==2 && error.column==1);
    assert(!tr_meta_compile_with(dialect,NULL,lower_assignment,&calls,
                                 "r:\n?",4,&error));
    assert(calls==2 && error.offset==3 && error.line==2 && error.column==1);
    assert(!strcmp(error.message,"reserved literal"));
    memset(source,0,sizeof source);
    tr_free(dialect);
    assert(tr_parse(grammar,"r","q",&tree,&error));
    tr_drop(&tree);
    tr_free(grammar);
}

static void check_peg_diagnostics(void) {
    tr_error error;
    tr_tree tree;
    tr_grammar *grammar=tr_compile("root <- 'car' / 'cat' / 'cat';",&error);
    assert(grammar && !tr_parse(grammar,NULL,"cab",&tree,&error));
    assert(error.offset==2 && !strcmp(error.message,"expected 'car' or 'cat'"));
    tr_free(grammar);
}

int main(void) {
    check_fold();
    check_metagrammar();
    check_peg_diagnostics();
    return 0;
}
