#define MULIB_IMPL_DECISIONTABLE
#include "mulib-decisiontable.h"
#include <assert.h>
int main(void) {
mulib_decisiontable_rule r[]={{3,4,9},{0,0,5}};int32_t a;assert(mulib_decisiontable_eval(r,2,3,&a)&&a==9);assert(mulib_decisiontable_eval(r,2,7,&a)&&a==5);
return 0;
}
