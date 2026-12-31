# mulib-cdcl

`mulib_cdcl_solve_ex` implements unit propagation, reason tracking, first-UIP conflict resolution, learned clauses, and nonchronological backjumping. Explicit search and learned-clause bounds; max 256 variables. Status 1 SAT, 0 UNSAT, 2 budget exhausted, -1 invalid, -2 allocation failure. The legacy 24-variable solve delegates to the new solver. This solver uses a straightforward clause scan rather than watched literals or industrial restart/eviction heuristics. Caller model is valid only on SAT.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {const int *lits;size_t n;} mulib_cdcl_clause;
int mulib_cdcl_propagate(const mulib_cdcl_clause *c,size_t m,size_t n,int8_t *a);
int mulib_cdcl_solve(const mulib_cdcl_clause *c,size_t m,size_t n,uint64_t budget,int8_t *model);
```
