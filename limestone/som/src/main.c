#ifdef SOM_JIT
#include "som_jit.h"
#endif
#include "som.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static som_value load_file(som_vm *vm,const char *path) {
    FILE *f=fopen(path,"rb");
    if(!f) { perror(path); return NULL; }
    size_t max=4u*1024*1024;
    char *buf=malloc(max+1);
    if(!buf) { fclose(f); return NULL; }
    size_t n=fread(buf,1,max+1,f);
    int bad=ferror(f)||n>max||memchr(buf,0,n);
    fclose(f);
    som_value k=NULL;
    if(bad) fprintf(stderr,"%s: unreadable, binary or larger than 4 MiB\n",path);
    else { buf[n]=0; k=som_load(vm,buf); }
    free(buf);
    return k;
}
int main(int argc,char **argv) {
    som_vm *vm=som_create(NULL);
    if(!vm) return 1;
#ifdef SOM_JIT
    som_jit_enable(vm,8);
#endif
    int i=1,status=1;
    som_value k=NULL,r=NULL;
    while(i<argc&&argv[i][0]!='-') {
        k=load_file(vm,argv[i++]);
        if(!k) goto done;
    }
    if(i+2==argc&&!strcmp(argv[i],"-e")) {
        r=som_eval(vm,argv[i+1]);
        if(r) r=som_send(vm,r,"println",0,NULL);
    } else if(k&&i<argc&&!strcmp(argv[i],"--")) {
        som_value obj=som_send(vm,k,"new",0,NULL);
        som_value args=som_array(vm,(size_t)(argc-i));
        if(!obj||!args) goto done;
        if(!som_put(args,1,som_send(vm,k,"name",0,NULL))) goto done;
        for(int j=i+1;j<argc;j++)
            if(!som_put(args,(size_t)(j-i+1),som_string(vm,argv[j]))) goto done;
        r=som_send(vm,obj,"run:",1,&args);
    } else if(k&&i==argc) {
        som_value obj=som_send(vm,k,"new",0,NULL);
        if(obj) r=som_send(vm,obj,"run",0,NULL);
    } else {
        fputs("usage: som [Class.som ...] [-e 'expression' | -- args...]\n",stderr);
        status=2;
    }
    if(r) status=0;
done:
    if(status&&*som_error(vm)) fprintf(stderr,"som: %s\n",som_error(vm));
    som_destroy(vm);
    return status;
}
