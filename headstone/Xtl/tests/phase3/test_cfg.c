#include "il/il.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main(void) {
    Xtl_ILUnit u; char err[256]; Xtl_ILUnitInit(&u);
    int c=Xtl_ILAllocTemp(&u), x=Xtl_ILAllocTemp(&u), y=Xtl_ILAllocTemp(&u);
    CHECK(Xtl_ILEmitConst(&u,c,"0",1));
    CHECK(Xtl_ILEmitJumpIfFalse(&u,c,3,1));
    CHECK(Xtl_ILEmitConst(&u,x,"42",1));
    CHECK(Xtl_ILEmitArith(&u,XTL_IL_ADD,y,c,x,1));
    CHECK(Xtl_ILEmitDone(&u)); u.resultTemp=y;
    CHECK(Xtl_ILVerify(&u,err,sizeof err)!=0);
    CHECK(Xtl_ILPatchJump(&u,1,2));
    CHECK(Xtl_ILVerify(&u,err,sizeof err)==0);
    Xtl_ILUnitFree(&u);
    Xtl_ILUnitInit(&u); x=Xtl_ILAllocTemp(&u);
    CHECK(Xtl_ILEmitJump(&u,2,1)); CHECK(Xtl_ILEmitConst(&u,x,"1",1));
    CHECK(Xtl_ILEmitDone(&u)); u.resultTemp=x;
    CHECK(Xtl_ILVerify(&u,err,sizeof err)!=0);
    Xtl_ILUnitFree(&u); return 0;
}
