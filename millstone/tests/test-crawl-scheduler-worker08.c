#include "../kernels/mulib-crawl-persistence.h"
#include <assert.h>
#include <stdio.h>

static void test_scheduler(void) {
  mulib_crawl_scheduler s; mulib_crawl_lease a={0}, b={0};
  mulib_crawl_scheduler_stats st;
  assert(mulib_crawl_scheduler_init(&s, 8, 1, 5, 10, 2));
  assert(mulib_crawl_scheduler_enqueue(&s,"https://example.com/a#x",0)==1);
  assert(mulib_crawl_scheduler_enqueue(&s,"https://example.com/a#y",0)==2);
  assert(mulib_crawl_scheduler_enqueue(&s,"http://example.com:8080/b",12)==1);
  assert(mulib_crawl_scheduler_enqueue(&s,"https://other.test/c",1)==1);
  assert(mulib_crawl_scheduler_take(&s,0,&a));
  assert(!mulib_crawl_scheduler_take(&s,0,&b));
  assert(mulib_crawl_scheduler_take(&s,1,&b));
  assert(mulib_crawl_scheduler_finish(&s,&b,2,1,0));
  mulib_crawl_lease_free(&b);
  assert(mulib_crawl_scheduler_inspect(&s,10,&st));
  assert(st.queued==2 && st.active==0 && st.succeeded==1 && st.exhausted==0);
  assert(!mulib_crawl_scheduler_finish(&s,&a,10,1,0));
  assert(mulib_crawl_scheduler_take(&s,10,&b));
  assert(b.id==a.id && b.token!=a.token && b.attempts==2);
  assert(mulib_crawl_scheduler_finish(&s,&b,11,0,3));
  assert(mulib_crawl_scheduler_inspect(&s,11,&st) && st.exhausted==1);
  mulib_crawl_lease_free(&a); mulib_crawl_lease_free(&b);
  assert(!mulib_crawl_scheduler_take(&s,14,&a));
  assert(mulib_crawl_scheduler_take(&s,15,&a));
  assert(mulib_crawl_scheduler_finish(&s,&a,16,0,4));
  mulib_crawl_lease_free(&a);
  assert(!mulib_crawl_scheduler_take(&s,19,&a));
  assert(mulib_crawl_scheduler_take(&s,20,&a));
  assert(mulib_crawl_scheduler_finish(&s,&a,21,1,0));
  mulib_crawl_lease_free(&a); mulib_crawl_scheduler_free(&s);
}

static void test_recovery(void) {
  mulib_crawl_scheduler src,dst; mulib_crawl_lease old={0}, current={0}, fresh={0};
  msk_buf snap={0}; mulib_crawl_scheduler_stats st;
  assert(mulib_crawl_scheduler_init(&src,4,1,0,100,3));
  assert(mulib_crawl_scheduler_enqueue(&src,"https://a.test/",0)==1);
  assert(mulib_crawl_scheduler_take(&src,0,&old));
  assert(mulib_crawl_persistence_encode(&src,&snap));
  assert(mulib_crawl_scheduler_init(&dst,4,1,0,100,3));
  assert(mulib_crawl_scheduler_enqueue(&dst,"https://a.test/",0)==1);
  assert(mulib_crawl_scheduler_take(&dst,0,&current));
  assert(mulib_crawl_scheduler_finish(&dst,&current,1,0,0));
  mulib_crawl_lease_free(&current);
  assert(mulib_crawl_scheduler_take(&dst,1,&current));
  assert(mulib_crawl_persistence_decode(&dst,(msk_view){snap.p,snap.n},2));
  assert(mulib_crawl_scheduler_inspect(&dst,2,&st) && st.queued==1);
  assert(mulib_crawl_scheduler_take(&dst,2,&fresh));
  assert(fresh.token>current.token && fresh.attempts==2);
  assert(!mulib_crawl_scheduler_finish(&dst,&current,3,1,0));
  assert(!mulib_crawl_scheduler_finish(&dst,&old,3,1,0));
  snap.p[8]^=1;
  assert(!mulib_crawl_persistence_decode(&dst,(msk_view){snap.p,snap.n},3));
  assert(mulib_crawl_scheduler_finish(&dst,&fresh,3,1,0));
  snap.p[8]^=1;
  for(size_t i=0;i<snap.n;i++) assert(!mulib_crawl_persistence_decode(&dst,(msk_view){snap.p,i},3));
  FILE *f=tmpfile(); assert(f);
  assert(mulib_crawl_persistence_write(&dst,f)); rewind(f);
  assert(mulib_crawl_persistence_read(&src,f,4)); fclose(f);
  assert(mulib_crawl_scheduler_inspect(&src,4,&st) && st.succeeded==1);
  mulib_crawl_lease_free(&old); mulib_crawl_lease_free(&current); mulib_crawl_lease_free(&fresh);
  msk_free(&snap); mulib_crawl_scheduler_free(&src); mulib_crawl_scheduler_free(&dst);
}
int main(void) { test_scheduler(); test_recovery(); puts("scheduler/persistence worker08: ok"); return 0; }
