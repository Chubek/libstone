/** @file mulib-vcsodb.h
 * @brief Object database backend contract with verified reads and loose backend.
 * Define MULIB_IMPL_VCSODB and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSODB_H
#define MULIB_VCSODB_H
#include "mulib-vcsloose.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    void *context; unsigned width;
    int (*read)(void *,const mulib_vcsoid_t *,size_t,unsigned *,mulib_buffer_t *);
    int (*write)(void *,unsigned,const void *,size_t,mulib_vcsoid_t *);
} mulib_vcsodb_t;
/* Directory and backend context borrowed. */
int mulib_vcsodb_loose(mulib_vcsodb_t *,const char *,unsigned);
int mulib_vcsodb_read(const mulib_vcsodb_t *,const mulib_vcsoid_t *,size_t,unsigned *,mulib_buffer_t *);
int mulib_vcsodb_write(const mulib_vcsodb_t *,unsigned,const void *,size_t,mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSODB) && !defined(MULIB_VCSODB_IMPLEMENTED)
#define MULIB_VCSODB_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
static int mulib_vcsodb_loose_read_(void *ctx,const mulib_vcsoid_t *id,size_t max,unsigned *t,mulib_buffer_t *out){
    size_t cap=max> (SIZE_MAX-65536)/2?SIZE_MAX:max*2+65536;
    return mulib_vcsloose_read(ctx,id,cap,max,t,out);
}
int mulib_vcsodb_read(const mulib_vcsodb_t *db,const mulib_vcsoid_t *id,size_t max,unsigned *t,mulib_buffer_t *out){
    mulib_buffer_t b={0};mulib_vcsoid_t actual;unsigned type=0;
    if(!db||!db->read||!id||id->length!=db->width||!t||!out)return 0;
    int ok=db->read(db->context,id,max,&type,&b)&&b.length<=max&&mulib_vcsobject_id(db->width,type,b.data,b.length,&actual)&&mulib_vcsoid_equal(id,&actual)&&mulib_buffer_append(out,b.data,b.length);
    mulib_buffer_free(&b);if(ok)*t=type;return ok;
}
int mulib_vcsodb_loose(mulib_vcsodb_t *db,const char *dir,unsigned w){
    if(!db||!dir||(w!=20&&w!=32))return 0;
    db->context=(void *)dir;db->width=w;db->read=mulib_vcsodb_loose_read_;db->write=NULL;return 1;
}
int mulib_vcsodb_write(const mulib_vcsodb_t *db,unsigned type,const void *p,size_t n,mulib_vcsoid_t *out){
    mulib_vcsoid_t expected,actual;
    if(!db||!out||!mulib_vcsobject_id(db->width,type,p,n,&expected))return 0;
    int ok=db->write?db->write(db->context,type,p,n,&actual):
        db->read==mulib_vcsodb_loose_read_&&mulib_vcsloose_write(db->context,db->width,type,p,n,&actual);
    if(!ok||!mulib_vcsoid_equal(&actual,&expected))return 0;
    *out=actual;return 1;
}
#endif
