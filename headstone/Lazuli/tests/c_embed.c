#include "lazuli/lazuli_c.h"
#include <assert.h>
#include <string.h>
int main(void){
    lazuli_options_v1 opt={LAZULI_ABI_VERSION,sizeof(opt),10000,0,0,0,0};
    lazuli_session_v1* s=lazuli_create_v1(&opt);assert(s);
    lazuli_result_v1 r=lazuli_eval_v1(s,"x = 40",6);assert(r.status==LAZULI_OK);
    r=lazuli_eval_v1(s,"x + 2",5);assert(r.status==LAZULI_OK&&r.text_size==2&&!memcmp(r.text,"42",2));
    r=lazuli_eval_v1(s,"if true",7);assert(r.status==LAZULI_INCOMPLETE);
    r=lazuli_eval_v1(s,"1 / 0",5);assert(r.status==LAZULI_RUNTIME);
    lazuli_destroy_v1(s);assert(!lazuli_create_v1(&(lazuli_options_v1){99,sizeof(opt),0,0,0,0,0}));
    return 0;
}
