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
