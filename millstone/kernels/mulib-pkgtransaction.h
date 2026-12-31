/* Package transaction monotonic state transition with explicit failure.
 * See manual/mulib-pkgtransaction.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGTRANSACTION_H
#define MULIB_PKGTRANSACTION_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgtransaction(unsigned *state,unsigned expected,unsigned next) {
if(!state||*state!=expected||expected>=5||next!=expected+1)return 0;*state=next;return 1;
}

/* Fixed-size write-ahead journal records. Backend must append+sync before
 * acknowledging; apply/undo must be idempotent and sync their own changes. */
enum {MULIB_PKGTX_BEGIN=1,MULIB_PKGTX_INTENT,MULIB_PKGTX_APPLIED,MULIB_PKGTX_COMMIT,
 MULIB_PKGTX_UNDONE,MULIB_PKGTX_ABORT};
#define MULIB_PKGTX_RECORD_SIZE 40
typedef struct {uint64_t id,seq,operation;uint32_t kind;} mulib_pkgtx_record;
typedef int (*mulib_pkgtx_append)(void *,const void *,size_t);
typedef int (*mulib_pkgtx_action)(void *,uint64_t);
typedef struct {mulib_pkgtx_append append;mulib_pkgtx_action apply,undo;void *ctx;} mulib_pkgtx_backend;
static inline void mulib_pkgtx_encode(mulib_pkgtx_record r,unsigned char p[40]){
 memcpy(p,"MPTX",4);mulib_distro_putle(p+4,1,4);mulib_distro_putle(p+8,r.id,8);
 mulib_distro_putle(p+16,r.seq,8);mulib_distro_putle(p+24,r.operation,8);mulib_distro_putle(p+32,r.kind,4);
 mulib_distro_putle(p+36,mulib_distro_crc32(p,36),4);
}
static inline int mulib_pkgtx_decode(const unsigned char p[40],mulib_pkgtx_record *r){
 if(!p||!r||memcmp(p,"MPTX",4)||mulib_distro_le(p+4,4)!=1||mulib_distro_le(p+36,4)!=mulib_distro_crc32(p,36))return 0;
 mulib_pkgtx_record v={mulib_distro_le(p+8,8),mulib_distro_le(p+16,8),mulib_distro_le(p+24,8),(uint32_t)mulib_distro_le(p+32,4)};
 if(!v.id||v.kind<1||v.kind>6)return 0;
 *r=v;return 1;
}
static inline int mulib_pkgtx_log(const mulib_pkgtx_backend *b,uint64_t id,uint64_t seq,uint64_t op,uint32_t kind){
 unsigned char p[40];mulib_pkgtx_record r={id,seq,op,kind};mulib_pkgtx_encode(r,p);return b->append(b->ctx,p,sizeof p)==1;
}
/* Execute an exclusive transaction. If an action or journal append fails,
 * return failure and leave the journal for recovery; do not assume an
 * unsuccessful append was not durable. Operations are stable unique IDs. */
static inline int mulib_pkgtx_execute(const mulib_pkgtx_backend *b,uint64_t id,const uint64_t *ops,size_t n){
 if(!b||!b->append||!b->apply||!b->undo||!id||(!ops&&n)||n>(UINT64_MAX-2)/2)return 0;
 for(size_t i=0;i<n;i++){if(!ops[i])return 0;for(size_t j=0;j<i;j++)if(ops[i]==ops[j])return 0;}
 uint64_t seq=0;if(!mulib_pkgtx_log(b,id,seq++,0,MULIB_PKGTX_BEGIN))return 0;
 for(size_t i=0;i<n;i++){
  if(!mulib_pkgtx_log(b,id,seq++,ops[i],MULIB_PKGTX_INTENT)||b->apply(b->ctx,ops[i])!=1||
     !mulib_pkgtx_log(b,id,seq++,ops[i],MULIB_PKGTX_APPLIED))return 0;
 }
 return mulib_pkgtx_log(b,id,seq,0,MULIB_PKGTX_COMMIT);
}
/* Recovery of one journal. Ignore only a torn partial final record; caller
 * must truncate that suffix before allowing new appends. Full corrupted
 * records fail closed. Undo every intent (even without APPLIED) in reverse,
 * recording progress. Repeated recovery after interrupted undo is safe. */
static inline int mulib_pkgtx_recover(const mulib_pkgtx_backend *b,const void *bytes,size_t n,
 uint64_t *ops,size_t cap,size_t *valid_bytes){
 if(!b||!b->undo||!b->append||(!bytes&&n)||!ops||!valid_bytes)return 0;
 *valid_bytes=n-n%40;
 if(n%40)return 2; /* truncate to valid_bytes and retry */
 if(!n)return 1;
 const unsigned char *p=(const unsigned char *)bytes;
 size_t count=0;uint64_t id=0,seq=0;int pending=0,undoing=0,terminal=0;
 for(size_t at=0;at<n;at+=40){
  mulib_pkgtx_record r;if(!mulib_pkgtx_decode(p+at,&r)||r.seq!=seq++||terminal)return 0;
  if(!at){if(r.kind!=MULIB_PKGTX_BEGIN||r.operation)return 0;id=r.id;continue;}
  if(r.id!=id)return 0;
  if(r.kind==MULIB_PKGTX_INTENT){
   if(pending||undoing||!r.operation||count==cap)return 0;
   for(size_t j=0;j<count;j++)if(ops[j]==r.operation)return 0;
   ops[count++]=r.operation;pending=1;
  }else if(r.kind==MULIB_PKGTX_APPLIED){if(!pending||!count||r.operation!=ops[count-1]||undoing)return 0;pending=0;}
  else if(r.kind==MULIB_PKGTX_COMMIT){if(pending||undoing||r.operation)return 0;terminal=1;}
  else if(r.kind==MULIB_PKGTX_UNDONE){if(!count||r.operation!=ops[count-1])return 0;count--;undoing=1;pending=0;}
  else if(r.kind==MULIB_PKGTX_ABORT){if(count||r.operation)return 0;terminal=1;}
  else return 0;
 }
 if(terminal)return 1;
 while(count){
  uint64_t op=ops[count-1];if(b->undo(b->ctx,op)!=1||!mulib_pkgtx_log(b,id,seq++,op,MULIB_PKGTX_UNDONE))return 0;
  count--;
 }
 return mulib_pkgtx_log(b,id,seq,0,MULIB_PKGTX_ABORT);
}
#if defined(MULIB_PKGTX_POSIX)
#include <unistd.h>
#include <errno.h>
/* Exclusive fd opened O_APPEND, regular file, caller holds transaction lock. */
static inline int mulib_pkgtx_append_sync(void *ctx,const void *data,size_t n){
 if(!ctx||(!data&&n))return 0;
 int fd=*(const int *)ctx;const unsigned char *p=(const unsigned char *)data;
 while(n){ssize_t z=write(fd,p,n);if(z<0&&errno==EINTR)continue;if(z<=0)return 0;p+=z;n-=(size_t)z;}
 return fsync(fd)==0;
}
#include <sys/stat.h>
/* Read a bounded regular WAL, truncate a torn tail durably, and recover.
 * fd is exclusively locked by caller; backend append must target this fd.
 * Checks CRC/record sequence before truncation, using no filesystem paths. */
static inline int mulib_pkgtx_recover_fd(int fd,const mulib_pkgtx_backend *b,
 size_t max_bytes,uint64_t *ops,size_t cap){
 struct stat st;if(fd<0||!b||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||
  (uintmax_t)st.st_size>max_bytes||(uintmax_t)st.st_size>SIZE_MAX)return 0;
 size_t n=(size_t)st.st_size,complete=n-n%40;
 unsigned char *p=(unsigned char *)malloc(n?n:1);if(!p)return 0;
 size_t at=0;while(at<n){size_t want=n-at;if(want>65536)want=65536;
  ssize_t z=pread(fd,p+at,want,(off_t)at);if(z<0&&errno==EINTR)continue;if(z<=0){free(p);return 0;}at+=(size_t)z;}
 for(at=0;at<complete;at+=40){mulib_pkgtx_record r;if(!mulib_pkgtx_decode(p+at,&r)||r.seq!=at/40){free(p);return 0;}}
 if(complete!=n&&(ftruncate(fd,(off_t)complete)||fsync(fd))){free(p);return 0;}
 size_t valid;int rc=mulib_pkgtx_recover(b,p,complete,ops,cap,&valid);free(p);return rc;
}

#endif
#ifdef __cplusplus
}
#endif
#endif
