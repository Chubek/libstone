/* Check distinct trusted signer IDs against threshold and version freshness.
 * See manual/mulib-repotrust.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPOTRUST_H
#define MULIB_REPOTRUST_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_repotrust(const uint64_t *trusted,size_t n,const uint64_t *verified,size_t m,size_t threshold,uint64_t version,uint64_t minimum) {
if(!trusted||!verified||!threshold||threshold>n||version<minimum)return 0;size_t count=0;for(size_t i=0;i<m;i++){int dup=0;for(size_t j=0;j<i;j++)dup|=verified[j]==verified[i];if(dup)continue;for(size_t j=0;j<n;j++)if(verified[i]&&verified[i]==trusted[j]){count++;break;}}return count>=threshold;
}

#include "mulib-sha.h"
/* Explicitly pinned Ed25519 keys, distinct key IDs, role/domain separated
 * signed payload and persistent monotonic version. Not a TUF wire parser. */
typedef struct {uint64_t id;unsigned char key[32];} mulib_repotrust_key;
typedef struct {uint64_t id;unsigned char signature[64];} mulib_repotrust_signature;
typedef struct {
 uint32_t role;uint64_t version,expires,length;unsigned char digest[32];
} mulib_repotrust_manifest;
typedef int (*mulib_repotrust_verify_fn)(void *,const unsigned char [32],const unsigned char *,size_t,const unsigned char [64]);
typedef int (*mulib_repotrust_save_fn)(void *,uint32_t,uint64_t,const unsigned char [32]);
/* Fixed canonical wire format, all integers little-endian. */
static inline void mulib_repotrust_message(const mulib_repotrust_manifest *m,unsigned char out[76]){
 memcpy(out,"MULIB-REPO-V1\0\0\0",16);
 mulib_distro_putle(out+16,m->role,4);mulib_distro_putle(out+20,m->version,8);
 mulib_distro_putle(out+28,m->expires,8);mulib_distro_putle(out+36,m->length,8);memcpy(out+44,m->digest,32);
}
/* Verify signatures and payload before invoking durable save. Same version
 * is accepted only with the same digest, preventing equivocation locally.
 * Caller must serialize readers/writers of the version store. */
static inline int mulib_repotrust_accept(const mulib_repotrust_manifest *m,
 uint32_t role,uint64_t now,uint64_t minimum,const unsigned char previous[32],
 const mulib_repotrust_key *keys,size_t nk,size_t threshold,
 const mulib_repotrust_signature *sigs,size_t ns,const void *payload,size_t len,
 mulib_repotrust_verify_fn verify,void *vctx,mulib_repotrust_save_fn save,void *sctx){
 if(!m||!role||m->role!=role||!m->version||m->version<minimum||m->expires<=now||
    m->length!=len||(!payload&&len)||!keys||!sigs||!threshold||threshold>nk||!verify||!save||
    (minimum&&m->version==minimum&&(!previous||!mulib_distro_digest_eq(previous,m->digest))))return 0;
 unsigned char digest[32],msg[76];
 if(!mulib_sha256(payload,len,digest)||!mulib_distro_digest_eq(digest,m->digest))return 0;
 for(size_t i=0;i<nk;i++){
  if(!keys[i].id)return 0;
  for(size_t j=0;j<i;j++)if(keys[i].id==keys[j].id||mulib_distro_digest_eq(keys[i].key,keys[j].key))return 0;
 }
 mulib_repotrust_message(m,msg);size_t valid=0;
 for(size_t i=0;i<nk;i++)for(size_t j=0;j<ns;j++)if(keys[i].id==sigs[j].id&&
  verify(vctx,keys[i].key,msg,sizeof msg,sigs[j].signature)==1){valid++;break;}
 if(valid<threshold)return 0;
 return save(sctx,role,m->version,m->digest)==1;
}
#if defined(MULIB_REPOTRUST_OPENSSL)
#include <openssl/evp.h>
/* Optional real Ed25519 verification via OpenSSL; link -lcrypto. */
static inline int mulib_repotrust_ed25519(void *ctx,const unsigned char key[32],
 const unsigned char *msg,size_t n,const unsigned char sig[64]){
 (void)ctx;EVP_PKEY *p=EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519,NULL,key,32);
 EVP_MD_CTX *m=EVP_MD_CTX_new();int rc=0;
 if(p&&m&&EVP_DigestVerifyInit(m,NULL,NULL,NULL,p)==1)rc=EVP_DigestVerify(m,sig,64,msg,n)==1;
 EVP_MD_CTX_free(m);EVP_PKEY_free(p);return rc;
}
#endif
/* Fixed version record for trusted local state, not itself signed. CRC
 * detects corruption, not malicious local modification. */
typedef struct {uint32_t role;uint64_t version;unsigned char digest[32];} mulib_repotrust_state;
static inline void mulib_repotrust_state_encode(const mulib_repotrust_state *s,unsigned char out[56]){
 memcpy(out,"MRT1",4);mulib_distro_putle(out+4,s->role,4);mulib_distro_putle(out+8,s->version,8);
 memcpy(out+16,s->digest,32);memset(out+48,0,4);mulib_distro_putle(out+52,mulib_distro_crc32(out,52),4);
}
static inline int mulib_repotrust_state_decode(const unsigned char in[56],mulib_repotrust_state *s){
 if(!in||!s||memcmp(in,"MRT1",4)||mulib_distro_le(in+48,4)||mulib_distro_le(in+52,4)!=mulib_distro_crc32(in,52))return 0;
 mulib_repotrust_state v;v.role=(uint32_t)mulib_distro_le(in+4,4);v.version=mulib_distro_le(in+8,8);
 memcpy(v.digest,in+16,32);if(!v.role||!v.version)return 0;*s=v;return 1;
}
#if defined(MULIB_REPOTRUST_POSIX)
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
/* Trusted, exclusively locked directory fd. All state names are role-derived.
 * Load status: 1 present, 0 absent, -1 corrupt/error. */
static inline int mulib_repotrust_state_load(int dirfd,uint32_t role,mulib_repotrust_state *out){
 if(dirfd<0||!role||!out)return -1;
 char name[32];snprintf(name,sizeof name,"role-%08x",(unsigned)role);
 int fd=openat(dirfd,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return errno==ENOENT?0:-1;
 struct stat st;unsigned char p[56];size_t at=0;int ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size==56;
 while(ok&&at<56){ssize_t z=read(fd,p+at,56-at);if(z<0&&errno==EINTR)continue;if(z<=0)ok=0;else at+=(size_t)z;}
 if(close(fd))ok=0;
 mulib_repotrust_state v;if(!ok||!mulib_repotrust_state_decode(p,&v)||v.role!=role)return -1;
 *out=v;return 1;
}
/* Compatible with accept's save callback. Atomically replace one role state
 * after checking its monotonicity. Directory must be exclusively locked
 * across load/verify/save; stale temporary files are not overwritten. */
static inline int mulib_repotrust_state_save(void *ctx,uint32_t role,uint64_t version,const unsigned char digest[32]){
 if(!ctx||!role||!version||!digest)return 0;
 int dirfd=*(const int *)ctx;mulib_repotrust_state prev,next;
 int rc=mulib_repotrust_state_load(dirfd,role,&prev);
 if(rc<0||(rc==1&&(version<prev.version||(version==prev.version&&!mulib_distro_digest_eq(digest,prev.digest)))))return 0;
 char name[32],tmp[64];snprintf(name,sizeof name,"role-%08x",(unsigned)role);
 snprintf(tmp,sizeof tmp,".role-%08x-%ld",(unsigned)role,(long)getpid());
 int fd=openat(dirfd,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return 0;
 next.role=role;next.version=version;memcpy(next.digest,digest,32);
 unsigned char p[56];mulib_repotrust_state_encode(&next,p);size_t at=0;int ok=1;
 while(at<56){ssize_t n=write(fd,p+at,56-at);if(n<0&&errno==EINTR)continue;if(n<=0){ok=0;break;}at+=(size_t)n;}
 if(ok&&fsync(fd))ok=0;
 if(close(fd))ok=0;
 if(ok&&renameat(dirfd,tmp,dirfd,name)==0)return fsync(dirfd)==0;
 unlinkat(dirfd,tmp,0);return 0;
}
#endif

#ifdef __cplusplus
}
#endif
#endif
