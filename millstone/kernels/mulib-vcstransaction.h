/** @file mulib-vcstransaction.h
 * @brief Prepare all loose-ref compare-and-swap updates before committing; report partial commit on I/O failure.
 * Define MULIB_IMPL_VCSTRANSACTION and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSTRANSACTION_H
#define MULIB_VCSTRANSACTION_H
#include "mulib-vcsrefs.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *name; const mulib_vcsoid_t *expected; mulib_vcsoid_t next; } mulib_vcstransaction_update;
int mulib_vcstransaction_apply(const char *,const mulib_vcstransaction_update *,size_t,size_t *committed);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSTRANSACTION) && !defined(MULIB_VCSTRANSACTION_IMPLEMENTED)
#define MULIB_VCSTRANSACTION_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcstransaction_apply(const char *dir,const mulib_vcstransaction_update *u,size_t n,size_t *committed){
    if(!dir||(!u&&n)||!committed||n>SIZE_MAX/sizeof(mulib_lockfile_t))return 0;
    *committed=0;mulib_lockfile_t *locks=calloc(n?n:1,sizeof *locks);if(!locks)return 0;int ok=0;
    for(size_t i=0;i<n;i++){
        char hex[65];mulib_vcsoid_t old;if(!mulib_vcsrefs_valid(u[i].name)||!mulib_vcsoid_format(&u[i].next,hex))goto done;
        char *p=mv_join(dir,u[i].name);if(!p)goto done;
        if(!mulib_lockfile_acquire(p,&locks[i])){free(p);goto done;}
        size_t z;unsigned char *raw=mulib_fs_read_bounded(p,4096,&z);free(p);
        if(raw){while(z&&(raw[z-1]=='\n'||raw[z-1]=='\r'))z--;int direct=mulib_vcsoid_parse((const char *)raw,z,&old);free(raw);if(!direct)goto done;}
        int found=mulib_vcsrefs_resolve(dir,u[i].name,&old);
        if(u[i].expected?(!found||!mulib_vcsoid_equal(u[i].expected,&old)):found)goto done;
        if(!mulib_lockfile_write(&locks[i],hex,strlen(hex))||!mulib_lockfile_write(&locks[i],"\n",1))goto done;
    }
    for(size_t i=0;i<n;i++){if(!mulib_lockfile_commit(&locks[i]))goto done;(*committed)++;}
    ok=1;
done:for(size_t i=0;i<n;i++)mulib_lockfile_rollback(&locks[i]);free(locks);return ok;
}
#endif
