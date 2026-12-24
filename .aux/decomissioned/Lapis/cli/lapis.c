#define LAPIS_IMPLEMENTATION
#include "lapis.h"

static void usage(FILE *out){
    fputs("usage: lapis [-d|--disassemble] [-p|--print-result] [-e CODE | FILE | -]\n",out);
}
static char *read_source(FILE *f,size_t *length){
    size_t n=0,c=4096;char *p=malloc(c);
    if(!p)return NULL;
    for(;;){
        if(n==c){
            if(c>=4u*1024u*1024u){int extra=fgetc(f);if(extra==EOF&&!ferror(f))break;free(p);return NULL;}
            c*=2;char *q=realloc(p,c);if(!q){free(p);return NULL;}p=q;
        }
        size_t k=fread(p+n,1,c-n,f);n+=k;
        if(!k){if(ferror(f)){free(p);return NULL;}break;}
    }
    *length=n;return p;
}
int main(int argc,char **argv){
    const char *expression=NULL,*path=NULL;
    int disasm=0,print=0;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"-h")||!strcmp(argv[i],"--help")){usage(stdout);return 0;}
        if(!strcmp(argv[i],"-d")||!strcmp(argv[i],"--disassemble")){disasm=1;continue;}
        if(!strcmp(argv[i],"-p")||!strcmp(argv[i],"--print-result")){print=1;continue;}
        if(!strcmp(argv[i],"-e")&&i+1<argc&&!path&&!expression){expression=argv[++i];continue;}
        if(!path&&!expression&&(argv[i][0]!='-'||!strcmp(argv[i],"-"))){path=argv[i];continue;}
        usage(stderr);return 2;
    }
    char *owned=NULL;size_t n=0;
    if(expression)n=strlen(expression);
    else{
        FILE *f=!path||!strcmp(path,"-")?stdin:fopen(path,"rb");
        if(!f){perror(path);return 2;}
        owned=read_source(f,&n);if(f!=stdin)fclose(f);
        if(!owned){fputs("lapis: unable to read source or source exceeds limit\n",stderr);return 2;}
        expression=owned;
    }
    lapis_error error;lapis_program *program=NULL;lapis_value result;
    lapis_status status=lapis_compile(expression,n,&program,&error);free(owned);
    if(status!=LAPIS_OK){fprintf(stderr,"lapis:%zu:%zu: %s\n",error.line,error.column,error.message);return 1;}
    if(disasm){int ok=lapis_disassemble(program,stdout);lapis_program_free(program);return ok?0:1;}
    lapis_vm *vm=lapis_vm_new(NULL);
    if(!vm){lapis_program_free(program);fputs("lapis: unable to allocate VM\n",stderr);return 1;}
    status=lapis_run(vm,program,&result,&error);
    if(status==LAPIS_OK&&print){status=lapis_inspect(vm,result);if(status==LAPIS_OK&&fputc('\n',stdout)==EOF)status=LAPIS_IO_ERROR;}
    if(status!=LAPIS_OK){if(error.status==LAPIS_OK)fputs("lapis: output error\n",stderr);else fprintf(stderr,"lapis:%zu:%zu: %s\n",error.line,error.column,error.message);}
    lapis_vm_free(vm);lapis_program_free(program);return status==LAPIS_OK?0:1;
}
