#include "../kernels/mulib-crawl-persistence.h"
#include <cassert>
#include <cstdio>
int main() {
  auto *s=mulib_crawl_scheduler_create(4,1,0,10,2);
  assert(s && mulib_crawl_scheduler_enqueue(s,"https://example.test/",0)==1);
  mulib_crawl_lease l{};
  assert(mulib_crawl_scheduler_take(s,0,&l));
  assert(mulib_crawl_scheduler_finish(s,&l,1,1,0));
  mulib_crawl_lease_free(&l);
  FILE *f=tmpfile(); assert(f && mulib_crawl_persistence_write(s,f));
  rewind(f); assert(mulib_crawl_persistence_read(s,f,2)); fclose(f);
  msk_buf snapshot{};
  assert(mulib_crawl_persistence_encode(s,&snapshot));
  assert(mulib_crawl_persistence_decode(s,msk_span(snapshot.p,snapshot.n),3));
  msk_free(&snapshot);
  mulib_crawl_scheduler_destroy(s);
}
