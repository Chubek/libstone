/** Bounded federated search over caller-supplied synchronous providers.
 *
 * C11: include normally for static inline definitions. For C++ callers, compile
 * one C translation unit with MULIB_SCRAPE_FEDERATED_EXTERNAL defined before
 * inclusion; C++ sees declarations with C linkage. Initialize result objects to
 * zero before first use and release them with mulib_scrape_federated_free.
 * Providers own their contexts and must be safe to run concurrently. A callback
 * must populate its result only using add, and must not retain the result.
 */
#ifndef MULIB_SCRAPE_FEDERATED_H
#define MULIB_SCRAPE_FEDERATED_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { char *url, *title; double score; uint64_t providers; } mulib_scrape_federated_hit;
typedef struct { mulib_scrape_federated_hit *hits; size_t count, cap, limit; } mulib_scrape_federated_results;
typedef int (*mulib_scrape_provider_fn)(void *, const char *, mulib_scrape_federated_results *);
typedef struct { mulib_scrape_provider_fn fetch; void *user; double weight; } mulib_scrape_federated_provider;

#if defined(__cplusplus)
#define MSK_FED_API extern
#elif defined(MULIB_SCRAPE_FEDERATED_EXTERNAL)
#define MSK_FED_API
#else
#define MSK_FED_API static inline
#endif

/* Duplicate URLs retain the highest-scoring title and OR provider masks.
 * Fragment and literal dot-segment normalization uses the shared URL helper. */
MSK_FED_API void mulib_scrape_federated_free(mulib_scrape_federated_results *r);
MSK_FED_API int mulib_scrape_federated_add(mulib_scrape_federated_results *r, const char *url, const char *title, double score, uint64_t mask);
/* Success replaces out, sorted by descending weighted maximum then URL; failure
 * leaves out unchanged. failed, if supplied, receives the complete provider
 * failure mask after callbacks finish, even if merging later fails. Invalid
 * arguments leave both outputs unchanged. At least one provider must succeed. */
MSK_FED_API int mulib_scrape_federated_run(const mulib_scrape_federated_provider *p, size_t n, const char *query, size_t parallel, size_t per_provider, size_t final_limit, mulib_scrape_federated_results *out, uint64_t *failed);

#ifdef __cplusplus
}
#else
#include "detail/mulib-scrape-kit.h"
#if !defined(__STDC_NO_THREADS__)
#include <threads.h>
#endif

MSK_FED_API void
mulib_scrape_federated_free(mulib_scrape_federated_results *r)
{
  if (!r) return;
  for (size_t i = 0; i < r->count; i++) { free(r->hits[i].url); free(r->hits[i].title); }
  free(r->hits);
  *r = (mulib_scrape_federated_results){0};
}

MSK_FED_API int
mulib_scrape_federated_add(mulib_scrape_federated_results *r, const char *url, const char *title, double score, uint64_t mask)
{
  if (!r || !url || !title || strlen(title) > 8192 || !isfinite(score) || score < 0 || !mask) return 0;
  char *u = msk_resolve(url, url);
  if (!u) return 0;
  for (size_t i = 0; i < r->count; i++)
    if (!strcmp(r->hits[i].url, u)) {
      free(u);
      if (score > r->hits[i].score) {
        char *t = msk_dup(msk_v(title));
        if (!t) return 0;
        free(r->hits[i].title); r->hits[i].title = t; r->hits[i].score = score;
      }
      r->hits[i].providers |= mask;
      return 1;
    }
  if (r->count >= r->limit) { free(u); return 0; }
  mulib_scrape_federated_hit *hits = msk_reserve(r->hits, &r->cap, r->count + 1, sizeof *r->hits);
  if (!hits) { free(u); return 0; }
  r->hits = hits;
  char *t = msk_dup(msk_v(title));
  if (!t) { free(u); return 0; }
  r->hits[r->count++] = (mulib_scrape_federated_hit){u, t, score, mask};
  return 1;
}

typedef struct { const mulib_scrape_federated_provider *p; const char *query; mulib_scrape_federated_results r; int ok; } msk_fed_task;
static inline int msk_fed_worker(void *arg) { msk_fed_task *t = arg; t->ok = t->p->fetch(t->p->user, t->query, &t->r); return 0; }
static inline int msk_fed_cmp(const void *a, const void *b) {
  const mulib_scrape_federated_hit *x = a, *y = b;
  if (x->score != y->score) return x->score > y->score ? -1 : 1;
  return strcmp(x->url, y->url);
}

MSK_FED_API int
mulib_scrape_federated_run(const mulib_scrape_federated_provider *p, size_t n, const char *query, size_t parallel, size_t per_provider, size_t final_limit, mulib_scrape_federated_results *out, uint64_t *failed)
{
  if (!p || !n || n > 64 || !query || !parallel || !per_provider || per_provider > 10000 || !final_limit || !out) return 0;
  for (size_t i = 0; i < n; i++) if (!p[i].fetch || !isfinite(p[i].weight) || p[i].weight < 0) return 0;
  msk_fed_task tasks[64] = {0};
  for (size_t i = 0; i < n; i++) { tasks[i].p = p + i; tasks[i].query = query; tasks[i].r.limit = per_provider; }
  for (size_t i = 0; i < n;) {
    size_t m = n - i; if (m > parallel) m = parallel;
#if !defined(__STDC_NO_THREADS__)
    thrd_t th[64]; int started[64] = {0};
    for (size_t j = 0; j < m; j++)
      if (m > 1 && thrd_create(&th[j], msk_fed_worker, &tasks[i+j]) == thrd_success) started[j] = 1;
      else msk_fed_worker(&tasks[i+j]);
    for (size_t j = 0; j < m; j++) if (started[j]) thrd_join(th[j], NULL);
#else
    for (size_t j = 0; j < m; j++) msk_fed_worker(&tasks[i+j]);
#endif
    i += m;
  }
  mulib_scrape_federated_results r = {0}; r.limit = n * per_provider;
  uint64_t bad = 0; size_t successes = 0; int ok = 1;
  for (size_t i = 0; i < n; i++)
    if (!tasks[i].ok) bad |= UINT64_C(1) << i; else successes++;
  for (size_t i = 0; i < n && ok; i++) {
    if (!tasks[i].ok) continue;
    for (size_t j = 0; j < tasks[i].r.count; j++) {
      mulib_scrape_federated_hit *h = &tasks[i].r.hits[j];
      if (!mulib_scrape_federated_add(&r, h->url, h->title, h->score * p[i].weight, UINT64_C(1) << i)) { ok = 0; break; }
    }
  }
  for (size_t i = 0; i < n; i++) mulib_scrape_federated_free(&tasks[i].r);
  if (failed) *failed = bad;
  if (!ok || !successes) { mulib_scrape_federated_free(&r); return 0; }
  if (r.count > 1) qsort(r.hits, r.count, sizeof *r.hits, msk_fed_cmp);
  while (r.count > final_limit) { r.count--; free(r.hits[r.count].url); free(r.hits[r.count].title); }
  r.limit = final_limit; mulib_scrape_federated_free(out); *out = r; return 1;
}
#endif
#undef MSK_FED_API
#endif
