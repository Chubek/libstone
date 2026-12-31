#ifdef NDEBUG
#undef NDEBUG
#endif
#include <p8code/p8code.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char* text=".sig 1 5 1 5\n.func 0 0 0\n.block 0\nLOD 0 0\nLDI 5 1\nADD 5 0\nRET\n.end\n";
    p8code_module* m=NULL;
    char error[128];
    assert(p8code_assemble(text,strlen(text),&m,error,sizeof error)==P8CODE_OK);
    size_t n=0;assert(p8code_encode(m,NULL,&n,error,sizeof error)==P8CODE_OK);
    uint8_t* b=malloc(n);assert(b);
    assert(p8code_encode(m,b,&n,error,sizeof error)==P8CODE_OK);
    p8code_destroy(m);m=NULL;
    assert(p8code_load(b,n,&m,error,sizeof error)==P8CODE_OK);
    free(b);
    uint64_t arg=41,r=999,steps=0;
    n=0;assert(p8code_run(m,&arg,1,&r,&n,100,&steps,error,sizeof error)==P8CODE_BUFFER&&r==999&&steps==0&&n==1);
    n=1;assert(p8code_run(m,&arg,1,&r,&n,100,&steps,error,sizeof error)==P8CODE_OK&&r==42&&steps==4);
    r=999;assert(p8code_run(m,&arg,1,&r,&n,1,&steps,error,sizeof error)==P8CODE_TRAP&&r==999&&steps==0);
    p8code_destroy(m);return 0;
}
