#define MULIB_IMPL_CRDT_ORSET
#include "mulib-crdt-orset.h"
#include <assert.h>
int main(void) {
mulib_crdt_orset_entry e[3];size_t n=0;assert(mulib_crdt_orset_merge_entry(e,&n,3,(mulib_crdt_orset_entry){7,1,0}));mulib_crdt_orset_remove(e,n,7);assert(!mulib_crdt_orset_contains(e,n,7));assert(mulib_crdt_orset_merge_entry(e,&n,3,(mulib_crdt_orset_entry){7,2,0})&&mulib_crdt_orset_contains(e,n,7));
return 0;
}
