/* Internal Mune bridge helpers. Only used inside mulib-yantlr-mune.h. */
typedef struct {
    mulib_ly1_t *owner;
    ly1_call_ *active;
    ly1_lua_ call, describe, parse;
} ly1_native_;

static const mulib_yantlr_binding_t *ly1_find_base_(ly1_native_ *ctx,const char *name) {
    for(size_t i=0;i<ctx->owner->base_count;++i)
        if(!strcmp(ctx->owner->bindings[i].name,name))return ctx->owner->bindings+i;
    return NULL;
}
static ly1_val_ *ly1_apply_base_(ly1_native_ *ctx,const char *name,ly1_val_ *const *a,size_t n) {
    ly1_call_ *c=ctx->active;
    const mulib_yantlr_binding_t *b=ly1_find_base_(ctx,name);
    ly1_val_ *v;
    if(!b||b->arity!=n||(!b->function&&!b->constant)){
        mulib_yantlr_fail(c->run,MULIB_YANTLR_SERVICE,"ly1.call: missing base service or incorrect arity");return NULL;
    }
    if(b->constant)return mulib_yantlr_from_json(c->run,b->constant);
    v=mulib_yantlr_function(c->run,b->arity,b->function,b->user);
    for(size_t i=0;v&&i<n;++i)v=mulib_yantlr_apply(c->run,v,a[i]);
    return v;
}
static mulib_mune_status_t ly1_native_out_(ly1_native_ *ctx,ly1_val_ *v,mulib_mune_result_t *out) {
    ly1_lua_ result;
    if(!v||!ly1_push_(ctx->active,v,&result,0)||!mulib_mune_result_push(out,result)){
        mulib_yantlr_fail(ctx->active->run,MULIB_YANTLR_PROVIDER,"ly1: result is not transferable");return MULIB_MUNE_RUNTIME;
    }
    return MULIB_MUNE_OK;
}
static mulib_mune_status_t ly1_native_call_(mulib_mune_state_t *s,const ly1_lua_ *a,size_t n,mulib_mune_result_t *out,void *user) {
    ly1_native_ *ctx=user;size_t len;const char *name;ly1_val_ *args[256];(void)s;
    if(!ctx->owner||!ctx->active||!n||n>257)return MULIB_MUNE_RUNTIME;
    name=mulib_mune_value_string(a[0],&len);
    if(!name||memchr(name,0,len))return MULIB_MUNE_INVALID;
    for(size_t i=1;i<n;++i)if(!(args[i-1]=ly1_read_(ctx->active,a[i],0)))return MULIB_MUNE_INVALID;
    return ly1_native_out_(ctx,ly1_apply_base_(ctx,name,args,n-1),out);
}
/* Parse without leaking an opaque PEG object across the Lua boundary. */
static mulib_mune_status_t ly1_native_parse_(mulib_mune_state_t *s,const ly1_lua_ *a,size_t n,mulib_mune_result_t *out,void *user) {
    ly1_native_ *ctx=user;ly1_val_ *v[2];size_t len;const char *dialect="peg";(void)s;
    if(!ctx->owner||!ctx->active||n<2||n>3)return MULIB_MUNE_RUNTIME;
    if(n==3){dialect=mulib_mune_value_string(a[2],&len);if(!dialect||memchr(dialect,0,len))return MULIB_MUNE_INVALID;}
    if(strcmp(dialect,"peg")&&strcmp(dialect,"ebnf"))return MULIB_MUNE_INVALID;
    v[0]=ly1_read_(ctx->active,a[0],0);v[1]=ly1_read_(ctx->active,a[1],0);
    if(!v[0]||!v[1])return MULIB_MUNE_INVALID;
    v[0]=ly1_apply_base_(ctx,!strcmp(dialect,"peg")?"Services[Parse]::PEG":"Services[Parse]::EBNF",v,1);
    if(!v[0])return MULIB_MUNE_RUNTIME;
    return ly1_native_out_(ctx,ly1_apply_base_(ctx,"Services[Parse]::Run",v,2),out);
}
static mulib_mune_status_t ly1_native_describe_(mulib_mune_state_t *s,const ly1_lua_ *a,size_t n,mulib_mune_result_t *out,void *user) {
    ly1_native_ *ctx=user;ly1_call_ *c;ly1_lua_ list,item,name;(void)a;
    if(!ctx->owner||!(c=ctx->active)||n)return MULIB_MUNE_RUNTIME;
    if(mulib_mune_make_table(s,&list)||!mulib_mune_result_push(c->roots,list)||mulib_mune_set_metatable(s,list,c->lib->array))return MULIB_MUNE_MEMORY;
    for(size_t i=0;i<ctx->owner->count;++i){
        const mulib_yantlr_binding_t *b=ctx->owner->bindings+i;
        if(!c->remaining)return MULIB_MUNE_LIMIT;
        --c->remaining;
        if(mulib_mune_make_table(s,&item)||!mulib_mune_result_push(c->roots,item)||
           mulib_mune_make_string(s,b->name,strlen(b->name),&name)||!mulib_mune_result_push(c->roots,name)||
           mulib_mune_set_field(s,item,"name",name)||mulib_mune_set_field(s,item,"arity",mulib_mune_integer((int64_t)b->arity))||
           mulib_mune_set_field(s,item,"base",mulib_mune_boolean(i<ctx->owner->base_count))||
           mulib_mune_raw_set(s,list,mulib_mune_integer((int64_t)i+1),item))return MULIB_MUNE_MEMORY;
    }
    return mulib_mune_result_push(out,list)?MULIB_MUNE_OK:MULIB_MUNE_MEMORY;
}
static int ly1_native_init_(mulib_ly1_t *l) {
    ly1_lua_ owner;void *p=NULL;ly1_native_ *ctx;
    if(mulib_mune_make_userdata(l->state,sizeof *ctx,&owner,&p)||!mulib_mune_result_push(l->roots,owner))return 0;
    ctx=p;ctx->owner=l;l->native_context=ctx;
#define LY1_NATIVE(field,fn) \
    if(mulib_mune_make_function(l->state,fn,ctx,&ctx->field)||!mulib_mune_result_push(l->roots,ctx->field)|| \
       mulib_mune_function_owner(l->state,ctx->field,owner))return 0
    LY1_NATIVE(call,ly1_native_call_);
    LY1_NATIVE(parse,ly1_native_parse_);
    LY1_NATIVE(describe,ly1_native_describe_);
#undef LY1_NATIVE
    return 1;
}
static int ly1_native_activate_(mulib_ly1_t *l,ly1_call_ *c) {
    ly1_native_ *ctx=l->native_context;ly1_lua_ lib;
    if(!ctx||ctx->active||mulib_mune_get_global(l->state,"ly1",&lib)||lib.type!=MULIB_MUNE_TABLE)return 0;
    if(mulib_mune_set_field(l->state,lib,"call",ctx->call)||mulib_mune_set_field(l->state,lib,"parse",ctx->parse)||
       mulib_mune_set_field(l->state,lib,"describe",ctx->describe))return 0;
    ctx->active=c;return 1;
}
static void ly1_native_deactivate_(mulib_ly1_t *l) {
    ly1_native_ *ctx=l->native_context;if(ctx)ctx->active=NULL;
}
static void ly1_native_detach_(mulib_ly1_t *l) {
    ly1_native_ *ctx=l->native_context;if(ctx){ctx->active=NULL;ctx->owner=NULL;l->native_context=NULL;}
}
