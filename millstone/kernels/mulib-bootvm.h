/** @file mulib-bootvm.h
 * @brief Build shell-free x86 boot test arguments for QEMU and ArchVirt.
 * See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_BOOTVM_H
#define MULIB_BOOTVM_H
#include <stddef.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MULIB_BOOTVM_DIRECT,
  MULIB_BOOTVM_BIOS,
  MULIB_BOOTVM_UEFI,
  MULIB_BOOTVM_ARCHVIRT
} mulib_bootvm_mode_t;
typedef struct {
  mulib_bootvm_mode_t mode;
  const char *program, *kernel, *initrd, *cmdline, *disk, *firmware;
} mulib_bootvm_t;
/* Borrowed strings. disk is a trusted local image (QEMU auto-detects format),
 * firmware is a standalone OVMF ROM. ArchVirt may write its disk; use a scratch
 * copy. QEMU uses snapshot mode. Return argc, -1 invalid, -2 insufficient slots
 * including the sentinel. */
static inline int mulib_bootvm_argv(const mulib_bootvm_t *cfg, const char **out,
                                    size_t cap) {
  if (!cfg || !out || !cfg->program || !*cfg->program)
    return -1;
  const char *v[20];
  size_t n = 0;
  v[n++] = cfg->program;
  if (cfg->mode == MULIB_BOOTVM_ARCHVIRT) {
    if (!cfg->disk || !*cfg->disk)
      return -1;
    v[n++] = "--machine";
    v[n++] = "x86_64";
    v[n++] = "--backend";
    v[n++] = "kvm";
    v[n++] = "--boot-mode";
    v[n++] = "bios";
    v[n++] = "--disk";
    v[n++] = cfg->disk;
    v[n++] = "--headless";
  } else {
    v[n++] = "-display";
    v[n++] = "none";
    v[n++] = "-serial";
    v[n++] = "stdio";
    v[n++] = "-no-reboot";
    v[n++] = "-nic";
    v[n++] = "none";
    if (cfg->mode == MULIB_BOOTVM_DIRECT) {
      if (!cfg->kernel || !*cfg->kernel || !cfg->initrd || !*cfg->initrd)
        return -1;
      v[n++] = "-kernel";
      v[n++] = cfg->kernel;
      v[n++] = "-initrd";
      v[n++] = cfg->initrd;
      v[n++] = "-append";
      v[n++] = cfg->cmdline ? cfg->cmdline : "console=ttyS0 rdinit=/init";
    } else {
      if (cfg->mode == MULIB_BOOTVM_UEFI) {
        if (!cfg->firmware || !*cfg->firmware)
          return -1;
        v[n++] = "-bios";
        v[n++] = cfg->firmware;
      } else if (cfg->mode != MULIB_BOOTVM_BIOS)
        return -1;
      if (!cfg->disk || !*cfg->disk || *cfg->disk == '-' ||
          strpbrk(cfg->disk, ",:="))
        return -1;
      v[n++] = "-snapshot";
      v[n++] = "-drive";
      v[n++] = cfg->disk;
    }
  }
  if (n >= cap)
    return -2;
  memcpy(out, v, n * sizeof(*v));
  out[n] = NULL;
  return (int)n;
}
#ifdef __cplusplus
}
#endif
#endif

/* Additive distribution SDK extensions. */
#ifndef MULIB_BOOTVM_DISTRO_EXT
#define MULIB_BOOTVM_DISTRO_EXT
#ifdef __cplusplus
extern "C" {
#endif
#include <stdint.h>
/* Incremental serial milestone recognition across chunk boundaries. Caller
 * supplies a prefix scratch array of strlen(marker) entries. */
typedef struct {const char *marker;size_t n,matched;size_t *prefix;uint64_t deadline;int seen;} mulib_bootvm_watch;
static inline int mulib_bootvm_watch_init(mulib_bootvm_watch *w,const char *marker,size_t *prefix,size_t cap,uint64_t deadline){
 if(!w||!marker||!*marker||!prefix||strlen(marker)>cap)return 0;
 w->marker=marker;w->n=strlen(marker);w->matched=0;w->prefix=prefix;w->deadline=deadline;w->seen=0;
 prefix[0]=0;for(size_t i=1,j=0;i<w->n;i++){while(j&&marker[i]!=marker[j])j=prefix[j-1];if(marker[i]==marker[j])j++;prefix[i]=j;}
 return 1;
}
static inline int mulib_bootvm_watch_feed(mulib_bootvm_watch *w,const void *bytes,size_t n,uint64_t now){
 if(!w||!w->n||(!bytes&&n))return -1;
 if(w->seen)return 1;
 if(w->deadline&&now>=w->deadline)return -2;
 const unsigned char *p=(const unsigned char *)bytes;
 for(size_t i=0;i<n;i++){while(w->matched&&p[i]!=(unsigned char)w->marker[w->matched])w->matched=w->prefix[w->matched-1];
  if(p[i]==(unsigned char)w->marker[w->matched])w->matched++;
  if(w->matched==w->n){w->seen=1;return 1;}
 }
 return 0;
}

/* POSIX integration is optional to preserve freestanding use. Define
 * _POSIX_C_SOURCE=200809L before headers, MULIB_BOOTVM_POSIX and
 * MULIB_IMPL_PROCESS. No shell is invoked by this runner. */
#if defined(MULIB_BOOTVM_POSIX)
#include "mulib-process.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
typedef int (*mulib_bootvm_capture)(void *,const void *,size_t);
typedef struct {mulib_process_status_t process;size_t captured;int milestone,timed_out;} mulib_bootvm_result;
static inline int mulib_bootvm_now_(uint64_t *ms){
 struct timespec ts;if(clock_gettime(CLOCK_MONOTONIC,&ts)||ts.tv_sec<0||(uint64_t)ts.tv_sec>UINT64_MAX/1000)return 0;
 *ms=(uint64_t)ts.tv_sec*1000+(uint64_t)ts.tv_nsec/1000000;return 1;
}
/* Returns 1 when milestone reached, 0 when child exits without milestone,
 * -1 I/O/configuration error, -2 timeout, -3 capture bound exceeded.
 * On every return the child is reaped. Captured bytes may include stderr.
 * Caller-supplied sink returns 1; success deliberately terminates the child. */
static inline int mulib_bootvm_run_argv(const char *const *argv,size_t argc,
 const char *marker,uint64_t timeout_ms,size_t max_capture,mulib_bootvm_capture sink,void *ctx,mulib_bootvm_result *out){
 if(!argv||!argc||!argv[0]||!marker||!out||!timeout_ms||!max_capture||strlen(marker)>4096)return -1;
 uint64_t now;if(!mulib_bootvm_now_(&now)||timeout_ms>UINT64_MAX-now)return -1;
 uint64_t deadline=now+timeout_ms;size_t prefix[4096];mulib_bootvm_watch w;
 if(!mulib_bootvm_watch_init(&w,marker,prefix,4096,deadline))return -1;
 int fd[2];if(mulib_process_pipe(fd))return -1;
 int flags=fcntl(fd[0],F_GETFL);
 if(flags<0||fcntl(fd[0],F_SETFL,flags|O_NONBLOCK)<0){mulib_process_close(fd[0]);mulib_process_close(fd[1]);return -1;}
 int input=open("/dev/null",O_RDONLY);if(input<0){mulib_process_close(fd[0]);mulib_process_close(fd[1]);return -1;}
 if(input<3){int dupfd=fcntl(input,F_DUPFD,3);close(input);input=dupfd;if(input<0){mulib_process_close(fd[0]);mulib_process_close(fd[1]);return -1;}}
 mulib_process_t child;mulib_process_init(&child);mulib_process_io_t io={input,fd[1],fd[1]};
 int rc=mulib_process_spawn(&child,argv[0],argv,argc,&io);mulib_process_close(fd[1]);close(input);
 if(rc){mulib_process_close(fd[0]);return -1;}
 mulib_bootvm_result r;memset(&r,0,sizeof r);int result=-1,exited=0;
 for(;;){
  if(!mulib_bootvm_now_(&now))break;
  if(now>=deadline){r.timed_out=1;result=-2;break;}
  struct pollfd poller={fd[0],POLLIN|POLLHUP,0};
  uint64_t left=deadline-now;int wait=left<50?(int)left:50;
  int p=poll(&poller,1,wait);if(p<0){if(errno==EINTR)continue;break;}
  if(p>0){
   if(poller.revents&(POLLERR|POLLNVAL))break;
   unsigned char buf[4096];ssize_t z=read(fd[0],buf,sizeof buf);
   if(z>0){
    if((size_t)z>max_capture-r.captured){result=-3;break;}
    if(sink&&sink(ctx,buf,(size_t)z)!=1)break;
    r.captured+=(size_t)z;
    int seen=mulib_bootvm_watch_feed(&w,buf,(size_t)z,now);
    if(seen==1){r.milestone=1;result=1;break;}
    if(seen<0){result=seen;break;}
    continue;
   }
   if(z==0){
    if(exited){result=0;break;}
    /* Pipe closed before exit. Poll child without spinning. */
    struct timespec nap={0,10000000};nanosleep(&nap,NULL);
   }else if(errno!=EINTR&&errno!=EAGAIN&&errno!=EWOULDBLOCK)break;
  }
  if(!exited){int status=mulib_process_wait(&child,&r.process,1);
   if(status==0)exited=1;else if(status!=MULIB_PROCESS_RUNNING)break;}
  if(exited&&!p){result=0;break;}
 }
 mulib_process_close(fd[0]);
 if(!exited&&mulib_process_terminate(&child,&r.process))result=-1;
 *out=r;return result;
}
static inline int mulib_bootvm_run(const mulib_bootvm_t *cfg,const char *marker,uint64_t timeout_ms,
 size_t max_capture,mulib_bootvm_capture sink,void *ctx,mulib_bootvm_result *out){
 const char *argv[24];int n=mulib_bootvm_argv(cfg,argv,24);
 if(n<0)return -1;
 /* Use explicit raw disk format to avoid unsafe auto detection. This live
  * wrapper supports direct Linux boot and raw BIOS/UEFI scratch disks. */
 char drive[4096];
 if(cfg->mode==MULIB_BOOTVM_BIOS||cfg->mode==MULIB_BOOTVM_UEFI){
  size_t len=strlen(cfg->disk);if(len>=sizeof drive-17)return -1;
  memcpy(drive,"file=",5);memcpy(drive+5,cfg->disk,len);memcpy(drive+5+len,",format=raw",12);
  for(int i=1;i+1<n;i++)if(!strcmp(argv[i],"-drive"))argv[i+1]=drive;
 }else if(cfg->mode==MULIB_BOOTVM_ARCHVIRT)return -1;
 return mulib_bootvm_run_argv(argv,(size_t)n,marker,timeout_ms,max_capture,sink,ctx,out);
}
#endif
#ifdef __cplusplus
}
#endif
#endif
