/** @file mulib-npz.h
 * @brief NumPy NPZ archives of NPY arrays; checked ZIP-backed indexing.
 * Define MULIB_IMPL_NPZ, NPY, ARRAYCONTAINER, ZIP and their dependencies.
 */
#ifndef MULIB_NPZ_H
#define MULIB_NPZ_H
#include "mulib-npy.h"
#include "mulib-zip.h"
#ifdef __cplusplus
extern "C" {
#endif
/** Open bounded archive; entries must all be .npy files (not directories).
 * Underlying ZIP index/ownership/CRC contracts apply. Returns ZIP result. */
int mulib_npz_open (mulib_zip_reader_t *reader, const void *data, size_t size,
                    size_t max_arrays, size_t max_decoded);
/** Extract+validate one entry into an initially zeroed buffer. Array borrows
 * decoded bytes until buffer free. Failure leaves both output objects intact. */
int mulib_npz_extract (const mulib_zip_reader_t *reader, size_t index,
                       size_t limit, size_t header_limit,
                       mulib_buffer_t *storage, mulib_npy_t *array);
/** Add 'name.npy' with stored or deflate compression. */
int mulib_npz_add (mulib_zip_writer_t *writer, const char *name,
                   const mulib_npy_t *array, unsigned method);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NPZ) && !defined(MULIB_NPZ_IMPLEMENTED)
#define MULIB_NPZ_IMPLEMENTED
int
mulib_npz_open (mulib_zip_reader_t *r, const void *data, size_t n,
                size_t max_arrays, size_t max_decoded)
{
  mulib_zip_reader_t tmp;
  int rc;
  if (!r || r->data || r->entries || r->count || r->size)
    return MULIB_ZIP_EINVAL;
  memset (&tmp, 0, sizeof tmp);
  rc = mulib_zip_open_limited (&tmp, data, n, max_arrays, max_decoded);
  if (rc) return rc;
  for (size_t i = 0; i < tmp.count; ++i)
    if (tmp.entries[i].name_length < 5
        || memcmp (tmp.entries[i].name + tmp.entries[i].name_length - 4, ".npy", 4))
      {
        mulib_zip_close (&tmp);
        return MULIB_ZIP_EFORMAT;
      }
  *r = tmp;
  return 0;
}
int
mulib_npz_extract (const mulib_zip_reader_t *r, size_t i,
                   size_t limit, size_t header_limit,
                   mulib_buffer_t *storage, mulib_npy_t *array)
{
  mulib_buffer_t tmp;
  mulib_npy_t a;
  int rc;
  if (!storage || storage->data || storage->capacity || storage->length || !array)
    return MULIB_ZIP_EINVAL;
  mulib_buffer_init (&tmp);
  rc = mulib_zip_extract (r, i, limit, &tmp);
  if (rc) return rc;
  if (!mulib_npy_open (tmp.data, tmp.length, header_limit, &a))
    {
      mulib_buffer_free (&tmp);
      return MULIB_ZIP_EFORMAT;
    }
  *storage = tmp;
  *array = a;
  return 0;
}
int
mulib_npz_add (mulib_zip_writer_t *w, const char *name,
               const mulib_npy_t *a, unsigned method)
{
  size_t len;
  char *path;
  mulib_buffer_t b;
  int rc;
  if (!w || !name || !(len = strlen (name)) || len > 65531
      || name[len - 1] == '/' || !mulib_zip_safe_path (name)) return MULIB_ZIP_EINVAL;
  path = (char *)malloc (len + 5);
  if (!path) return MULIB_ZIP_ENOMEM;
  memcpy (path, name, len); memcpy (path + len, ".npy", 5);
  mulib_buffer_init (&b);
  rc = mulib_npy_write (a, &b) ? mulib_zip_add (w, path, b.data, b.length, method)
                              : MULIB_ZIP_EFORMAT;
  free (path);
  mulib_buffer_free (&b);
  return rc;
}
#endif
