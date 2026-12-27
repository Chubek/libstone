/* A typed, policy-checked conversion; build:
 * cc -std=c11 -Ikernels examples/mulib-data-exchange.c -o data-exchange
 */
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_UTF8
#include "mulib-exchange-binary.h"
#include "mulib-exchange-json.h"
#include <stdio.h>
#include <string.h>
int main(void)
{
    static const char input[]="{\"x\":42}";
    mulib_ex_node nodes[16];unsigned char owned[128],scratch[128],output[128];
    mulib_ex_arena a={nodes,16,0,owned,sizeof owned,0};
    const mulib_ex_codec *entries[3];
    mulib_ex_registry r={entries,0,3};
    mulib_ex_options o=mulib_ex_default_options(); size_t n,i; unsigned loss;
    if(mulib_ex_register(&r,mulib_ex_json_codec())||
       mulib_ex_register(&r,mulib_ex_cbor_codec())||
       mulib_ex_register(&r,mulib_ex_msgpack_codec()))return 1;
    /* JSON has an exact number lexeme, whereas CBOR has typed wire integers.
       Permit loss of that distinction, not numeric precision. */
    o.allowed_loss=MULIB_EX_LOSS_TYPE;
    if(mulib_ex_transcode(mulib_ex_find(&r,"json-exact"),mulib_ex_find(&r,"cbor-native"),
        (const unsigned char *)input,strlen(input),&o,&o,&a,scratch,sizeof scratch,output,sizeof output,&n,&loss))return 2;
    for(i=0;i<n;++i)printf("%02x%s",output[i],i+1==n?"\n":" ");
    printf("loss flags = 0x%x\n",loss);
    return 0;
}
