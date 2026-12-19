/** @file mulib-efistub.h
 * @brief Launch an EFI application with checked UTF-16 kernel options.
 * See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_EFISTUB_H
#define MULIB_EFISTUB_H
#include "mulib-uefiutils.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Full device path on the ESP. units includes final NUL. For applications
 * only (StartImage unloads returning applications). Firmware owns exit data
 * when requested, so this interface declines it. */
static inline mulib_uefi_status_t
mulib_efistub_start(mulib_uefi_t *fw, mulib_uefi_device_path_t *path,
                    size_t bytes, uint16_t *options, size_t units) {
  static const mulib_uefi_guid_t loaded = {
      0x5b1b31a1,
      0x9562,
      0x11d2,
      {0x8e, 0x3f, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
  if (!fw || !fw->native || !options || !units || units > UINT32_MAX / 2 ||
      options[units - 1] || mulib_uefiutils_path_check(path, bytes))
    return MULIB_UEFI_INVALID_PARAMETER;
  for (size_t i = 0; i + 1 < units; i++)
    if (!options[i])
      return MULIB_UEFI_INVALID_PARAMETER;
  if (!fw->native->unload_image || !fw->native->start_image ||
      !fw->native->handle_protocol)
    return MULIB_UEFI_UNSUPPORTED;
  void *image = NULL, *raw = NULL;
  mulib_uefi_status_t s = mulib_uefi_load(fw, 0, path, NULL, 0, &image);
  if (mulib_uefi_is_error(s)) {
    if (image && s == MULIB_UEFI_SECURITY_VIOLATION)
      mulib_uefi_unload(fw, image);
    return s;
  }
  if (!image)
    return MULIB_UEFI_LOAD_ERROR;
  s = mulib_uefi_handle(fw, image, &loaded, &raw);
  if (mulib_uefi_is_error(s) || !raw) {
    mulib_uefi_unload(fw, image);
    return mulib_uefi_is_error(s) ? s : MULIB_UEFI_LOAD_ERROR;
  }
  mulib_uefiutils_loaded_image_t *li = (mulib_uefiutils_loaded_image_t *)raw;
  li->load_options = options;
  li->load_options_size = (uint32_t)(2 * units);
  size_t unused = 0;
  return mulib_uefi_start(fw, image, &unused, NULL);
}
#ifdef __cplusplus
}
#endif
#endif
