#include "mulib-binlayout.h"
#include "mulib-relocamd64.h"
#include <stdio.h>
int main(void){
    mulib_binlayout a[]={{16,16,0},{8,8,0}};
    uint64_t end;
    unsigned char instruction[4]={0};
    if(!mulib_binlayout_plan(a,2,0x400000,&end)||
       !mulib_relocamd64_apply(instruction,4,2,a[1].offset,-4,a[0].offset))return 1;
    printf("PC-relative field = %u, image size = %llu\n",instruction[0],(unsigned long long)(end-0x400000));
    return 0;
}
