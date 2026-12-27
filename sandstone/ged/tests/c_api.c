#include <ged/ged.h>
#include <assert.h>
#include <string.h>

static int resolve_loop(void *user,const char *name,uint64_t *address){
    if(strcmp(name,"loop"))return 0;
    *address=*(const uint64_t *)user;
    return 1;
}

static void check_relocation(const ged_session *session){
    ged_error error;
    ged_binding bindings[]={{1,0,0},{2,0,0},{8,0,0}};
    ged_result *concrete=ged_encode_symbolic(session,"rv64.beq",bindings,3,&error);
    assert(ged_result_status(concrete)==GED_OK);
    ged_result *checked=ged_relocate(session,concrete,bindings,3,100,0,0,&error);
    assert(ged_result_status(checked)==GED_OK);

    bindings[2].symbol="loop";
    ged_result *symbolic=ged_encode_symbolic(session,"rv64.beq",bindings,3,&error);
    assert(ged_result_status(symbolic)==GED_OK&&ged_result_fixup_count(symbolic)==1);
    ged_result *unresolved=ged_relocate(session,symbolic,bindings,3,100,0,0,&error);
    assert(ged_result_status(unresolved)==GED_NOT_FOUND&&!error.message[0]);
    uint64_t target=108;
    ged_result *resolved=ged_relocate(session,symbolic,bindings,3,100,resolve_loop,&target,&error);
    assert(ged_result_status(resolved)==GED_OK&&ged_result_fixup_count(resolved)==0);
    size_t expected_size,actual_size;
    const uint8_t *expected=ged_result_bytes(concrete,&expected_size);
    const uint8_t *actual=ged_result_bytes(checked,&actual_size);
    assert(expected_size==4&&actual_size==expected_size&&!memcmp(expected,actual,expected_size));
    actual=ged_result_bytes(resolved,&actual_size);
    assert(actual_size==expected_size&&!memcmp(expected,actual,expected_size));

    ged_result_destroy(resolved);
    ged_result_destroy(unresolved);
    ged_result_destroy(symbolic);
    ged_result_destroy(checked);
    ged_result_destroy(concrete);
}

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
    assert(ged_stream_consume(st,partial,&e)==GED_NEED_MORE);
    assert(ged_stream_feed(st,bytes+2,2,&e)==GED_OK);assert(ged_stream_consume(st,partial,&e)==GED_NOT_FOUND);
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
    assert(ged_stream_consume(st,end,&e)==GED_END&&ged_stream_offset(st)==104);
    ged_stream *other=ged_stream_create(s,104,&e);assert(other);
    ged_stream_finish(other);
    assert(ged_stream_consume(other,end,&e)==GED_NOT_FOUND);
    ged_stream_destroy(other);
    check_relocation(s);
    ged_result_destroy(end);ged_stream_destroy(st);ged_result_destroy(b);ged_result_destroy(d);ged_session_destroy(s);
}
