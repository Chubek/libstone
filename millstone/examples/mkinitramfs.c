/* Wrap one static PID 1 executable in a reproducible Linux initramfs.
 * Usage: mkinitramfs ./init > initrd.cpio */
#define MULIB_IMPL_CPIO
#include "mulib-initramfs.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s STATIC-INIT > initrd.cpio\n", argv[0]);
    return 2;
  }
  FILE *fp = fopen(argv[1], "rb");
  if (!fp) {
    perror(argv[1]);
    return 1;
  }
  int status = 1;
  void *payload = NULL, *archive = NULL;
  long length;
  size_t bytes;
  if (fseek(fp, 0, SEEK_END) || (length = ftell(fp)) <= 0 ||
      (uintmax_t)length > UINT32_MAX || fseek(fp, 0, SEEK_SET))
    goto done;
  payload = malloc((size_t)length);
  if (!payload || fread(payload, 1, (size_t)length, fp) != (size_t)length)
    goto done;
  mulib_cpio_entry_t files[] = {
      {.name = "dev", .mode = 0040755},
      {.name = "dev/console",
       .mode = 0020600,
       .rdev_major = 5,
       .rdev_minor = 1},
      {.name = "dev/null", .mode = 0020666, .rdev_major = 1, .rdev_minor = 3},
      {.name = "proc", .mode = 0040555},
      {.name = "sys", .mode = 0040555},
      {.name = "run", .mode = 0040755},
      {.name = "tmp", .mode = 0041777},
      {.name = "init",
       .mode = 0100755,
       .data = payload,
       .size = (size_t)length}};
  size_t count = sizeof files / sizeof files[0];
  if (mulib_initramfs_build(files, count, 0, NULL, 0, &bytes))
    goto done;
  archive = malloc(bytes);
  if (!archive ||
      mulib_initramfs_build(files, count, 0, archive, bytes, &bytes))
    goto done;
  if (fwrite(archive, 1, bytes, stdout) == bytes && !fflush(stdout))
    status = 0;
done:
  free(payload);
  free(archive);
  fclose(fp);
  if (status)
    fputs("failed to build or write initramfs\n", stderr);
  return status;
}
