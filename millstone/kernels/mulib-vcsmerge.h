/** @file mulib-vcsmerge.h
 * @brief Three-way flat-tree entry merge decisions including delete and mode conflicts.
 * Define MULIB_IMPL_VCSMERGE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSMERGE_H
#define MULIB_VCSMERGE_H
#include "mulib-vcstree.h"
#include "mulib-diff3.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum mulib_vcsmerge_result { MULIB_VCSMERGE_DELETE=0,MULIB_VCSMERGE_OURS=1,MULIB_VCSMERGE_THEIRS=2,MULIB_VCSMERGE_CONFLICT=3 };
unsigned mulib_vcsmerge_entry(const mulib_vcstree_entry *base,const mulib_vcstree_entry *ours,const mulib_vcstree_entry *theirs);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSMERGE) && !defined(MULIB_VCSMERGE_IMPLEMENTED)
#define MULIB_VCSMERGE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
static int mulib_vcsmerge_eq_(const mulib_vcstree_entry *a,const mulib_vcstree_entry *b){return (!a&&!b)||(a&&b&&a->mode==b->mode&&mulib_vcsoid_equal(&a->id,&b->id));}
unsigned mulib_vcsmerge_entry(const mulib_vcstree_entry *b,const mulib_vcstree_entry *o,const mulib_vcstree_entry *t){
    if(mulib_vcsmerge_eq_(o,t)||mulib_vcsmerge_eq_(b,t))return o?MULIB_VCSMERGE_OURS:MULIB_VCSMERGE_DELETE;
    if(mulib_vcsmerge_eq_(b,o))return t?MULIB_VCSMERGE_THEIRS:MULIB_VCSMERGE_DELETE;
    return MULIB_VCSMERGE_CONFLICT;
}
#endif
