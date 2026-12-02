#include "mulib-scrape-federated.h"
#include <cassert>
#include <cstring>
static int provider(void *, const char *, mulib_scrape_federated_results *r)
{
  return mulib_scrape_federated_add(r, "https://example.com/#fragment", "title", 1, 1);
}
int main()
{
  mulib_scrape_federated_provider p = {provider, nullptr, 1};
  mulib_scrape_federated_results r = {};
  assert(mulib_scrape_federated_run(&p, 1, "q", 1, 1, 1, &r, nullptr));
  assert(r.count == 1 && !std::strcmp(r.hits[0].url, "https://example.com/"));
  mulib_scrape_federated_free(&r);
}
