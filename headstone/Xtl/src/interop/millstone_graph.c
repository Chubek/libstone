#include "internal.h"
#include <stdint.h>
#include <limits.h>
/* Namespaced implementation to avoid colliding with other Millstone consumers
 * linked into the same program. One implementation TU for this adapter. */
#define mulib_graph_init xtl_mg_init
#define mulib_graph_edge xtl_mg_edge
#define mulib_graph_bfs xtl_mg_bfs
#define mulib_graph_free xtl_mg_free
#define mulib_graph_toposort xtl_mg_toposort
#define mulib_graph_reverse xtl_mg_reverse
#define MULIB_IMPL_GRAPH
#include "../../../../millstone/kernels/mulib-graph.h"

static int index_value(Tcl_Interp *ip, Tcl_Obj *o, size_t limit, size_t *out) {
    Tcl_WideInt v;
    if (Tcl_GetWideIntFromObj(ip,o,&v)!=TCL_OK) return 0;
    if(v<0 || (uint64_t)v>=limit) { Xtl_SetError(ip,"vertex out of range"); return 0; }
    *out=(size_t)v; return 1;
}
static int graph_command(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if(objc<4 || objc>5) return Xtl_WrongArgs(ip,"millstone::graph toposort|bfs|reverse vertices edges ?start?");
    const char *op=Tcl_GetString(objv[1]);
    int bfs=!strcmp(op,"bfs"), reverse=!strcmp(op,"reverse");
    if((!bfs && !reverse && strcmp(op,"toposort")) || objc!=(bfs?5:4))
        return Xtl_WrongArgs(ip,"millstone::graph toposort|bfs|reverse vertices edges ?start?");
    Tcl_WideInt count;
    if(Tcl_GetWideIntFromObj(ip,objv[2],&count)!=TCL_OK) return XTL_ERROR;
    /* Dense adjacency matrix: cap allocation to 16 MiB. */
    if(count<0 || count>4096) return Xtl_SetError(ip,"vertex count must be 0..4096");
    size_t n=(size_t)count, start=0;
    if(bfs && !index_value(ip,objv[4],n,&start)) return XTL_ERROR;
    Tcl_Size ne; Tcl_Obj **edges;
    if(Tcl_ListObjGetElements(ip,objv[3],&ne,&edges)!=TCL_OK) return XTL_ERROR;
    if(ne<0 || ne>1000000) return Xtl_SetError(ip,"edge count exceeds limit");
    mulib_graph_t g={0};
    if(!mulib_graph_init(&g,n)) return Xtl_SetError(ip,"graph allocation failed");
    size_t *order=dt_malloc((n?n:1)*sizeof *order);
    Tcl_Obj *result=NULL; int rc=XTL_ERROR;
    if(!order) { Xtl_SetError(ip,"out of memory"); goto done; }
    for(Tcl_Size i=0;i<ne;++i) {
        Tcl_Size np; Tcl_Obj **pair; size_t a,b;
        if(Tcl_ListObjGetElements(ip,edges[i],&np,&pair)!=TCL_OK) goto done;
        if(np!=2) { Xtl_SetError(ip,"edge must contain two vertices"); goto done; }
        if(!index_value(ip,pair[0],n,&a)||!index_value(ip,pair[1],n,&b)) goto done;
        if(!mulib_graph_edge(&g,a,b,1)) { Xtl_SetError(ip,"invalid graph edge"); goto done; }
    }
    if (reverse) {
        mulib_graph_t reversed = {0};
        if (!mulib_graph_reverse(&g, &reversed)) {
            Xtl_SetError(ip, "graph reversal failed"); goto done;
        }
        result = Tcl_NewListObj(0, NULL);
        if (!result) { mulib_graph_free(&reversed); Xtl_SetError(ip, "out of memory"); goto done; }
        Tcl_IncrRefCount(result);
        int status = XTL_OK;
        for (size_t a = 0; a < n && status == XTL_OK; ++a)
            for (size_t b = 0; b < n && status == XTL_OK; ++b) {
                if (!reversed.edges[a*n+b]) continue;
                Tcl_Obj *pair[] = {Tcl_NewWideIntObj((Tcl_WideInt)a),
                                   Tcl_NewWideIntObj((Tcl_WideInt)b)};
                Tcl_Obj *edge = pair[0] && pair[1] ? Tcl_NewListObj(2, pair) : NULL;
                if (!edge) {
                    if (pair[0]) Tcl_BounceRefCount(pair[0]);
                    if (pair[1]) Tcl_BounceRefCount(pair[1]);
                    status = Xtl_SetError(ip, "out of memory");
                    break;
                }
                status = Tcl_ListObjAppendElement(ip, result, edge);
                Tcl_BounceRefCount(edge);
            }
        mulib_graph_free(&reversed);
        if (status == XTL_OK) { Tcl_SetObjResult(ip, result); rc = XTL_OK; }
        goto done;
    }
    int size;
    if(bfs) size=mulib_graph_bfs(&g,start,order,n);
    else size=mulib_graph_toposort(&g,order,n)?(int)n:-1;
    if(size<0) { Xtl_SetError(ip,bfs?"graph traversal failed":"cyclic graph or allocation failure"); goto done; }
    result=Tcl_NewListObj(0,NULL);
    if(!result) { Xtl_SetError(ip,"out of memory"); goto done; }
    Tcl_IncrRefCount(result);
    for(int i=0;i<size;++i) {
        Tcl_Obj *v=Tcl_NewWideIntObj((Tcl_WideInt)order[i]);
        if(!v) { Xtl_SetError(ip,"out of memory"); goto done; }
        int ok=Tcl_ListObjAppendElement(ip,result,v);
        Tcl_BounceRefCount(v);
        if(ok!=TCL_OK) goto done;
    }
    Tcl_SetObjResult(ip,result); rc=XTL_OK;
done:
    if(result) Tcl_DecrRefCount(result);
    dt_free(order); mulib_graph_free(&g); return rc;
}
int Xtl_MillstoneGraphInit(Xtl_Interp *ip) {
    if(Xtl_CreateObjCommand(ip,"::millstone::graph",graph_command,NULL,NULL)!=XTL_OK) return XTL_ERROR;
    return Tcl_PkgProvide(ip,"millstone::graph","0.1");
}
