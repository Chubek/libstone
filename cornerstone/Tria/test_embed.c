#include "tria_embed.h"
#undef NDEBUG /* Assertions drive the tests, including in release builds. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void check_ownership(void) {
    tr_error e;
    tr_grammar *g=tr_compile("pair=word ':' word; word=[a-z]+;",&e);
    assert(g);
    char *input=malloc(7);
    assert(input);
    memcpy(input,"abc:xyz",7);
    tr_document *pair=tr_document_parse(g,NULL,input,7,&e);
    assert(pair);
    tr_document *word=tr_document_parse(g,"word",input,3,&e);
    assert(word);
    memset(input,'?',7);
    free(input);
    tr_free(g);

    size_t length;
    const char *copy=tr_document_input(pair,&length);
    assert(length==7 && !memcmp(copy,"abc:xyz",8));
    const tr_tree *tree=tr_document_tree(pair);
    assert(tree && tree->count==3);
    const char *names[]={"pair","word","word"};
    const size_t spans[][3]={{0,7,3},{0,3,2},{4,7,3}};
    for (size_t i=0;i<tree->count;i++) {
        tr_node node=tree->nodes[i];
        assert(!strcmp(node.name,names[i]));
        assert(node.begin==spans[i][0] && node.end==spans[i][1] && node.next==spans[i][2]);
    }
    tr_document_free(pair);
    assert(!strcmp(tr_document_input(word,NULL),"abc"));
    tree=tr_document_tree(word);
    assert(tree && tree->count==1 && !strcmp(tree->nodes[0].name,"word"));
    assert(tree->nodes[0].begin==0 && tree->nodes[0].end==3 && tree->nodes[0].next==1);
    tr_document_free(word);
}

static void check_empty(void) {
    tr_grammar *g=tr_new();
    assert(g && tr_rule(g,"empty",tr_lit(g,"")) && tr_finish(g,NULL));
    tr_document *doc=tr_document_parse(g,NULL,NULL,0,NULL);
    tr_free(g);
    assert(doc);
    size_t length=1;
    const char *input=tr_document_input(doc,&length);
    assert(input && !input[0] && length==0);
    const tr_tree *tree=tr_document_tree(doc);
    assert(tree && tree->count==1 && !strcmp(tree->nodes[0].name,"empty"));
    assert(tree->nodes[0].begin==0 && tree->nodes[0].end==0 && tree->nodes[0].next==1);
    tr_document_free(doc);

    length=1;
    assert(!tr_document_input(NULL,&length) && length==0);
    assert(!tr_document_tree(NULL));
    tr_document_free(NULL);
}

static void check_failures(void) {
    tr_error e;
    tr_grammar *g=tr_compile("line='a\\nb';",&e);
    assert(g);
    const char nul[]={'a','\n','b',0,'x'};
    assert(!tr_document_parse(g,NULL,nul,sizeof nul,&e));
    assert(e.offset==3 && e.line==2 && e.column==2 && strstr(e.message,"NUL"));
    /* The original API still sees only the prefix through the first NUL. */
    tr_tree tree;
    assert(tr_parse(g,NULL,nul,&tree,&e));
    tr_drop(&tree);

    const char mismatch[]={'a','\n','c'};
    assert(!tr_document_parse(g,NULL,mismatch,sizeof mismatch,&e));
    assert(e.offset==2 && e.line==2 && e.column==1 && strstr(e.message,"expected"));
    assert(!tr_document_parse(g,"missing",nul,3,&e) && strstr(e.message,"unknown start"));
    assert(!tr_document_parse(g,NULL,NULL,1,&e) && strstr(e.message,"invalid argument"));
    assert(!tr_document_parse(g,NULL,nul,SIZE_MAX,&e) && strstr(e.message,"input too large"));
    tr_free(g);

    g=tr_new();
    assert(g && !tr_document_parse(g,NULL,NULL,0,&e));
    assert(strstr(e.message,"unfinished grammar"));
    tr_free(g);
}

int main(void) {
    check_ownership();
    check_empty();
    check_failures();
    return 0;
}
