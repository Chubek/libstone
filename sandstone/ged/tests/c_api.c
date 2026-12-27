#include <ged/ged.h>
#include <assert.h>
#include <string.h>
int main(void){
    ged_error e;ged_limits l;ged_limits_init(&l);l.decode_cache_entries=4;
    ged_runtime *r=ged_runtime_create(&l,&e);assert(r&&ged_abi_version()==1);
    uint64_t rev=0;assert(ged_load_reference(r,"rv64-mini",0,&rev,&e)==GED_OK&&rev);
    ged_context c;ged_context_init(&c);ged_session *s=ged_open(r,"rv64-mini",&c,&e);assert(s);
    assert(ged_session_revision(s)==rev&&ged_session_form_count(s)>0&&ged_session_profile_json(s));
    ged_catalog *catalog=ged_catalog_create(r,&e);assert(ged_catalog_count(catalog)==1&&!strcmp(ged_catalog_name(catalog,0),"rv64-mini"));
    ged_runtime_destroy(r);ged_catalog_destroy(catalog);
    uint64_t args[]={1,2,3};ged_result *b=ged_encode(s,"rv64.add",args,3,&e);assert(b&&ged_result_status(b)==GED_OK);
    size_t n;const uint8_t *bytes=ged_result_bytes(b,&n);assert(n==4);
    ged_stream *st=ged_stream_create(s,100,&e);assert(st);
    assert(ged_stream_feed(st,bytes,2,&e)==GED_OK);ged_result *partial=ged_stream_peek(st,&e);assert(ged_result_status(partial)==GED_NEED_MORE);
    assert(ged_stream_feed(st,bytes+2,2,&e)==GED_OK);assert(ged_stream_consume(st,partial,&e)!=GED_OK);
    ged_result_destroy(partial);ged_result *d=ged_stream_peek(st,&e);
    assert(ged_result_status(d)==GED_OK&&!strcmp(ged_result_form(d),"rv64.add"));
    const uint64_t *v=ged_result_operands(d,&n);assert(n==3&&v[2]==3);
    assert(ged_stream_consume(st,d,&e)==GED_OK&&ged_stream_offset(st)==104);
    ged_result *exact=ged_reencode(s,d,1,&e);assert(ged_result_status(exact)==GED_OK);
    ged_encoder *encoder=ged_encoder_create(s,100,&e);assert(encoder);
    ged_result *app=ged_encoder_append_decoded(encoder,d,1,&e);assert(ged_result_status(app)==GED_OK);
    assert(ged_encoder_offset(encoder)==104&&ged_encoder_buffered(encoder)==4);
    ged_result *taken=ged_encoder_take(encoder,&e);const uint8_t *take_bytes=ged_result_bytes(taken,&n);
    assert(take_bytes&&n==4&&!memcmp(take_bytes,bytes,4)&&ged_encoder_buffered(encoder)==0);
    ged_result_destroy(taken);ged_result_destroy(app);ged_encoder_destroy(encoder);
    ged_result_destroy(exact);ged_stream_finish(st);ged_result *end=ged_stream_peek(st,&e);assert(ged_result_status(end)==GED_END);
    ged_result_destroy(end);ged_stream_destroy(st);ged_result_destroy(b);ged_result_destroy(d);ged_session_destroy(s);
}
