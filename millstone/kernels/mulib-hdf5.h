/** @file mulib-hdf5.h
 * @brief HDF5 superblock inspection and opt-in native numeric dataset adapter.
 * Define MULIB_IMPL_HDF5 once. Define MULIB_HDF5_NATIVE in *all* translation
 * units using the adapter; include HDF5 C headers and link libhdf5. Without
 * the native option only bounded superblock reflection is provided.
 */
#ifndef MULIB_HDF5_H
#define MULIB_HDF5_H
#include "mulib-arraycontainer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef MULIB_HDF5_NATIVE
#include <hdf5.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_hdf5_superblock
{
  size_t offset, size;
  unsigned version, offset_width, length_width, flags;
  uint64_t base_address, eof_address, root_address;
} mulib_hdf5_superblock_t;
/** Inspect versions 0/1/2/3 with address and length widths 2/4/8.
 * Locate signature at 0 or a power of two >=512 within max_scan. V2/3
 * metadata checksum checked; addresses are reflected as encoded, not
 * dereferenced. No object-graph validation. */
int mulib_hdf5_superblock (const void *bytes, size_t length, size_t max_scan,
                           mulib_hdf5_superblock_t *out);
#ifdef MULIB_HDF5_NATIVE
typedef struct mulib_hdf5_native_file
{
  hid_t handle; /* initialize to -1; not copyable */
} mulib_hdf5_native_file_t;
typedef struct mulib_hdf5_native_info
{
  mulib_arraycontainer_dtype_t dtype; /* returned data is native endian */
  mulib_arraycontainer_shape_t shape;
  size_t bytes;
} mulib_hdf5_native_info_t;
/** Open local file read only; create never clobbers existing file. These
 * native adapters assume the linked library and local files are trusted.
 * They are not a sandbox and do not alter global plugin/error settings. */
int mulib_hdf5_native_open (const char *path, mulib_hdf5_native_file_t *out);
int mulib_hdf5_native_create (const char *path, mulib_hdf5_native_file_t *out);
int mulib_hdf5_native_close (mulib_hdf5_native_file_t *);
/** Inspect an existing dense dataset. Numeric signed/unsigned integers
 * 8/16/32/64 and IEEE float32/64 only. No external links, virtual layout,
 * external storage, filters, compound or variable-length data. */
int mulib_hdf5_native_dataset (const mulib_hdf5_native_file_t *, const char *path,
                               mulib_hdf5_native_info_t *out);
/** Read whole dataset to caller storage, converting byte order.
 * Exact-size output buffer required; data committed only on success. */
int mulib_hdf5_native_read (const mulib_hdf5_native_file_t *, const char *path,
                            void *data, size_t size);
/** Create new unfiltered little-endian numeric dataset. Input native endian,
 * exact size. Parent group must exist. Will not overwrite existing dataset.
 * Deletes the newly created link on write failure when possible. */
int mulib_hdf5_native_write (const mulib_hdf5_native_file_t *, const char *path,
                             const mulib_arraycontainer_dtype_t *,
                             const mulib_arraycontainer_shape_t *, const void *data, size_t size);
#endif
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_HDF5) && !defined(MULIB_HDF5_IMPLEMENTED)
#define MULIB_HDF5_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include <stdlib.h>
static uint32_t
mulib_hdf5_rot_ (uint32_t x, unsigned b)
{ return (x << b) | (x >> (32 - b)); }
/* HDF5 v2/v3 metadata uses Jenkins lookup3 (hashlittle, initval=0). */
static uint32_t
mulib_hdf5_check_ (const unsigned char *p, size_t n)
{
  uint32_t a, b, c;
  a = b = c = UINT32_C (0xdeadbeef) + (uint32_t)n;
  while (n > 12)
    {
      a += (uint32_t)mulib_ct_load_ (p, 4, 0);
      b += (uint32_t)mulib_ct_load_ (p + 4, 4, 0);
      c += (uint32_t)mulib_ct_load_ (p + 8, 4, 0);
      a -= c; a ^= mulib_hdf5_rot_ (c, 4); c += b;
      b -= a; b ^= mulib_hdf5_rot_ (a, 6); a += c;
      c -= b; c ^= mulib_hdf5_rot_ (b, 8); b += a;
      a -= c; a ^= mulib_hdf5_rot_ (c, 16); c += b;
      b -= a; b ^= mulib_hdf5_rot_ (a, 19); a += c;
      c -= b; c ^= mulib_hdf5_rot_ (b, 4); b += a;
      p += 12; n -= 12;
    }
  if (!n) return c;
  for (size_t i = 0; i < n; ++i)
    {
      uint32_t v = (uint32_t)p[i] << (8 * (i % 4));
      if (i < 4) a += v; else if (i < 8) b += v; else c += v;
    }
  c ^= b; c -= mulib_hdf5_rot_ (b, 14);
  a ^= c; a -= mulib_hdf5_rot_ (c, 11);
  b ^= a; b -= mulib_hdf5_rot_ (a, 25);
  c ^= b; c -= mulib_hdf5_rot_ (b, 16);
  a ^= c; a -= mulib_hdf5_rot_ (c, 4);
  b ^= a; b -= mulib_hdf5_rot_ (a, 14);
  c ^= b; c -= mulib_hdf5_rot_ (b, 24);
  return c;
}
int
mulib_hdf5_superblock (const void *bytes, size_t n, size_t max_scan, mulib_hdf5_superblock_t *out)
{
  const unsigned char magic[8] = {0x89,'H','D','F',13,10,26,10};
  const unsigned char *p = (const unsigned char *)bytes;
  mulib_hdf5_superblock_t s;
  size_t off = 0, intro;
  unsigned w;
  memset (&s, 0, sizeof s);
  if (!p || !out) return 0;
  while (off <= max_scan && off <= n && n - off >= 9)
    {
      if (!memcmp (p + off, magic, 8)) break;
      if (!off) off = 512;
      else if (off > SIZE_MAX / 2) return 0;
      else off *= 2;
    }
  if (off > max_scan || off > n || n - off < 9 || memcmp (p + off, magic, 8)) return 0;
  p += off; n -= off;
  s.offset = off; s.version = p[8];
  if (s.version > 3) return 0;
  if (s.version >= 2)
    {
      if (n < 12) return 0;
      s.offset_width = p[9]; s.length_width = p[10]; s.flags = p[11]; intro = 12;
    }
  else
    {
      intro = s.version == 0 ? 24 : 28;
      if (n < intro || p[9] || p[10] || p[12] || p[11] || p[15]) return 0;
      s.offset_width = p[13]; s.length_width = p[14];
      s.flags = (unsigned)mulib_ct_load_ (p + 20, 4, 0);
    }
  w = s.offset_width;
  if ((w != 2 && w != 4 && w != 8) || (s.length_width != 2 && s.length_width != 4 && s.length_width != 8)) return 0;
  s.size = s.version >= 2 ? intro + 4 * w + 4 : intro + 6 * w + 24;
  if (s.size > n) return 0;
  s.base_address = mulib_ct_load_ (p + intro, w, 0);
  s.eof_address = mulib_ct_load_ (p + intro + 2 * w, w, 0);
  s.root_address = mulib_ct_load_ (p + intro + (s.version >= 2 ? 3 : 5) * w, w, 0);
  if (s.version >= 2 && mulib_hdf5_check_ (p, s.size - 4)
      != (uint32_t)mulib_ct_load_ (p + s.size - 4, 4, 0)) return 0;
  *out = s;
  return 1;
}
#ifdef MULIB_HDF5_NATIVE
static char
mulib_hdf5_host_order_ (void)
{
  uint16_t x = 1;
  return *((const unsigned char *)&x) ? '<' : '>';
}
int
mulib_hdf5_native_open (const char *p, mulib_hdf5_native_file_t *out)
{
  hid_t h;
  if (!p || !out || out->handle != -1) return 0;
  h = H5Fopen (p, H5F_ACC_RDONLY, H5P_DEFAULT);
  if (h < 0) return 0;
  out->handle = h;
  return 1;
}
int
mulib_hdf5_native_create (const char *p, mulib_hdf5_native_file_t *out)
{
  hid_t h;
  if (!p || !out || out->handle != -1) return 0;
  h = H5Fcreate (p, H5F_ACC_EXCL, H5P_DEFAULT, H5P_DEFAULT);
  if (h < 0) return 0;
  out->handle = h;
  return 1;
}
int
mulib_hdf5_native_close (mulib_hdf5_native_file_t *f)
{
  if (!f || f->handle < 0 || H5Fclose (f->handle) < 0) return 0;
  f->handle = -1;
  return 1;
}
static herr_t
mulib_hdf5_link_ (const char *parent_file, const char *parent_group,
                  const char *child_file, const char *child_object,
                  unsigned *flags, hid_t fapl, void *ctx)
{
  (void)parent_file; (void)parent_group; (void)child_file; (void)child_object;
  (void)flags; (void)fapl; (void)ctx;
  return -1;
}
static hid_t
mulib_hdf5_dopen_ (const mulib_hdf5_native_file_t *f, const char *path)
{
  hid_t prop, d = -1;
  if (!f || f->handle < 0 || !path) return -1;
  prop = H5Pcreate (H5P_DATASET_ACCESS);
  if (prop < 0) return -1;
  if (H5Pset_elink_cb (prop, mulib_hdf5_link_, NULL) >= 0)
    d = H5Dopen2 (f->handle, path, prop);
  H5Pclose (prop);
  return d;
}
static int
mulib_hdf5_types_ (const mulib_arraycontainer_dtype_t *d, hid_t *mem, hid_t *file)
{
  if (d->kind == 'i')
    switch (d->width)
      {
      case 1: *mem = H5T_NATIVE_INT8; *file = H5T_STD_I8LE; return 1;
      case 2: *mem = H5T_NATIVE_INT16; *file = H5T_STD_I16LE; return 1;
      case 4: *mem = H5T_NATIVE_INT32; *file = H5T_STD_I32LE; return 1;
      case 8: *mem = H5T_NATIVE_INT64; *file = H5T_STD_I64LE; return 1;
      }
  else if (d->kind == 'u')
    switch (d->width)
      {
      case 1: *mem = H5T_NATIVE_UINT8; *file = H5T_STD_U8LE; return 1;
      case 2: *mem = H5T_NATIVE_UINT16; *file = H5T_STD_U16LE; return 1;
      case 4: *mem = H5T_NATIVE_UINT32; *file = H5T_STD_U32LE; return 1;
      case 8: *mem = H5T_NATIVE_UINT64; *file = H5T_STD_U64LE; return 1;
      }
  else if (d->kind == 'f')
    {
      if (d->width == 4 && sizeof (float) == 4) { *mem = H5T_NATIVE_FLOAT; *file = H5T_IEEE_F32LE; return 1; }
      if (d->width == 8 && sizeof (double) == 8) { *mem = H5T_NATIVE_DOUBLE; *file = H5T_IEEE_F64LE; return 1; }
    }
  return 0;
}
static int
mulib_hdf5_info_ (hid_t d, mulib_hdf5_native_info_t *out, hid_t *mem)
{
  mulib_hdf5_native_info_t r;
  hid_t space = -1, type = -1, prop = -1, disk;
  H5T_class_t cls;
  hsize_t dims[MULIB_ARRAYCONTAINER_MAX_RANK];
  int rank, ok = 0;
  memset (&r, 0, sizeof r);
  if ((space = H5Dget_space (d)) < 0 || (type = H5Dget_type (d)) < 0
      || (prop = H5Dget_create_plist (d)) < 0) goto done;
  if (H5Pget_external_count (prop) != 0 || H5Pget_nfilters (prop) != 0
      || H5Pget_layout (prop) == H5D_VIRTUAL || H5Sget_simple_extent_type (space) == H5S_NULL
      || (rank = H5Sget_simple_extent_ndims (space)) < 0 || rank > MULIB_ARRAYCONTAINER_MAX_RANK
      || H5Sget_simple_extent_dims (space, dims, NULL) < 0) goto done;
  r.shape.rank = (size_t)rank;
  for (int i = 0; i < rank; ++i)
    {
      if (dims[i] > SIZE_MAX) goto done;
      r.shape.dims[i] = (size_t)dims[i];
    }
  cls = H5Tget_class (type); r.dtype.width = H5Tget_size (type);
  if (cls == H5T_INTEGER)
    {
      H5T_sign_t sign = H5Tget_sign (type);
      if (sign != H5T_SGN_NONE && sign != H5T_SGN_2) goto done;
      r.dtype.kind = sign == H5T_SGN_NONE ? 'u' : 'i';
    }
  else if (cls == H5T_FLOAT) r.dtype.kind = 'f';
  else goto done;
  r.dtype.byteorder = r.dtype.width == 1 ? '|' : mulib_hdf5_host_order_ ();
  if (!mulib_hdf5_types_ (&r.dtype, mem, &disk)
      || H5Tget_precision (type) != r.dtype.width * 8 || H5Tget_offset (type) != 0
      || !mulib_arraycontainer_size (&r.shape, r.dtype.width, &r.bytes)) goto done;
  if (cls == H5T_FLOAT)
    {
      hid_t be = r.dtype.width == 4 ? H5T_IEEE_F32BE : H5T_IEEE_F64BE;
      if (H5Tequal (type, disk) <= 0 && H5Tequal (type, be) <= 0) goto done;
    }
  *out = r; ok = 1;
done:
  if (prop >= 0) H5Pclose (prop);
  if (type >= 0) H5Tclose (type);
  if (space >= 0) H5Sclose (space);
  return ok;
}
int
mulib_hdf5_native_dataset (const mulib_hdf5_native_file_t *f, const char *p, mulib_hdf5_native_info_t *out)
{
  hid_t d = mulib_hdf5_dopen_ (f, p), mem;
  int ok;
  if (d < 0) return 0;
  ok = out && mulib_hdf5_info_ (d, out, &mem);
  H5Dclose (d);
  return ok;
}
int
mulib_hdf5_native_read (const mulib_hdf5_native_file_t *f, const char *p,
                        void *data, size_t n)
{
  mulib_hdf5_native_info_t info;
  hid_t d = mulib_hdf5_dopen_ (f, p), mem;
  void *tmp = NULL;
  int ok = 0;
  if (d < 0) return 0;
  if (!mulib_hdf5_info_ (d, &info, &mem) || info.bytes != n || (!data && n)) goto done;
  if (!n) { ok = 1; goto done; }
  tmp = malloc (n);
  if (tmp && H5Dread (d, mem, H5S_ALL, H5S_ALL, H5P_DEFAULT, tmp) >= 0)
    { memcpy (data, tmp, n); ok = 1; }
done:
  free (tmp); H5Dclose (d);
  return ok;
}
int
mulib_hdf5_native_write (const mulib_hdf5_native_file_t *f, const char *p,
                         const mulib_arraycontainer_dtype_t *dt,
                         const mulib_arraycontainer_shape_t *s, const void *data, size_t n)
{
  hid_t mem, file, space = -1, d = -1, access = -1;
  hsize_t dims[MULIB_ARRAYCONTAINER_MAX_RANK];
  size_t want;
  int ok = 0;
  if (!f || f->handle < 0 || !p || !dt || !s || s->fortran_order || (!data && n)
      || (dt->width == 1 && dt->byteorder != '|' && dt->byteorder != '='
          && dt->byteorder != '<' && dt->byteorder != '>')
      || (dt->width > 1 && dt->byteorder != mulib_hdf5_host_order_ () && dt->byteorder != '=')
      || !mulib_hdf5_types_ (dt, &mem, &file)
      || !mulib_arraycontainer_size (s, dt->width, &want) || want != n) return 0;
  for (size_t i = 0; i < s->rank; ++i)
    { dims[i] = (hsize_t)s->dims[i]; if ((size_t)dims[i] != s->dims[i]) return 0; }
  space = s->rank ? H5Screate_simple ((int)s->rank, dims, NULL) : H5Screate (H5S_SCALAR);
  access = H5Pcreate (H5P_LINK_ACCESS);
  if (space < 0 || access < 0 || H5Pset_elink_cb (access, mulib_hdf5_link_, NULL) < 0) goto done;
  /* Ensure parent resolves locally; separate final component avoids
     traversing external links while H5Dcreate2 creates the dataset. */
  {
    const char *slash = strrchr (p, '/'), *name = slash ? slash + 1 : p;
    hid_t parent = f->handle;
    char *dir = NULL;
    if (!*name) goto done;
    if (slash)
      {
        size_t len = slash == p ? 1 : (size_t)(slash - p);
        dir = (char *)malloc (len + 1);
        if (!dir) goto done;
        memcpy (dir, p, len); dir[len] = 0;
        parent = H5Gopen2 (f->handle, dir, access);
        free (dir);
        if (parent < 0) goto done;
      }
    d = H5Dcreate2 (parent, name, file, space, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    if (d >= 0)
      {
        ok = !n || H5Dwrite (d, mem, H5S_ALL, H5S_ALL, H5P_DEFAULT, data) >= 0;
        H5Dclose (d);
        if (!ok) H5Ldelete (parent, name, H5P_DEFAULT);
      }
    if (slash) H5Gclose (parent);
  }
done:
  if (space >= 0) H5Sclose (space);
  if (access >= 0) H5Pclose (access);
  return ok;
}
#endif
#endif
