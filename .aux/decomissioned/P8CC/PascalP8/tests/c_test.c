#include <pascalp8/pascalp8.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(e) do { if(!(e)) { fprintf(stderr,"line %d: %s (%s)\n",__LINE__,#e,err); return 1; } } while(0)
int main(void) {
    const char* source="program Test: integer; begin return 6*7 end.";
    char err[256]={0};size_t n=0;
    CHECK(pascalp8_compile(source,strlen(source),NULL,&n,err,sizeof err)==P8CODE_OK);
    CHECK(n>4);
    uint8_t* buf=malloc(n);CHECK(buf!=NULL);memset(buf,0x55,n);
    size_t insufficient=n-1;
    CHECK(pascalp8_compile(source,strlen(source),buf,&insufficient,err,sizeof err)==P8CODE_BUFFER);
    CHECK(insufficient==n);for(size_t i=0;i<n;++i)CHECK(buf[i]==0x55);
    CHECK(pascalp8_compile("wrong",5,buf,&insufficient,err,sizeof err)==P8CODE_INVALID);
    CHECK(insufficient==n&&err[0]);for(size_t i=0;i<n;++i)CHECK(buf[i]==0x55);
    CHECK(pascalp8_compile(source,strlen(source),buf,&n,err,sizeof err)==P8CODE_OK);
    p8code_module* m=NULL;
    CHECK(p8code_load(buf,n,&m,err,sizeof err)==P8CODE_OK);
    uint64_t value=0,steps=0;size_t results=1;
    CHECK(p8code_run(m,NULL,0,&value,&results,1000,&steps,err,sizeof err)==P8CODE_OK);
    CHECK(value==42&&results==1&&steps>0);p8code_destroy(m);free(buf);
    puts("Pascal-P8 C ABI passed");return 0;
}
