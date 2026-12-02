/* Illustrative C11 ABI declaration. No implementation is required. */
#ifndef DYNAMO_GSSA_H
#define DYNAMO_GSSA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dynamo_graph dynamo_graph;
typedef struct dynamo_node  dynamo_node;

typedef enum dynamo_node_kind {
    DYNAMO_NODE_VALUE = 0,
    DYNAMO_NODE_PHI,
    DYNAMO_NODE_BRANCH,
    DYNAMO_NODE_RETURN
} dynamo_node_kind;

dynamo_graph *dynamo_graph_create(const char *name);
void          dynamo_graph_destroy(dynamo_graph *g);
dynamo_node  *dynamo_graph_add_node(dynamo_graph *g, dynamo_node_kind kind);
int           dynamo_graph_link(dynamo_graph *g, dynamo_node *from, dynamo_node *to);
int           dynamo_graph_verify(const dynamo_graph *g);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_GSSA_H */
