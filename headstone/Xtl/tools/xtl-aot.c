/* Generate standalone C for a validated, deliberately bounded expr subset. */
#include "il/il.h"
#include "compiler/expr.h"
#include "aot_integer.h"
#include "aot_script.h"
int main(int argc,char **argv) {
    if(argc==5 && !strcmp(argv[1],"--script") && !strcmp(argv[3],"-o"))
        return aot_script_file(argv[2],argv[4]);
    if(argc!=5 || strcmp(argv[1],"-e") || strcmp(argv[3],"-o")) {
        fprintf(stderr,"usage: %s -e 'integer expression' -o file.c | --script file.tcl -o file.c\n",argv[0]); return 2;
    }
    Xtl_ILUnit u; Xtl_ILUnitInit(&u);
    u.resultTemp=Xtl_LowerArithmetic(&u,argv[2],strlen(argv[2]),1);
    char error[256]; int rc=1;
    if(u.resultTemp<0 || !Xtl_ILEmitDone(&u) || Xtl_ILVerify(&u,error,sizeof error)) {
        fputs("unsupported or invalid expression\n",stderr); goto done;
    }
    /* Generate in memory-backed temporary storage first; do not truncate the
     * requested destination for an unsupported expression. */
    FILE *tmp=tmpfile();
    if(!tmp) { perror("tmpfile"); goto done; }
    if(!aot_emit(tmp,&u,stderr) || fflush(tmp) || fseek(tmp,0,SEEK_SET)) {
        fputs("unsupported native subset or output error\n",stderr); fclose(tmp); goto done;
    }
    FILE *out=fopen(argv[4],"wb");
    if(!out) { perror(argv[4]); fclose(tmp); goto done; }
    char buf[4096]; size_t n; int ok=1;
    while((n=fread(buf,1,sizeof buf,tmp))!=0) if(fwrite(buf,1,n,out)!=n){ok=0;break;}
    if(ferror(tmp))ok=0;
    if(fclose(out))ok=0;
    fclose(tmp); rc=ok?0:1;
    if(!ok) fputs("output write failed\n",stderr);
done:
    Xtl_ILUnitFree(&u); return rc;
}
