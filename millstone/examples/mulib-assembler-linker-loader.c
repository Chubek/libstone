#include <stdio.h>
#include "mulib-asmexpr.h"
#include "mulib-asmdata.h"
#include "mulib-linktlslayout.h"
#include "mulib-linktlsimage.h"

int main(void)
{
    /* Assemble .word 0x1234 and .org 8, then plan two thread images. */
    mulib_asmexpr expr;
    unsigned char code[8], initial[]={42,0,0,0}, thread_a[64], thread_b[64];
    size_t used=0;
    mulib_linktlslayout_module module={8,4,4,0};
    mulib_linktlslayout_slot slot;
    mulib_linktlslayout layout;
    mulib_linktlsimage_template image={initial,sizeof(initial)};
    if(!mulib_asmexpr_parse("0x1234",6,&expr)||
       !mulib_asmdata_repeat(code,sizeof(code),&used,(uint64_t)expr.addend,2,1,0,0)||
       !mulib_asmdata_org(code,sizeof(code),&used,sizeof(code),0)||
       !mulib_linktlslayout_plan(&module,1,MULIB_LINKTLSLAYOUT_II,16,8,&slot,&layout)||
       layout.size>sizeof(thread_a)||
       !mulib_linktlsimage_init(thread_a,sizeof(thread_a),&module,&slot,&image,1)||
       !mulib_linktlsimage_init(thread_b,sizeof(thread_b),&module,&slot,&image,1)) return 1;
    ++thread_a[slot.offset];
    printf("assembled bytes: %02x %02x, section size %zu\n",code[0],code[1],used);
    printf("TLS TP offset %lld: thread A=%u, thread B=%u\n",
        (long long)slot.tp_offset,thread_a[slot.offset],thread_b[slot.offset]);
    return 0;
}
