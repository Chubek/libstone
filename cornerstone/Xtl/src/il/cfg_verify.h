#ifndef XTL_CFG_VERIFY_H
#define XTL_CFG_VERIFY_H
/* Included by typecheck.c after structural and lexical SSA verification.
 * Cooper-Harvey-Kennedy immediate dominators over reverse postorder. */
#include <stdint.h>
#define CFG_NONE SIZE_MAX
struct cfg_vertex {
    size_t pred, idom, rpo, child, sibling, enter, leave;
    unsigned next;
};
struct cfg_edge { size_t from, next; };
static unsigned cfg_successors(const Xtl_ILUnit *u, size_t pc, size_t out[2]) {
    Xtl_ILOp op = u->insns[pc].op;
    if (op == XTL_IL_DONE || op == XTL_IL_RETURN) return 0;
    if (op == XTL_IL_JUMP) { out[0] = u->insns[pc].target; return 1; }
    out[0] = pc + 1;
    if (op == XTL_IL_JUMP_IF_FALSE) { out[1] = u->insns[pc].target; return 2; }
    return 1;
}
static size_t cfg_intersect(const struct cfg_vertex *v, size_t a, size_t b) {
    while (a != b) {
        while (v[a].rpo > v[b].rpo) a = v[a].idom;
        while (v[b].rpo > v[a].rpo) b = v[b].idom;
    }
    return a;
}
static int cfg_dominates(const struct cfg_vertex *v, size_t a, size_t b) {
    return a != CFG_NONE && v[a].idom != CFG_NONE &&
           v[a].enter <= v[b].enter && v[b].leave <= v[a].leave;
}
static int cfg_verify_uses(const Xtl_ILUnit *u, size_t *bad) {
    size_t n=u->count, nt=(size_t)u->numTmps, m=0, len=0, top=0, clock=0;
    int rc=-1;
    if (n > SIZE_MAX / sizeof(struct cfg_vertex) ||
        n > SIZE_MAX / sizeof(struct cfg_edge) / 2 || n > SIZE_MAX / 2 ||
        n > SIZE_MAX / sizeof(size_t) || nt > SIZE_MAX / sizeof(size_t)) return -1;
    struct cfg_vertex *v=dt_calloc(n,sizeof *v);
    struct cfg_edge *e=dt_malloc(2*n*sizeof *e);
    size_t *stack=dt_malloc(n*sizeof *stack), *post=dt_malloc(n*sizeof *post);
    size_t *defs=dt_malloc((nt?nt:1)*sizeof *defs);
    if (!v || !e || !stack || !post || !defs) goto done;
    for (size_t i=0;i<n;++i) {
        v[i].pred=v[i].idom=v[i].rpo=v[i].child=v[i].sibling=CFG_NONE;
    }
    for (size_t i=0;i<nt;++i) defs[i]=CFG_NONE;
    for (size_t i=0;i<n;++i) {
        size_t succ[2]; unsigned ns=cfg_successors(u,i,succ);
        if (Xtl_ILBindOperands(u->insns[i].op).hasDst) defs[u->insns[i].dst]=i;
        for (unsigned j=0;j<ns;++j) {
            e[m]=(struct cfg_edge){i,v[succ[j]].pred}; v[succ[j]].pred=m++;
        }
    }
    stack[top++]=0; v[0].rpo=0; /* temporary visited marker */
    while (top) {
        size_t i=stack[top-1], succ[2]; unsigned ns=cfg_successors(u,i,succ);
        if (v[i].next<ns) {
            size_t j=succ[v[i].next++];
            if (v[j].rpo==CFG_NONE) { v[j].rpo=0; stack[top++]=j; }
        } else { post[len++]=i; --top; }
    }
    for (size_t i=0;i<len;++i) v[post[len-1-i]].rpo=i;
    v[0].idom=0;
    int changed;
    do {
        changed=0;
        for (size_t k=1;k<len;++k) {
            size_t i=post[len-1-k], dom=CFG_NONE;
            for (size_t j=v[i].pred;j!=CFG_NONE;j=e[j].next) {
                size_t p=e[j].from;
                if (v[p].idom==CFG_NONE) continue;
                dom=dom==CFG_NONE?p:cfg_intersect(v,p,dom);
            }
            if (dom!=CFG_NONE && dom!=v[i].idom) { v[i].idom=dom; changed=1; }
        }
    } while (changed);
    for (size_t k=1;k<len;++k) {
        size_t i=post[k-1], d=v[i].idom;
        if (d==CFG_NONE || d==i) goto done;
        v[i].sibling=v[d].child; v[d].child=i;
    }
    /* Number the dominator tree with an iterative DFS; consume child links. */
    stack[top++]=0; v[0].enter=clock++;
    while (top) {
        size_t i=stack[top-1], j=v[i].child;
        if (j!=CFG_NONE) {
            v[i].child=v[j].sibling; v[j].enter=clock++; stack[top++]=j;
        } else { v[i].leave=clock++; --top; }
    }
    rc=1;
    for (size_t i=0;i<n;++i) {
        const Xtl_ILInsn *in=&u->insns[i];
        Xtl_ILOperands roles=Xtl_ILBindOperands(in->op);
        if (v[i].idom==CFG_NONE) continue;
        if ((roles.hasSrc1 && !cfg_dominates(v,defs[in->src1],i)) ||
            (roles.hasSrc2 && !cfg_dominates(v,defs[in->src2],i)) ||
            (in->op==XTL_IL_DONE && u->resultTemp>=0 &&
             !cfg_dominates(v,defs[u->resultTemp],i))) { *bad=i; rc=0; break; }
    }
done:
    dt_free(defs); dt_free(post); dt_free(stack); dt_free(e); dt_free(v);
    return rc;
}
#undef CFG_NONE
#endif
