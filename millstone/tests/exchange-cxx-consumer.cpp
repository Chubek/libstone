#include "mulib-data-envelope.h"
#include "mulib-exchange-binary.h"
#include "mulib-exchange-json.h"
#include <cassert>
#include <cstring>
int main()
{
    const char input[]="{\"value\":42}";
    mulib_ex_node nodes[16]{};
    unsigned char bytes[128]{},scratch[128]{},wire[128]{},hash[32]{};
    mulib_ex_arena a{nodes,16,0,bytes,sizeof bytes,0};
    mulib_ex_options o=mulib_ex_default_options();
    o.allowed_loss=MULIB_EX_LOSS_TYPE;
    size_t written=0,digest_length=0;
    unsigned loss=0;
    assert(mulib_ex_transcode(mulib_ex_json_codec(),mulib_ex_cbor_codec(),
      reinterpret_cast<const unsigned char *>(input),std::strlen(input),
      &o,&o,&a,scratch,sizeof scratch,wire,sizeof wire,&written,&loss)==MULIB_EX_OK);
    assert(loss==MULIB_EX_LOSS_TYPE);
    mulib_envelope env{};
    env.version=1;
    env.format_id={reinterpret_cast<const unsigned char *>("cbor"),4};
    env.content_type={reinterpret_cast<const unsigned char *>("application/cbor"),16};
    env.body={wire,written};env.declared_wire_length=written;env.declared_decoded_length=written;
    assert(mulib_envelope_digest(MULIB_ENVELOPE_INTEGRITY_SHA256,env.body,hash,sizeof hash,&digest_length)==1);
    env.integrity={MULIB_ENVELOPE_INTEGRITY_SHA256,{hash,digest_length}};
    assert(mulib_envelope_validate(&env,nullptr)==1 && mulib_envelope_check_integrity(&env)==1);
    mulib_buffer_t decoded{};
    assert(mulib_envelope_decode(&env,nullptr,1,nullptr,nullptr,&decoded)==1);
    assert(decoded.length==written&&!std::memcmp(decoded.data,wire,written));
    mulib_buffer_free(&decoded);
    wire[0]^=1;
    assert(mulib_envelope_check_integrity(&env)==0);
    return 0;
}
