#define MULIB_IMPL_MINCOSTFLOW
#include "mulib-mincostflow.h"
#include <assert.h>
int main(void) {
mulib_mincostflow_edge e[]={{0,1,1,4,3},{1,0,0,0,-3}};int64_t d[2],cost;size_t p[2];uint32_t f;assert(mulib_mincostflow_augment(e,2,2,0,1,3,d,p,&f,&cost)&&f==3&&cost==9&&e[0].cap==1);
return 0;
}
