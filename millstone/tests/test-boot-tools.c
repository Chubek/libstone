#define MULIB_IMPL_CPIO
#define MULIB_IMPL_UEFI
#define MULIB_IMPL_UEFIUTILS
#define MULIB_IMPL_SEMVER
#include "mulib-bootvm.h"
#include "mulib-e820-fit.h"
#include "mulib-efistub.h"
#include "mulib-initramfs.h"
#include "mulib-pkgplan.h"
#include "mulib-restart.h"
#include <assert.h>

static void archives(void) {
  mulib_cpio_entry_t f[] = {
      {.name = "dev", .mode = 0040755},
      {.name = "dev/console",
       .mode = 0020600,
       .rdev_major = 5,
       .rdev_minor = 1},
      {.name = "init", .mode = 0100755, .data = "hello", .size = 5},
      {.name = "link", .mode = 0120777, .data = "init", .size = 4}};
  size_t n, at = 0;
  unsigned char buf[1024] = {0};
  assert(!mulib_initramfs_build(f, 4, 42, NULL, 0, &n) && n <= sizeof buf);
  assert(mulib_initramfs_build(f, 4, 42, buf, n - 1, &n) == MULIB_CPIO_BOUNDS &&
         !buf[0]);
  assert(!mulib_initramfs_build(f, 4, 42, buf, n, &n));
  mulib_cpio_entry_t e;
  for (size_t i = 0; i < 4; i++) {
    assert(!mulib_cpio_next(buf, n, &at, &e));
    assert(!strcmp(e.name, f[i].name) && e.ino == i + 1 && e.mtime == 42 &&
           e.rdev_major == f[i].rdev_major);
  }
  assert(mulib_cpio_next(buf, n, &at, &e) == MULIB_CPIO_TRAILER && at == n);
  f[3].name = "dev/../bad";
  assert(mulib_initramfs_build(f, 4, 0, NULL, 0, &n) < 0);
  f[3].name = "init";
  assert(mulib_initramfs_build(f, 4, 0, NULL, 0, &n) < 0);
  f[3].name = "init/bin";
  assert(mulib_initramfs_build(f, 4, 0, NULL, 0, &n) < 0);
  assert(mulib_initramfs_build(f, 2, 0, NULL, 0, &n) < 0);
}
static void packages(void) {
  mulib_pkgplan_item_t items[] = {{"app", {1, 0, 0}},
                                  {"lib", {2, 1, 1}},
                                  {"base", {1, 1, 0}},
                                  {"other", {1, 0, 0}}};
  mulib_pkgplan_rule_t rules[] = {{0, "lib", {2, 0, 0}, {3, 0, 0}, 0},
                                  {1, "base", {0}, {0}, 0},
                                  {0, "other", {0}, {0}, 1},
                                  {2, "app", {0}, {0}, 0}};
  size_t roots[] = {0, 3}, order[4], n;
  size_t state[4];
#define PLAN(r, c)                                                             \
  mulib_pkgplan_order(items, 4, rules, r, roots, c, state, order, &n)
  assert(!PLAN(3, 1) && n == 3 && order[0] == 2 && order[1] == 1 &&
         order[2] == 0);
  assert(PLAN(3, 2) == MULIB_PKGPLAN_CONFLICT);
  assert(PLAN(4, 1) == MULIB_PKGPLAN_CYCLE);
  items[1].version.major = 3;
  assert(PLAN(3, 1) == MULIB_PKGPLAN_MISSING);
#undef PLAN
}
static mulib_uefiutils_loaded_image_t image;
static int unloaded, started, fail;
static mulib_uefi_status_t MULIB_UEFI_API load(uint8_t policy, void *parent,
                                               mulib_uefi_device_path_t *path,
                                               void *src, size_t bytes,
                                               void **out) {
  assert(!policy && parent && path && !src && !bytes);
  *out = &image;
  return 0;
}
static mulib_uefi_status_t MULIB_UEFI_API handle(void *h,
                                                 mulib_uefi_guid_t *guid,
                                                 void **out) {
  assert(h == &image && guid->a == 0x5b1b31a1);
  *out = h;
  return fail ? MULIB_UEFI_NOT_FOUND : 0;
}
static mulib_uefi_status_t MULIB_UEFI_API unload(void *h) {
  assert(h == &image);
  unloaded++;
  return 0;
}
static mulib_uefi_status_t MULIB_UEFI_API start(void *h, size_t *len,
                                                uint16_t **data) {
  assert(h == &image && len && !data && image.load_options_size == 4 &&
         *(uint16_t *)image.load_options == 'x');
  started++;
  return 0;
}
static void firmware(void) {
  mulib_uefi_native_t api = {.image = &image,
                             .load_image = load,
                             .handle_protocol = handle,
                             .unload_image = unload,
                             .start_image = start};
  mulib_uefi_t fw;
  uint16_t path[] = {'\\', 'x'}, opts[] = {'x', 0};
  mulib_uefi_device_path_t buf[8];
  size_t n;
  assert(!mulib_uefi_bind(&fw, &api));
  assert(!mulib_uefiutils_file_path(path, 2, buf, sizeof buf, &n));
  assert(mulib_efistub_start(&fw, buf, n - 1, opts, 2) ==
         MULIB_UEFI_INVALID_PARAMETER);
  assert(!mulib_efistub_start(&fw, buf, n, opts, 2) && started == 1);
  fail = 1;
  assert(mulib_efistub_start(&fw, buf, n, opts, 2) == MULIB_UEFI_NOT_FOUND &&
         unloaded == 1 && started == 1);
  mulib_bios_memory_t ram[] = {
      {0, 65536, 1, 1}, {8100, 900, 2, 1}, {12288, 1, 2, 1}};
  uint64_t base;
  assert(!mulib_e820_fit(ram, 3, 1, 65536, 4096, 4096, &base) && base == 16384);
  assert(mulib_e820_fit(ram, 3, 1, 16000, 4096, 4096, &base) == 1);
  assert(mulib_e820_fit(ram, 3, 1, 16000, 4096, 3, &base) < 0);
}
int main(void) {
  archives();
  packages();
  firmware();
  mulib_bootvm_t cfg = {MULIB_BOOTVM_DIRECT,
                        "qemu-system-x86_64",
                        "kernel",
                        "my initrd",
                        NULL,
                        "image",
                        "OVMF.fd"};
  const char *v[20];
  assert(mulib_bootvm_argv(&cfg, v, 2) == -2);
  int n = mulib_bootvm_argv(&cfg, v, 20);
  assert(n > 0 && !v[n] && !strcmp(v[n - 3], "my initrd"));
  cfg.mode = MULIB_BOOTVM_UEFI;
  assert(mulib_bootvm_argv(&cfg, v, 20) > 0 && !strcmp(v[9], "OVMF.fd"));
  cfg.mode = MULIB_BOOTVM_BIOS;
  cfg.disk = "file=x,format=raw";
  assert(mulib_bootvm_argv(&cfg, v, 20) < 0);
  cfg.mode = MULIB_BOOTVM_ARCHVIRT;
  cfg.program = "archvirt";
  cfg.disk = "scratch.img";
  assert(mulib_bootvm_argv(&cfg, v, 20) == 10 && !strcmp(v[9], "--headless"));
  mulib_restart_policy_t p = {100, 5, 8, 2};
  mulib_restart_state_t s = {0};
  uint64_t t;
  assert(!mulib_restart_next(&p, &s, 0, &t) && t == 5);
  assert(!mulib_restart_next(&p, &s, 5, &t) && t == 13);
  assert(mulib_restart_next(&p, &s, 20, &t) == 1 && t == 100);
  assert(!mulib_restart_next(&p, &s, 100, &t) && t == 105);
  assert(mulib_restart_next(&p, &s, 99, &t) < 0);
  return 0;
}
