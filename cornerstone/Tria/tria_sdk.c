#include "tria_sdk.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void fold_error(tr_error *error, const char *input, size_t offset,
                       const char *message) {
    if (!error) return;
    error->offset=offset;
    error->line=1;
    error->column=1;
    for (size_t i=0;i<offset;i++) {
        if (input[i]=='\n') {
            error->line++;
            error->column=1;
        } else {
            error->column++;
        }
    }
    snprintf(error->message,sizeof error->message,"%s",message);
}

int tr_document_fold(const tr_document *document,tr_reduce_fn reduce,
                     tr_release_fn release,void *context,void **out,
                     tr_error *error) {
    if (error) *error=(tr_error){0};
    if (out) *out=NULL;
    if (!document || !reduce || !out) {
        fold_error(error,NULL,0,"invalid fold argument");
        return 0;
    }

    const tr_tree *tree=tr_document_tree(document);
    const char *input=tr_document_input(document,NULL);
    if (tree->count>SIZE_MAX/sizeof(void *)) {
        fold_error(error,NULL,0,"too many captures");
        return 0;
    }
    void **values=malloc(tree->count*sizeof *values);
    if (!values) {
        fold_error(error,NULL,0,"out of memory");
        return 0;
    }

    /* Reverse preorder visits children before their parent. Pushing from
       the end of this array leaves the direct child values in source order. */
    size_t top=tree->count;
    for (size_t i=tree->count;i>0;) {
        const tr_node *node=&tree->nodes[--i];
        size_t children=0;
        for (size_t j=i+1;j<node->next;j=tree->nodes[j].next) children++;
        tr_capture capture={node,input+node->begin,node->end-node->begin,
                            children ? values+top : NULL,children};
        const char *message=NULL;
        void *value=NULL;
        if (!reduce(context,&capture,&value,&message)) {
            fold_error(error,input,node->begin,
                       message ? message : "capture reducer failed");
            if (release) {
                if (value) release(context,value);
                for (;top<tree->count;top++)
                    if (values[top]) release(context,values[top]);
            }
            free(values);
            return 0;
        }
        for (size_t j=0;j<children;j++,top++)
            if (release && values[top]) release(context,values[top]);
        values[--top]=value;
    }
    *out=values[top];
    free(values);
    return 1;
}
