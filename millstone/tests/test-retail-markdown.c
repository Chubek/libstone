#define MULIB_IMPL_RETAIL_MARKDOWN
#include "mulib-retail-markdown.h"
#include <assert.h>
int main(void) {
mulib_retail_markdown_candidate c[]={{10,2},{8,5}};size_t k;int64_t v;assert(mulib_retail_markdown_choose(c,2,5,2,1,&k,&v)&&k==1&&v==30);
return 0;
}
