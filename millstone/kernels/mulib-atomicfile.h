/** @file mulib-atomicfile.h
 * @brief POSIX atomic replacement with exclusive lock and fsync of new contents.
 * Define MULIB_IMPL_ATOMICFILE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_ATOMICFILE_H
#define MULIB_ATOMICFILE_H
#include "mulib-lockfile.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_atomicfile_write(const char *,const void *,size_t);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ATOMICFILE) && !defined(MULIB_ATOMICFILE_IMPLEMENTED)
#define MULIB_ATOMICFILE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_atomicfile_write(const char *p,const void *data,size_t n){
    mulib_lockfile_t l={-1,NULL,NULL};
    if(!mulib_lockfile_acquire(p,&l))return 0;
    if(!mulib_lockfile_write(&l,data,n)){mulib_lockfile_rollback(&l);return 0;}
    return mulib_lockfile_commit(&l);
}
#endif
