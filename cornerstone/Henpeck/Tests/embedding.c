#include "SDK/Henpeck.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"failed %s\n",#x);return 1;}}while(0)
struct artifact {
    char *theory, *proof;
    size_t theory_bytes, proof_bytes;
};
static int sink(void *ctx,const char *theory,size_t nt,const char *proof,size_t np,int axioms){
    if(nt<15||np<5||memcmp(theory,"Firestone.HOL.",14)||memcmp(proof,"FSP1;",5)||axioms)return 1;
    struct artifact *out=ctx;
    out->theory=malloc(nt);
    out->proof=malloc(np);
    if(!out->theory||!out->proof)return 1;
    memcpy(out->theory,theory,nt);
    memcpy(out->proof,proof,np);
    out->theory_bytes=nt;
    out->proof_bytes=np;
    return 0;
}
int main(void){
    const char *source="theory T: HOL { theorem id:forall p:Bool,p->p proof {auto;} }";
    const char *bad="theory B: HOL { theorem fake:false proof {auto;} }";
    const char *next="theory U: HOL { import T; sort New; theorem yes:true proof {auto;} }";
    /* A canonical FSP1 certificate checked under C++ Policy{{"A"}, true}.
     * The same proof must fail under the C workspace's empty allowlist. */
    const char axiom_theory[]="Firestone.HOL.classical.1;1:01:01:01:11:A18:4;7:0;0:1:00:1:00:";
    const char axiom_proof[]="FSP1;1;62:Firestone.HOL.classical.1;1:01:01:01:11:A18:4;7:0;0:1:00:1:00:"
                             "1;0;32;0;0;1:A0;0;0;18:4;7:0;0:1:00:1:00:";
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
    struct artifact original={0}, extended={0};
    CHECK(henpeck_workspace_export(w,"id",sink,&original)==HENPECK_SUCCESS);
    CHECK(original.proof);
    CHECK(henpeck_workspace_export(w,"fake",sink,&extended)==HENPECK_FAILURE&&!extended.proof);
    CHECK(henpeck_workspace_load(w,next,strlen(next))==HENPECK_SUCCESS);
    CHECK(henpeck_workspace_export(w,"yes",sink,&extended)==HENPECK_SUCCESS);
    CHECK(henpeck_workspace_replay(w,original.theory,original.theory_bytes,
                                  original.proof,original.proof_bytes)==HENPECK_SUCCESS);
    CHECK(henpeck_workspace_theorem_count(w)==2u);
    henpeck_workspace_destroy(w);

    w=henpeck_workspace_create(0);CHECK(w);
    CHECK(henpeck_workspace_replay(w,original.theory,original.theory_bytes,
                                  original.proof,original.proof_bytes)==HENPECK_FAILURE);
    CHECK(strstr(henpeck_workspace_error(w),"foundation"));
    const char *constructive="theory I: IHOL { theorem idem:forall p:Bool,p->p proof {sequent;} }";
    const char *excluded="theory E: IHOL { theorem excluded:forall p:Bool,p || !p proof {sequent_classical;} }";
    CHECK(henpeck_workspace_load(w,constructive,strlen(constructive))==HENPECK_SUCCESS);
    CHECK(henpeck_workspace_load(w,excluded,strlen(excluded))==HENPECK_FAILURE);
    CHECK(henpeck_workspace_theorem_count(w)==1u);
    henpeck_workspace_destroy(w);

    w=henpeck_workspace_create(1);CHECK(w);
    CHECK(henpeck_workspace_replay(w,extended.theory,extended.theory_bytes,
                                  original.proof,original.proof_bytes)==HENPECK_FAILURE);
    CHECK(strstr(henpeck_workspace_error(w),"theory identity"));
    CHECK(henpeck_workspace_replay(w,axiom_theory,sizeof axiom_theory-1,
                                  axiom_proof,sizeof axiom_proof-1)==HENPECK_FAILURE);
    CHECK(strstr(henpeck_workspace_error(w),"axiom denied"));
    CHECK(henpeck_workspace_replay(w,original.theory,original.theory_bytes,
                                  original.proof,original.proof_bytes-1)==HENPECK_FAILURE);
    CHECK(henpeck_workspace_replay(w,NULL,0,original.proof,original.proof_bytes)==HENPECK_INVALID_ARGUMENT);
    CHECK(strstr(henpeck_workspace_error(w),"invalid replay arguments"));
    size_t oversized_bytes=16u*1024u*1024u+1u;
    char *oversized=calloc(oversized_bytes,1);
    CHECK(oversized);
    CHECK(henpeck_workspace_replay(w,original.theory,original.theory_bytes,
                                  oversized,oversized_bytes)==HENPECK_FAILURE);
    CHECK(strstr(henpeck_workspace_error(w),"replay byte limit"));
    CHECK(henpeck_workspace_replay(w,original.theory,original.theory_bytes,
                                  original.proof,original.proof_bytes)==HENPECK_SUCCESS);
    CHECK(!*henpeck_workspace_error(w));
    CHECK(henpeck_workspace_theorem_count(w)==0u);
    henpeck_workspace_destroy(w);
    free(oversized);
    free(original.theory);
    free(original.proof);
    free(extended.theory);
    free(extended.proof);
    puts("C embedding ABI passed");return 0;
}
