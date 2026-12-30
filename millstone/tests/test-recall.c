#define MULIB_IMPL_RECALL
#include "mulib-recall.h"
#include <assert.h>
int main(void) {
mulib_recall_custody c[]={{1,76,1},{1,20,0},{2,10,1}};uint64_t a,b;assert(mulib_recall_totals(c,3,1,&a,&b)&&a==76&&b==20);
return 0;
}
