#include "mulib-scrape-validate.h"
#include <assert.h>
#include <stdio.h>

static void check_digest(const unsigned char digest[32], const char *hex) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < 32; ++i) {
    assert(digits[digest[i] >> 4] == hex[i * 2]);
    assert(digits[digest[i] & 15] == hex[i * 2 + 1]);
  }
}
int main(void) {
  static const size_t lengths[] = {0,55,56,63,64,65,1000};
  static const char *hex[] = {
    "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
    "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318",
    "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a",
    "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34",
    "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb",
    "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0",
    "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"};
  char input[1000]; unsigned char digest[32]; memset(input,'a',sizeof input);
  for (size_t i=0;i<sizeof lengths/sizeof *lengths;i++) {
    msk_view v={input,lengths[i]}; assert(mulib_scrape_sha256(v,digest)); check_digest(digest,hex[i]);
  }
  assert(mulib_scrape_sha256((msk_view){NULL,0},digest)); check_digest(digest,hex[0]);
  assert(!mulib_scrape_sha256((msk_view){NULL,1},digest));
  msk_view doc=msk_v("price: 12"); mulib_scrape_provenance proof, old;
  assert(mulib_scrape_provenance_make(doc,7,2,msk_v("price"),msk_v("rule"),NULL,&proof));
  check_digest(proof.lineage,"688c44ad3c5d4007cf05ec809237c51ea1decaa999c54bfb4ad82eeca1fc0ec6");
  assert(mulib_scrape_provenance_verify(doc,msk_v("price"),msk_v("rule"),NULL,&proof));
  assert(!mulib_scrape_provenance_verify(doc,msk_v("price"),msk_v("other"),NULL,&proof));
  unsigned char parent[32]={1};
  assert(!mulib_scrape_provenance_verify(doc,msk_v("price"),msk_v("rule"),parent,&proof));
  old=proof; assert(!mulib_scrape_provenance_make(doc,SIZE_MAX,1,msk_v("price"),msk_v("rule"),NULL,&proof));
  assert(!memcmp(&old,&proof,sizeof proof));
  mulib_scrape_field_spec s[]={{"price",MULIB_SCRAPE_V_INTEGER,1,1,8,0,100},{"active",MULIB_SCRAPE_V_BOOL,1,0,8,0,0}};
  mulib_scrape_field_value v[]={{"price","12","rule",&proof,NULL},{"active","true",NULL,NULL,NULL}};
  size_t bad=99;
  assert(mulib_scrape_validate_fields(s,2,v,2,doc,&bad)==MULIB_SCRAPE_VALID);
  v[0].value="13"; assert(mulib_scrape_validate_fields(s,2,v,2,doc,&bad)==MULIB_SCRAPE_INVALID_EVIDENCE && bad==0);
  v[0].value="101"; assert(mulib_scrape_validate_fields(s,2,v,2,doc,&bad)==MULIB_SCRAPE_INVALID_VALUE);
  v[0].value="12"; v[1].value="yes"; assert(mulib_scrape_validate_fields(s,2,v,2,doc,&bad)==MULIB_SCRAPE_INVALID_VALUE && bad==1);
  v[1].value="true"; v[1].name="price"; assert(mulib_scrape_validate_fields(s,2,v,2,doc,&bad)==MULIB_SCRAPE_DUPLICATE_FIELD && bad==1);
  assert(mulib_scrape_validate_fields(s,2,v,1,doc,&bad)==MULIB_SCRAPE_MISSING_FIELD && bad==1);
  s[1].name="price"; assert(mulib_scrape_validate_fields(s,2,v,1,doc,&bad)==MULIB_SCRAPE_INVALID_SCHEMA && bad==1);
  puts("worker 07 provenance and validation tests passed"); return 0;
}
