#include "SDK/Henpeck.h"
#include <string.h>
#include <stdio.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"failed %s\n",#x);return 1;}}while(0)
static int sink(void *ctx,const char *theory,size_t nt,const char *proof,size_t np,int axioms){
    int *called=ctx;
    if(nt<15||np<5||memcmp(theory,"Firestone.HOL.",14)||memcmp(proof,"FSP1;",5)||axioms)return 1;
    ++*called;return 0;
}
int main(void){
    const char *source="theory T: HOL { theorem id:forall p:Bool,p->p proof {auto;} }";
    const char *bad="theory B: HOL { theorem fake:false proof {auto;} }";
    CHECK(henpeck_embedding_version()==1u);
    CHECK(henpeck_workspace_create(3)==NULL);
    henpeck_workspace *w=henpeck_workspace_create(1);CHECK(w);
    CHECK(henpeck_workspace_load(w,source,strlen(source))==HENPECK_SUCCESS);
    CHECK(henpeck_workspace_theorem_count(w)==1u);
    CHECK(!strcmp(henpeck_workspace_theorem_name(w,0),"id"));
    CHECK(!henpeck_workspace_theorem_name(w,1));
    CHECK(henpeck_workspace_load(w,bad,strlen(bad))==HENPECK_FAILURE);
    CHECK(strlen(henpeck_workspace_error(w))>0);
    CHECK(henpeck_workspace_theorem_count(w)==1u);
    int called=0;
    CHECK(henpeck_workspace_export(w,"id",sink,&called)==HENPECK_SUCCESS);
    CHECK(called==1);
    CHECK(henpeck_workspace_export(w,"fake",sink,&called)==HENPECK_FAILURE&&called==1);
    henpeck_workspace_destroy(w);
    puts("C embedding ABI passed");return 0;
}
