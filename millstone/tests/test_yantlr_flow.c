#include "../library/yantlr/y1-flow.h"
#include <assert.h>
static int output(void *u,const char *s,size_t n){return fwrite(s,1,n,u)==n;}
int main(int argc,char **argv){
 /* Factorial loop, a subroutine, bounded memory, unreachable instruction. */
 const y1f_ins code[]={
 {Y1F_ARG,0,0,0},{Y1F_CONST,1,1,0},{Y1F_CONST,2,1,0},
 {Y1F_LT,3,2,0},{Y1F_BR,3,5,8},{Y1F_CALL,13,0,0},
 {Y1F_SUB,0,0,2},{Y1F_JMP,3,0,0},{Y1F_CONST,4,0,0},
 {Y1F_STORE,4,1,0},{Y1F_LOAD,5,4,0},{Y1F_RETURN,5,0,0},
 {Y1F_RETURN,0,0,0},{Y1F_MUL,1,1,0},{Y1F_RET,0,0,0}};
 const y1f_program p={code,15,6,1,1}; unsigned char seen[15];uint32_t x=5;
 y1f_result z=y1f_run(&p,&x,1,1000);assert(z.status==Y1F_OK&&z.value==120);
 assert(y1f_reach(&p,seen)==14&&!seen[12]);
 assert(y1f_run(&p,&x,1,1).status==Y1F_FUEL);
 assert(y1f_run(&p,NULL,0,100).status==Y1F_BAD_ARGS);
 x=0;assert(y1f_run(&p,&x,1,100).value==1);
 { const y1f_ins bad[]={{Y1F_JMP,1,0,0}};const y1f_program q={bad,1,1,0,0};assert(!y1f_validate(&q,NULL)); }
 { const y1f_ins div[]={{Y1F_DIV,0,0,0},{Y1F_RETURN,0,0,0}};const y1f_program q={div,2,1,0,0};assert(y1f_run(&q,NULL,0,9).status==Y1F_DIVZERO); }
 { const y1f_ins mem[]={{Y1F_LOAD,0,0,0},{Y1F_RETURN,0,0,0}};const y1f_program q={mem,2,1,0,0};assert(y1f_run(&q,NULL,0,9).status==Y1F_BOUNDS); }
 { const y1f_ins call[]={{Y1F_CALL,0,0,0},{Y1F_RETURN,0,0,0}};const y1f_program q={call,2,1,0,0};assert(y1f_run(&q,NULL,0,1000).status==Y1F_STACK); }
 if(argc==2){FILE *f=fopen(argv[1],"wb");assert(f);assert(y1f_emit_c(&p,"factorial",output,f));assert(!fclose(f));}
 return 0;
}
