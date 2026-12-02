/* Illustrative C11 ABI declaration. No implementation is required. */
#ifndef DYNAMO_SUPEROPT_H
#define DYNAMO_SUPEROPT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dynamo_search   dynamo_search;
typedef struct dynamo_candidate dynamo_candidate;

typedef enum dynamo_verdict {
    DYNAMO_PROVED = 0,
    DYNAMO_DISPROVED,
    DYNAMO_UNKNOWN,
    DYNAMO_TRUSTED_ASSUMPTION
} dynamo_verdict;

dynamo_search    *dynamo_search_create(const char *grammar, const char *objective);
void              dynamo_search_destroy(dynamo_search *s);
int               dynamo_search_step(dynamo_search *s, dynamo_candidate *out);
dynamo_verdict    dynamo_search_verify(dynamo_search *s, const dynamo_candidate *c);
size_t            dynamo_search_candidates(const dynamo_search *s);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_SUPEROPT_H */
