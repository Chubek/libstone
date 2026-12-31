# mulib-cdcl

Bounded SAT solving with unit propagation and learned decision clauses.

Exact bounded enumeration with separate propagation primitive. No implication graph, learned clauses or nonchronological backtracking yet; status 2 budget exhausted.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {const int *lits;size_t n;} mulib_cdcl_clause;
int mulib_cdcl_propagate(const mulib_cdcl_clause *c,size_t m,size_t n,int8_t *a);
int mulib_cdcl_solve(const mulib_cdcl_clause *c,size_t m,size_t n,uint64_t budget,int8_t *model);
```
