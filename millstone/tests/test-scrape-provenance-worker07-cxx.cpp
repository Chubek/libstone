#include "mulib-scrape-validate.h"
#include <cassert>
int main() {
  const char doc[] = "42";
  msk_view v = {doc, 2}, label = {"n", 1}, method = {"raw", 3};
  mulib_scrape_provenance proof;
  assert(mulib_scrape_provenance_make(v, 0, 2, label, method, nullptr, &proof));
  mulib_scrape_field_spec spec = {"n", MULIB_SCRAPE_V_INTEGER, 1, 1, 2, 0, 50};
  mulib_scrape_field_value value = {"n", doc, "raw", &proof, nullptr};
  assert(mulib_scrape_validate_fields(&spec, 1, &value, 1, v, nullptr) == MULIB_SCRAPE_VALID);
}
