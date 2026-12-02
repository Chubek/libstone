#include <assert.h>
#include <float.h>
#include <math.h>
#include <string.h>
#include "mulib-scrape-federated.h"

struct fixture { const char *url, *title; double score; int ok; };
static int provider(void *ctx, const char *query, mulib_scrape_federated_results *r)
{
  struct fixture *f = ctx;
  assert(!strcmp(query, "query"));
  if (f->url) assert(mulib_scrape_federated_add(r, f->url, f->title, f->score, 1));
  return f->ok;
}
int main(void)
{
  struct fixture f[] = {
    {"https://example.com/a#one", "first", 2, 1},
    {"https://example.com/a#two", "better", 3, 1},
    {"https://example.com/b", "discarded", 5, 0},
    {"https://example.com/z", "tie", 3, 1}
  };
  mulib_scrape_federated_provider p[] = {
    {provider, &f[0], 1}, {provider, &f[1], 1},
    {provider, &f[2], 1}, {provider, &f[3], 1}
  };
  mulib_scrape_federated_results r = {0}; uint64_t bad = 99;
  assert(mulib_scrape_federated_run(p, 4, "query", 3, 2, 1, &r, &bad));
  assert(bad == 4 && r.count == 1 && r.limit == 1);
  assert(!strcmp(r.hits[0].url, "https://example.com/a"));
  assert(!strcmp(r.hits[0].title, "better"));
  assert(r.hits[0].score == 3 && r.hits[0].providers == 3);
  assert(mulib_scrape_federated_add(&r, "https://example.com/a#x", "lower", 1, 8));
  assert(r.hits[0].providers == 11 && !strcmp(r.hits[0].title, "better"));
  assert(!mulib_scrape_federated_add(&r, "https://example.com/new", "full", 1, 1));
  assert(!mulib_scrape_federated_add(&r, NULL, "bad", 1, 1));
  assert(!mulib_scrape_federated_add(&r, "https://example.com/a", "bad", NAN, 1));
  p[0].weight = DBL_MAX; f[0].score = 2;
  assert(!mulib_scrape_federated_run(p, 4, "query", 1, 2, 2, &r, &bad));
  assert(bad == 4 && r.count == 1 && r.hits[0].providers == 11);
  p[0].weight = -1; bad = 123;
  assert(!mulib_scrape_federated_run(p, 4, "query", 1, 2, 2, &r, &bad));
  assert(bad == 123 && r.count == 1);
  p[0].weight = 1;
  for (size_t i = 0; i < 4; ++i) f[i].ok = 0;
  assert(!mulib_scrape_federated_run(p, 4, "query", 2, 2, 2, &r, &bad));
  assert(bad == 15 && r.count == 1);
  mulib_scrape_federated_free(&r);
  return 0;
}
