/* Validate signed synthesizer artifact manifests against an execution policy. */
#ifndef MULIB_SYNTH_ARTIFACT_H
#define MULIB_SYNTH_ARTIFACT_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint32_t abi;uint64_t capabilities,artifact_size;uint8_t spec_digest[32],artifact_digest[32];} mulib_synth_artifact_manifest;
typedef struct {uint32_t abi;uint64_t allowed_capabilities,max_size;uint8_t spec_digest[32];} mulib_synth_artifact_policy;
typedef int (*mulib_synth_artifact_digest)(void *,const uint8_t *,size_t,uint8_t [32]);
typedef int (*mulib_synth_artifact_verify)(void *,const uint8_t *,size_t,const uint8_t *,size_t);
static inline int mulib_synth_artifact_authorize(const mulib_synth_artifact_manifest *m,const mulib_synth_artifact_policy *p,const uint8_t *bytes,size_t n,const uint8_t *signature,size_t sn,mulib_synth_artifact_digest digest,mulib_synth_artifact_verify verify,void *ctx) {
    if(!m||!p||!bytes||!n||!signature||!sn||!digest||!verify||!m->abi||m->abi!=p->abi||(m->capabilities&~p->allowed_capabilities)||m->artifact_size!=n||m->artifact_size>p->max_size||memcmp(m->spec_digest,p->spec_digest,32))return 0;
    uint8_t hash[32],wire[88];
    if(!digest(ctx,bytes,n,hash)||memcmp(hash,m->artifact_digest,32))return 0;
    memcpy(wire,"IMA1",4);mulib_im_put(wire+4,m->abi,4);mulib_im_put(wire+8,m->capabilities,8);mulib_im_put(wire+16,m->artifact_size,8);memcpy(wire+24,m->spec_digest,32);memcpy(wire+56,m->artifact_digest,32);
    return verify(ctx,wire,sizeof wire,signature,sn)!=0;
}
#endif /* MULIB_SYNTH_ARTIFACT_H */
