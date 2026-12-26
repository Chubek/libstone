#include "libproof/proof_c.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"C ABI check failed: %s\n",#x);return 1;}}while(0)
struct buffer {char *data;size_t len;};
static struct buffer load(const char *dir,const char *name){
    struct buffer result={NULL,0};
    char path[4096];int n=snprintf(path,sizeof path,"%s/%s",dir,name);
    if(n<0||(size_t)n>=sizeof path)return result;
    FILE *f=fopen(path,"rb");if(!f)return result;
    if(fseek(f,0,SEEK_END)){fclose(f);return result;}
    long len=ftell(f);if(len<0||len>16*1024*1024||fseek(f,0,SEEK_SET)){fclose(f);return result;}
    result.data=malloc((size_t)len+1);
    if(result.data){result.len=fread(result.data,1,(size_t)len,f);if(result.len!=(size_t)len){free(result.data);result.data=NULL;result.len=0;}}
    fclose(f);return result;
}
int main(int argc,char **argv){
    CHECK(argc==2);
    CHECK(fsproof_result_status(NULL)==FSPROOF_RESOURCE_LIMIT);
    CHECK(!fsproof_result_admitted(NULL)&&strcmp(fsproof_message(NULL),"allocation failure")==0);
    CHECK(!fsproof_judgment(NULL)&&fsproof_axiom_count(NULL)==0&&!fsproof_axiom(NULL,0));
    fsproof_free(NULL);
    struct buffer theory=load(argv[1],"theory.fst"),proof=load(argv[1],"identity.fsp"),bad=load(argv[1],"false.fsp");
    CHECK(theory.data&&proof.data&&bad.data);
    fsproof_result *invalid=fsproof_check(NULL,0,proof.data,proof.len,NULL,0,1,NULL);
    CHECK(invalid&&fsproof_result_status(invalid)==FSPROOF_ERROR&&!fsproof_result_admitted(invalid));fsproof_free(invalid);
    invalid=fsproof_check(theory.data,theory.len,proof.data,proof.len,NULL,1,1,NULL);
    CHECK(invalid&&fsproof_result_status(invalid)==FSPROOF_ERROR);fsproof_free(invalid);
    const char *null_name[]={NULL};
    invalid=fsproof_check(theory.data,theory.len,proof.data,proof.len,null_name,1,1,NULL);
    CHECK(invalid&&fsproof_result_status(invalid)==FSPROOF_ERROR);fsproof_free(invalid);
    invalid=fsproof_check_dtt(NULL,0,NULL);
    CHECK(invalid&&fsproof_result_status(invalid)==FSPROOF_ERROR);fsproof_free(invalid);
    fsproof_result *r=fsproof_check(theory.data,theory.len,proof.data,proof.len,NULL,0,1,NULL);
    CHECK(fsproof_result_status(r)==FSPROOF_CHECKED&&fsproof_result_admitted(r)&&fsproof_judgment(r)&&fsproof_axiom_count(r)==0);fsproof_free(r);
    r=fsproof_check(theory.data,theory.len,bad.data,bad.len,NULL,0,1,NULL);
    CHECK(!fsproof_result_admitted(r)&&fsproof_result_status(r)==FSPROOF_ERROR);fsproof_free(r);
    fsproof_limits low=fsproof_default_limits();low.steps=1;
    r=fsproof_check(theory.data,theory.len,proof.data,proof.len,NULL,0,1,&low);
    CHECK(!fsproof_result_admitted(r)&&fsproof_result_status(r)==FSPROOF_RESOURCE_LIMIT);fsproof_free(r);
    free(theory.data);free(proof.data);free(bad.data);
    theory=load(argv[1],"axiom.fst");proof=load(argv[1],"axiom.fsp");CHECK(theory.data&&proof.data);
    r=fsproof_check(theory.data,theory.len,proof.data,proof.len,NULL,0,1,NULL);CHECK(!fsproof_result_admitted(r));fsproof_free(r);
    const char *names[]={"A"};r=fsproof_check(theory.data,theory.len,proof.data,proof.len,names,1,1,NULL);
    CHECK(fsproof_result_admitted(r)&&fsproof_result_status(r)==FSPROOF_AXIOM_DEPENDENT&&fsproof_axiom_count(r)==1&&strcmp(fsproof_axiom(r,0),"A")==0&&!fsproof_axiom(r,1));fsproof_free(r);
    free(theory.data);free(proof.data);
    proof=load(argv[1],"identity.fsd");CHECK(proof.data);
    r=fsproof_check_dtt(proof.data,proof.len,NULL);CHECK(fsproof_result_admitted(r)&&fsproof_result_status(r)==FSPROOF_CHECKED);fsproof_free(r);free(proof.data);
    puts("native C ABI admission and provenance passed");return 0;
}
