/* Snapshot a Mune state's ly1 services together with existing YANTLR bindings.
 * Define MULIB_IMPL_YANTLR_MUNE in one C11 translation unit. */
#ifndef MULIB_YANTLR_MUNE_H
#define MULIB_YANTLR_MUNE_H
#include "mulib-yantlr.h"
#include "mulib-mune.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_ly1 mulib_ly1_t;
mulib_ly1_t *mulib_ly1_create(mulib_mune_state_t *, const mulib_yantlr_binding_t *, size_t);
const mulib_yantlr_binding_t *mulib_ly1_bindings(const mulib_ly1_t *, size_t *);
void mulib_ly1_destroy(mulib_ly1_t *);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_YANTLR_MUNE) && !defined(MULIB_YANTLR_MUNE_IMPLEMENTED)
#define MULIB_YANTLR_MUNE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
typedef mulib_mune_value_t ly1_lua_;
typedef const mulib_yantlr_value_t ly1_val_;
typedef struct { mulib_ly1_t *owner; ly1_lua_ fn; } ly1_entry_;
struct mulib_ly1 {
    mulib_mune_state_t *state;
    mulib_mune_result_t *roots;
    ly1_lua_ null, array;
    size_t count, base_count;
    void *native_context;
    mulib_yantlr_binding_t *bindings;
    ly1_entry_ *entries;
};
typedef struct {
    mulib_ly1_t *lib;
    mulib_yantlr_run_t *run;
    mulib_mune_result_t *roots;
    size_t remaining;
} ly1_call_;

static int ly1_push_(ly1_call_ *c, ly1_val_ *v, ly1_lua_ *out, unsigned depth) {
    mulib_mune_state_t *s = c->lib->state;
    size_t i,n;
    const char *p;
    if (depth > 64 || !c->remaining) return 0;
    --c->remaining;
    switch (mulib_yantlr_typeof(v)) {
    case MULIB_YANTLR_NULL: *out=c->lib->null; return 1;
    case MULIB_YANTLR_BOOL: *out=mulib_mune_boolean(mulib_yantlr_boolean(v)); return 1;
    case MULIB_YANTLR_NUMBER: *out=mulib_mune_number(mulib_yantlr_numeric(v)); return 1;
    case MULIB_YANTLR_STRING:
        p=mulib_yantlr_text(v,&n);
        return !mulib_mune_make_string(s,p,n,out) && mulib_mune_result_push(c->roots,*out);
    case MULIB_YANTLR_ARRAY: case MULIB_YANTLR_RECORD:
        if (mulib_mune_make_table(s,out) || !mulib_mune_result_push(c->roots,*out)) return 0;
        if (mulib_yantlr_typeof(v)==MULIB_YANTLR_ARRAY &&
            mulib_mune_set_metatable(s,*out,c->lib->array)) return 0;
        for (i=0;i<mulib_yantlr_size(v);++i) {
            ly1_lua_ key,child;
            if (mulib_yantlr_typeof(v)==MULIB_YANTLR_ARRAY) key=mulib_mune_integer((int64_t)i+1);
            else {
                p=mulib_yantlr_key(v,i,&n);
                if (mulib_mune_make_string(s,p,n,&key) || !mulib_mune_result_push(c->roots,key)) return 0;
            }
            if (!ly1_push_(c,mulib_yantlr_at(v,i),&child,depth+1) ||
                mulib_mune_raw_set(s,*out,key,child)) return 0;
        }
        return 1;
    default: return 0;
    }
}

static ly1_val_ *ly1_read_(ly1_call_ *c, ly1_lua_ v, unsigned depth) {
    mulib_yantlr_run_t *r=c->run;
    mulib_mune_state_t *s=c->lib->state;
    ly1_lua_ k,x,mt;
    size_t len, cursor=0, count=0, i=0;
    int status, array=0;
    const char *p, **keys;
    ly1_val_ **values, *result=NULL;
    if (depth>64 || !c->remaining) return NULL;
    --c->remaining;
    switch (v.type) {
    case MULIB_MUNE_NIL: return mulib_yantlr_null(r);
    case MULIB_MUNE_INTEGER:
        if (v.as.integer < -9007199254740991LL || v.as.integer > 9007199254740991LL) return NULL;
        return mulib_yantlr_number(r,(double)v.as.integer);
    case MULIB_MUNE_NUMBER: return mulib_yantlr_number(r,v.as.number);
    case MULIB_MUNE_BOOLEAN: return mulib_yantlr_bool(r,v.as.boolean);
    case MULIB_MUNE_STRING:
        p=mulib_mune_value_string(v,&len);
        return mulib_yantlr_string(r,p,len);
    case MULIB_MUNE_TABLE: break;
    default: return NULL;
    }
    if (v.as.object==c->lib->null.as.object) return mulib_yantlr_null(r);
    if (mulib_mune_get_metatable(s,v,&mt)) return NULL;
    array=mt.type==MULIB_MUNE_TABLE && mt.as.object==c->lib->array.as.object;
    while ((status=mulib_mune_table_next(s,v,&cursor,&k,&x))>0) {
        if (k.type==MULIB_MUNE_INTEGER) array=1;
        if (++count>c->remaining) return NULL;
    }
    if (status<0) return NULL;
    keys=calloc(count+1,sizeof *keys);
    values=calloc(count+1,sizeof *values);
    if (!keys || !values) goto done;
    cursor=0;
    while (mulib_mune_table_next(s,v,&cursor,&k,&x)>0) {
        size_t slot=i++;
        if (array) {
            if (k.type!=MULIB_MUNE_INTEGER || k.as.integer<1 || (uint64_t)k.as.integer>count) goto done;
            slot=(size_t)k.as.integer-1;
        } else {
            keys[slot]=mulib_mune_value_string(k,&len);
            if (!keys[slot] || memchr(keys[slot],0,len)) goto done;
        }
        if (!(values[slot]=ly1_read_(c,x,depth+1))) goto done;
    }
    result=array?mulib_yantlr_array(r,values,count):mulib_yantlr_record(r,keys,values,count);
done:
    free(keys); free(values);
    return result;
}

#include "mulib-yantlr-ly1-native.h"

static int ly1_invoke_(mulib_yantlr_run_t *r, ly1_val_ *const *a, size_t n,
                       ly1_val_ **out, void *user) {
    ly1_entry_ *e=user;
    mulib_mune_state_t *s=e->owner->state;
    mulib_mune_result_t *result=NULL;
    ly1_call_ c={e->owner,r,mulib_mune_result_create(s),100000};
    mulib_mune_error_t err={0};
    ly1_lua_ args[256];
    size_t i;
    int activated=0;
    *out=NULL;
    if (!c.roots || n>256) goto done;
    for (i=0;i<n;++i) if (!ly1_push_(&c,a[i],args+i,0)) goto done;
    if (!(activated=ly1_native_activate_(e->owner,&c))) goto done;
    if (mulib_mune_call(s,e->fn,args,n,&result,&err)) {
        mulib_yantlr_fail(r,MULIB_YANTLR_PROVIDER,err.message?err.message:"ly1: Lua error");
        goto done;
    }
    if (mulib_mune_result_count(result)==1)
        *out=ly1_read_(&c,mulib_mune_result_get(result,0),0);
done:
    if (activated) ly1_native_deactivate_(e->owner);
    mulib_mune_result_destroy(result);
    mulib_mune_result_destroy(c.roots);
    return *out!=NULL || mulib_yantlr_fail(r,MULIB_YANTLR_PROVIDER,"ly1: expected convertible arguments and one data result");
}

void mulib_ly1_destroy(mulib_ly1_t *l) {
    if (!l) return;
    ly1_native_detach_(l);
    mulib_mune_result_destroy(l->roots);
    free(l->bindings); free(l->entries); free(l);
}
const mulib_yantlr_binding_t *mulib_ly1_bindings(const mulib_ly1_t *l,size_t *n) {
    if (n) *n=l?l->count:0;
    return l?l->bindings:NULL;
}
mulib_ly1_t *mulib_ly1_create(mulib_mune_state_t *s,const mulib_yantlr_binding_t *base,size_t count) {
    ly1_lua_ lib,reg,k,v,arity,fn;
    size_t cursor=0,n=0,i,len;
    int status;
    mulib_ly1_t *l;
    if (!s || (count && !base) || mulib_mune_get_global(s,"ly1",&lib) ||
        mulib_mune_get_field(s,lib,"services",&reg) || reg.type!=MULIB_MUNE_TABLE) return NULL;
    while ((status=mulib_mune_table_next(s,reg,&cursor,&k,&v))>0) ++n;
    if (status<0 || count>=SIZE_MAX-n) return NULL;
    l=calloc(1,sizeof *l);
    if (!l) return NULL;
    l->state=s; l->count=count; l->base_count=count;
    l->roots=mulib_mune_result_create(s);
    l->bindings=calloc(count+n+1,sizeof *l->bindings);
    l->entries=calloc(n+1,sizeof *l->entries);
    if (!l->roots || !l->bindings || !l->entries ||
        mulib_mune_get_field(s,lib,"null",&l->null) || l->null.type!=MULIB_MUNE_TABLE ||
        mulib_mune_get_field(s,lib,"array",&l->array) || l->array.type!=MULIB_MUNE_TABLE ||
        !mulib_mune_result_push(l->roots,l->null) || !mulib_mune_result_push(l->roots,l->array)) goto fail;
    if (count) memcpy(l->bindings,base,count*sizeof *base);
    cursor=0;
    while (mulib_mune_table_next(s,reg,&cursor,&k,&v)>0) {
        const char *name=mulib_mune_value_string(k,&len);
        size_t j=l->count-count;
        if (j>=n || !name || !len || memchr(name,0,len) || v.type!=MULIB_MUNE_TABLE ||
            mulib_mune_get_field(s,v,"arity",&arity) || arity.type!=MULIB_MUNE_INTEGER ||
            arity.as.integer<1 || arity.as.integer>256 ||
            mulib_mune_get_field(s,v,"fn",&fn) || fn.type!=MULIB_MUNE_FUNCTION ||
            !mulib_mune_result_push(l->roots,k) || !mulib_mune_result_push(l->roots,fn)) goto fail;
        for (i=0;i<l->count;++i)
            if (!l->bindings[i].name || !strcmp(name,l->bindings[i].name)) goto fail;
        l->entries[j]=(ly1_entry_){l,fn};
        l->bindings[l->count++]=(mulib_yantlr_binding_t){name,(size_t)arity.as.integer,ly1_invoke_,NULL,l->entries+j};
    }
    if (!ly1_native_init_(l)) goto fail;
    return l;
fail:
    mulib_ly1_destroy(l);
    return NULL;
}
#endif
