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
#ifdef __cplusplus
}
#endif
#endif
