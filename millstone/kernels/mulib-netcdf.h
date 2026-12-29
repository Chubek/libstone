/** @file mulib-netcdf.h
 * @brief NetCDF classic CDF-1/CDF-2/CDF-5 in-memory index and native C adapter.
 * Define MULIB_IMPL_NETCDF and UTF8 once for portable reader.
 * Define MULIB_NETCDF_NATIVE in all native-adapter translation units,
 * include NetCDF C development headers and link libnetcdf for CDF-1/2/5
 * and NetCDF-4 numeric/character array reading and writing.
 */
#ifndef MULIB_NETCDF_H
#define MULIB_NETCDF_H
#include "mulib-arraycontainer.h"
#include "mulib-binfile.h"
#ifdef MULIB_NETCDF_NATIVE
#include <netcdf.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_netcdf_type
{
  MULIB_NETCDF_I8 = 1, MULIB_NETCDF_CHAR, MULIB_NETCDF_I16, MULIB_NETCDF_I32,
  MULIB_NETCDF_F32, MULIB_NETCDF_F64, MULIB_NETCDF_U8, MULIB_NETCDF_U16,
  MULIB_NETCDF_U32, MULIB_NETCDF_I64, MULIB_NETCDF_U64
} mulib_netcdf_type;
typedef struct mulib_netcdf_dimension
{
  mulib_binfile_t name;
  size_t length;
  int unlimited;
} mulib_netcdf_dimension_t;
typedef struct mulib_netcdf_variable
{
  mulib_binfile_t name, attributes;
  mulib_netcdf_type type;
  size_t rank, dimids[MULIB_ARRAYCONTAINER_MAX_RANK];
  size_t begin, slab_bytes, padded_bytes;
  int record;
} mulib_netcdf_variable_t;
typedef struct mulib_netcdf
{
  mulib_binfile_t image, attributes;
  unsigned version;
  size_t header_size, num_records, record_size;
  size_t n_dimensions, n_variables;
  mulib_netcdf_dimension_t *dimensions;
  mulib_netcdf_variable_t *variables;
} mulib_netcdf_t;
/** Width in bytes for built-in NetCDF atomic numeric/char types. */
size_t mulib_netcdf_width (mulib_netcdf_type);
/** Open complete CDF-1/2/5 image. Validate header, dimensions/attributes,
 * fixed data and interleaved record geometry. Not streaming numrecs.
 * max_entries bounds dimensions, variables and all attributes. */
int mulib_netcdf_open (const void *bytes, size_t length, size_t max_header,
                       size_t max_entries, mulib_netcdf_t *out);
void mulib_netcdf_close (mulib_netcdf_t *);
/** Borrow exact fixed variable payload or one record slab from a record
 * variable. record_index must be zero for non-record variables. */
int mulib_netcdf_slab (const mulib_netcdf_t *, size_t variable, size_t record_index,
                       mulib_binfile_t *out);
/** Borrow a selected element's big-endian wire bytes (1/2/4/8 bytes). */
int mulib_netcdf_element (const mulib_netcdf_t *, size_t variable,
                          const size_t *indices, mulib_binfile_t *out);
#ifdef MULIB_NETCDF_NATIVE
typedef struct mulib_netcdf_native_file
{
  int id; /* initialize -1; not copyable */
} mulib_netcdf_native_file_t;
typedef struct mulib_netcdf_native_info
{
  mulib_netcdf_type type;
  mulib_arraycontainer_shape_t shape;
  size_t bytes;
} mulib_netcdf_native_info_t;
/** Local, trusted files only. Native library is not sandboxed. */
int mulib_netcdf_native_open (const char *path, mulib_netcdf_native_file_t *out);
/** Create non-clobbering CDF-1/2/5 or NetCDF4 (version=4), in define mode. */
int mulib_netcdf_native_create (const char *path, unsigned version, mulib_netcdf_native_file_t *out);
int mulib_netcdf_native_close (mulib_netcdf_native_file_t *);
int mulib_netcdf_native_def_dim (const mulib_netcdf_native_file_t *, const char *name,
                                  size_t length, int *id);
int mulib_netcdf_native_def_var (const mulib_netcdf_native_file_t *, const char *name,
                                  mulib_netcdf_type, size_t rank, const int *dimids, int *id);
int mulib_netcdf_native_enddef (const mulib_netcdf_native_file_t *);
int mulib_netcdf_native_variable (const mulib_netcdf_native_file_t *, const char *name,
                                   int *id, mulib_netcdf_native_info_t *out);
/** Native-endian rectangular hyperslab, exact buffer size. Read is atomic.
 * For rank zero use NULL start/count; for other ranks both arrays required.
 * Write supports extending unlimited dimensions. */
int mulib_netcdf_native_read (const mulib_netcdf_native_file_t *, int id,
                               const size_t *start, const size_t *count, void *data, size_t bytes);
int mulib_netcdf_native_write (const mulib_netcdf_native_file_t *, int id,
                                const size_t *start, const size_t *count, const void *data, size_t bytes);
#endif
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NETCDF) && !defined(MULIB_NETCDF_IMPLEMENTED)
#define MULIB_NETCDF_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include "mulib-utf8.h"
#include <stdlib.h>
size_t
mulib_netcdf_width (mulib_netcdf_type t)
{
  static const unsigned w[] = {0,1,1,2,4,4,8,1,2,4,8,8};
  return (unsigned)t < sizeof w / sizeof *w ? w[t] : 0;
}
static int
mulib_nc_pad_ (size_t n, size_t *padded)
{ return mulib_ct_add_ (n, (4 - n % 4) % 4, padded); }
static int
mulib_nc_size_ (mulib_ct_cursor_ *c, unsigned width, size_t *v)
{
  uint64_t raw;
  if (!mulib_ct_uint_ (c, width, 1, &raw) || raw > SIZE_MAX) return 0;
  *v = (size_t)raw;
  return 1;
}
static int
mulib_nc_list_ (mulib_ct_cursor_ *c, unsigned width, size_t expected, size_t *count)
{
  size_t tag;
  return mulib_nc_size_ (c, 4, &tag) && mulib_nc_size_ (c, width, count)
      && ((tag == 0 && !*count) || (tag == expected && *count));
}
static int
mulib_nc_name_ (mulib_ct_cursor_ *c, unsigned width, mulib_binfile_t *name)
{
  size_t n, padded;
  const unsigned char *p;
  if (!mulib_nc_size_ (c, width, &n) || !n || !mulib_nc_pad_ (n, &padded)
      || !mulib_ct_take_ (c, padded, &p) || !mulib_utf8_validate (p, n)
      || p[n - 1] == ' ') return 0;
  for (size_t i = 0; i < n; ++i)
    if (p[i] < 32 || p[i] == 127 || p[i] == '/') return 0;
  for (size_t i = n; i < padded; ++i)
    if (p[i]) return 0;
  name->data = p; name->size = n;
  return 1;
}
static int
mulib_nc_attr_ (mulib_ct_cursor_ *c, unsigned width, size_t max_type,
                size_t *budget, mulib_binfile_t *span)
{
  size_t start = c->pos, count, ty, length, bytes, padded;
  mulib_binfile_t name;
  const unsigned char *data;
  if (!mulib_nc_list_ (c, width, 12, &count) || count > *budget
      || count > (c->n - c->pos) / (2 * width + 8)) return 0;
  *budget -= count;
  for (size_t i = 0; i < count; ++i)
    {
      if (!mulib_nc_name_ (c, width, &name) || !mulib_nc_size_ (c, 4, &ty)
          || !ty || ty > max_type || !mulib_nc_size_ (c, width, &length)
          || !mulib_ct_mul_ (length, mulib_netcdf_width ((mulib_netcdf_type)ty), &bytes)
          || !mulib_nc_pad_ (bytes, &padded) || !mulib_ct_take_ (c, padded, &data)) return 0;
      for (size_t j = bytes; j < padded; ++j) if (data[j]) return 0;
    }
  span->data = c->p + start; span->size = c->pos - start;
  return 1;
}
static int
mulib_nc_range_cmp_ (const void *a, const void *b)
{
  const mulib_netcdf_variable_t *x = *(const mulib_netcdf_variable_t *const *)a;
  const mulib_netcdf_variable_t *y = *(const mulib_netcdf_variable_t *const *)b;
  if (x->record != y->record) return x->record - y->record;
  return x->begin < y->begin ? -1 : x->begin > y->begin;
}
void
mulib_netcdf_close (mulib_netcdf_t *r)
{
  if (r) { free (r->dimensions); free (r->variables); memset (r, 0, sizeof *r); }
}
int
mulib_netcdf_open (const void *bytes, size_t n, size_t max_header,
                   size_t max_entries, mulib_netcdf_t *out)
{
  mulib_netcdf_t r;
  mulib_ct_cursor_ c;
  const unsigned char *p = (const unsigned char *)bytes;
  const mulib_netcdf_variable_t **ranges = NULL;
  size_t unlimited = SIZE_MAX, end, nrecvars = 0, first_record = 0, max_type;
  unsigned width, offset_width;
  uint64_t records;
  memset (&r, 0, sizeof r);
  if (!p || !out || out->image.data || out->dimensions || out->variables
      || n < 8 || max_header < 8 || memcmp (p, "CDF", 3)
      || (p[3] != 1 && p[3] != 2 && p[3] != 5)) return 0;
  r.image.data = p; r.image.size = n; r.version = p[3];
  /* CDF-5 widens sizes and counts, while tags and atomic type IDs stay 32-bit. */
  width = r.version == 5 ? 8 : 4;
  offset_width = r.version == 1 ? 4 : 8;
  max_type = r.version == 5 ? MULIB_NETCDF_U64 : MULIB_NETCDF_F64;
  c.p = p; c.n = n < max_header ? n : max_header; c.pos = 4;
  if (!mulib_ct_uint_ (&c, width, 1, &records) || records > SIZE_MAX
      || records == (width == 8 ? UINT64_MAX : UINT32_MAX)
      || !mulib_nc_list_ (&c, width, 10, &r.n_dimensions) || r.n_dimensions > max_entries
      || r.n_dimensions > (c.n - c.pos) / (2 * width + 4)
      || r.n_dimensions > SIZE_MAX / sizeof *r.dimensions) goto fail;
  r.num_records = (size_t)records;
  max_entries -= r.n_dimensions;
  r.dimensions = (mulib_netcdf_dimension_t *)calloc (r.n_dimensions ? r.n_dimensions : 1, sizeof *r.dimensions);
  if (!r.dimensions) goto fail;
  for (size_t i = 0; i < r.n_dimensions; ++i)
    {
      mulib_netcdf_dimension_t *d = r.dimensions + i;
      if (!mulib_nc_name_ (&c, width, &d->name)
          || !mulib_nc_size_ (&c, width, &d->length)) goto fail;
      if (!d->length)
        {
          if (unlimited != SIZE_MAX) goto fail;
          unlimited = i; d->unlimited = 1; d->length = r.num_records;
        }
    }
  if (unlimited == SIZE_MAX && r.num_records) goto fail;
  if (!mulib_nc_attr_ (&c, width, max_type, &max_entries, &r.attributes)
      || !mulib_nc_list_ (&c, width, 11, &r.n_variables) || r.n_variables > max_entries
      || r.n_variables > (c.n - c.pos) / (4 * width + offset_width + 12)
      || r.n_variables > SIZE_MAX / sizeof *r.variables) goto fail;
  max_entries -= r.n_variables;
  r.variables = (mulib_netcdf_variable_t *)calloc (r.n_variables ? r.n_variables : 1, sizeof *r.variables);
  ranges = (const mulib_netcdf_variable_t **)calloc (r.n_variables ? r.n_variables : 1, sizeof *ranges);
  if (!r.variables || !ranges) goto fail;
  for (size_t i = 0; i < r.n_variables; ++i)
    {
      mulib_netcdf_variable_t *v = r.variables + i;
      size_t ty, product = 1;
      uint64_t vsize;
      if (!mulib_nc_name_ (&c, width, &v->name)
          || !mulib_nc_size_ (&c, width, &v->rank)
          || v->rank > MULIB_ARRAYCONTAINER_MAX_RANK) goto fail;
      for (size_t j = 0; j < v->rank; ++j)
        {
          size_t id;
          if (!mulib_nc_size_ (&c, width, &id) || id >= r.n_dimensions) goto fail;
          v->dimids[j] = id;
          if (id == unlimited)
            {
              if (j) goto fail;
              v->record = 1; ++nrecvars;
            }
          else if (!mulib_ct_mul_ (product, r.dimensions[id].length, &product)) goto fail;
        }
      if (!mulib_nc_attr_ (&c, width, max_type, &max_entries, &v->attributes)
          || !mulib_nc_size_ (&c, 4, &ty) || !ty || ty > max_type
          || !mulib_ct_mul_ (product, mulib_netcdf_width ((mulib_netcdf_type)ty), &v->slab_bytes)
          || !mulib_nc_pad_ (v->slab_bytes, &v->padded_bytes)
          || !mulib_ct_uint_ (&c, width, 1, &vsize)
          || !mulib_nc_size_ (&c, offset_width, &v->begin)
          || vsize != (width == 4 && v->padded_bytes > UINT32_MAX - 3
                       ? UINT32_MAX : v->padded_bytes)) goto fail;
      v->type = (mulib_netcdf_type)ty;
      ranges[i] = v;
    }
  r.header_size = c.pos; end = r.header_size;
  qsort (ranges, r.n_variables, sizeof *ranges, mulib_nc_range_cmp_);
  for (size_t i = 0; i < r.n_variables; ++i)
    {
      const mulib_netcdf_variable_t *v = ranges[i];
      if (v->begin % 4 || v->begin < end) goto fail;
      if (!v->record)
        {
          if (v->begin > n || v->padded_bytes > n - v->begin) goto fail;
          end = v->begin + v->padded_bytes;
        }
      else
        {
          if (!r.record_size)
            {
              first_record = v->begin;
              /* The first record may be beyond EOF before any record is written. */
              if (r.num_records && first_record > n) goto fail;
            }
          else if (v->begin - first_record != r.record_size) goto fail;
          if (!mulib_ct_add_ (r.record_size, nrecvars == 1 ? v->slab_bytes : v->padded_bytes,
                              &r.record_size)) goto fail;
          if (!mulib_ct_add_ (first_record, r.record_size, &end)) goto fail;
        }
    }
  if (r.num_records)
    {
      size_t bytes_needed;
      if (!r.record_size || !mulib_ct_mul_ (r.record_size, r.num_records, &bytes_needed)
          || bytes_needed > n - first_record) goto fail;
    }
  free (ranges); *out = r;
  return 1;
fail:
  free (ranges); mulib_netcdf_close (&r);
  return 0;
}
int
mulib_netcdf_slab (const mulib_netcdf_t *r, size_t var, size_t rec, mulib_binfile_t *out)
{
  const mulib_netcdf_variable_t *v;
  size_t off, delta;
  if (!r || !out || var >= r->n_variables) return 0;
  v = r->variables + var; off = v->begin;
  if (v->record)
    {
      if (rec >= r->num_records || !mulib_ct_mul_ (rec, r->record_size, &delta)
          || !mulib_ct_add_ (off, delta, &off)) return 0;
    }
  else if (rec) return 0;
  if (off > r->image.size || v->slab_bytes > r->image.size - off) return 0;
  out->data = r->image.data + off; out->size = v->slab_bytes;
  return 1;
}
int
mulib_netcdf_element (const mulib_netcdf_t *r, size_t var, const size_t *idx, mulib_binfile_t *out)
{
  const mulib_netcdf_variable_t *v;
  mulib_binfile_t slab;
  size_t off = 0, width;
  if (!r || !out || var >= r->n_variables) return 0;
  v = r->variables + var;
  if ((!idx && v->rank) || !mulib_netcdf_slab (r, var, v->record ? idx[0] : 0, &slab)) return 0;
  width = mulib_netcdf_width (v->type);
  for (size_t i = v->record ? 1 : 0; i < v->rank; ++i)
    {
      size_t len = r->dimensions[v->dimids[i]].length;
      if (idx[i] >= len || !mulib_ct_mul_ (off, len, &off) || !mulib_ct_add_ (off, idx[i], &off)) return 0;
    }
  if (!mulib_ct_mul_ (off, width, &off) || off > slab.size || width > slab.size - off) return 0;
  out->data = slab.data + off; out->size = width;
  return 1;
}
#ifdef MULIB_NETCDF_NATIVE
static int
mulib_nc_local_ (const char *p)
{ return p && *p && !strstr (p, "://"); }
int
mulib_netcdf_native_open (const char *p, mulib_netcdf_native_file_t *out)
{
  int id;
  if (!mulib_nc_local_ (p) || !out || out->id != -1 || nc_open (p, NC_NOWRITE, &id) != NC_NOERR) return 0;
  out->id = id;
  return 1;
}
int
mulib_netcdf_native_create (const char *p, unsigned version, mulib_netcdf_native_file_t *out)
{
  int id, flags = NC_NOCLOBBER;
  if (version == 2) flags |= NC_64BIT_OFFSET;
  else if (version == 5) flags |= NC_64BIT_DATA;
  else if (version == 4) flags |= NC_NETCDF4;
  else if (version != 1) return 0;
  if (!mulib_nc_local_ (p) || !out || out->id != -1 || nc_create (p, flags, &id) != NC_NOERR) return 0;
  out->id = id;
  return 1;
}
int
mulib_netcdf_native_close (mulib_netcdf_native_file_t *f)
{
  if (!f || f->id < 0 || nc_close (f->id) != NC_NOERR) return 0;
  f->id = -1;
  return 1;
}
int
mulib_netcdf_native_def_dim (const mulib_netcdf_native_file_t *f, const char *name,
                              size_t len, int *id)
{
  int result;
  if (!f || f->id < 0 || !name || !id || nc_def_dim (f->id, name, len, &result) != NC_NOERR) return 0;
  *id = result; return 1;
}
int
mulib_netcdf_native_def_var (const mulib_netcdf_native_file_t *f, const char *name,
                              mulib_netcdf_type type, size_t rank, const int *dims, int *id)
{
  int result;
  if (!f || f->id < 0 || !name || !id || !mulib_netcdf_width (type)
      || rank > MULIB_ARRAYCONTAINER_MAX_RANK || (!dims && rank)
      || nc_def_var (f->id, name, (nc_type)type, (int)rank, dims, &result) != NC_NOERR) return 0;
  *id = result; return 1;
}
int
mulib_netcdf_native_enddef (const mulib_netcdf_native_file_t *f)
{ return f && f->id >= 0 && nc_enddef (f->id) == NC_NOERR; }
static int
mulib_nc_native_info_ (const mulib_netcdf_native_file_t *f, int id,
                        mulib_netcdf_native_info_t *out, int *dimids)
{
  mulib_netcdf_native_info_t r;
  nc_type type;
  int rank;
  size_t width, native_width;
  memset (&r, 0, sizeof r);
  if (!f || f->id < 0 || nc_inq_varndims (f->id, id, &rank) != NC_NOERR
      || rank < 0 || rank > MULIB_ARRAYCONTAINER_MAX_RANK
      || nc_inq_vartype (f->id, id, &type) != NC_NOERR
      || !(width = mulib_netcdf_width ((mulib_netcdf_type)type))
      || nc_inq_type (f->id, type, NULL, &native_width) != NC_NOERR || width != native_width
      || nc_inq_vardimid (f->id, id, dimids) != NC_NOERR) return 0;
  r.type = (mulib_netcdf_type)type; r.shape.rank = (size_t)rank;
  for (int i = 0; i < rank; ++i)
    if (nc_inq_dimlen (f->id, dimids[i], &r.shape.dims[i]) != NC_NOERR) return 0;
  if (!mulib_arraycontainer_size (&r.shape, width, &r.bytes)) return 0;
  *out = r;
  return 1;
}
int
mulib_netcdf_native_variable (const mulib_netcdf_native_file_t *f, const char *name,
                               int *id, mulib_netcdf_native_info_t *out)
{
  int var, dims[MULIB_ARRAYCONTAINER_MAX_RANK];
  if (!f || f->id < 0 || !name || !id || !out || nc_inq_varid (f->id, name, &var) != NC_NOERR
      || !mulib_nc_native_info_ (f, var, out, dims)) return 0;
  *id = var;
  return 1;
}
static int
mulib_nc_hyperslab_ (const mulib_netcdf_native_file_t *f, int id,
                      const size_t *start, const size_t *count, size_t bytes, int write)
{
  mulib_netcdf_native_info_t info;
  int dims[MULIB_ARRAYCONTAINER_MAX_RANK];
  mulib_arraycontainer_shape_t selected;
  size_t need;
  if (!mulib_nc_native_info_ (f, id, &info, dims) || ((!start || !count) && info.shape.rank)) return 0;
  selected = info.shape;
  for (size_t i = 0; i < selected.rank; ++i)
    {
      size_t end;
      if (!mulib_ct_add_ (start[i], count[i], &end)) return 0;
      if (end > info.shape.dims[i])
        {
          int n, *ids = NULL, found = 0;
          if (!write || nc_inq_unlimdims (f->id, &n, NULL) != NC_NOERR || n < 1
              || (size_t)n > SIZE_MAX / sizeof *ids) return 0;
          ids = (int *)malloc ((size_t)n * sizeof *ids);
          if (!ids) return 0;
          if (nc_inq_unlimdims (f->id, &n, ids) == NC_NOERR)
            for (int j = 0; j < n; ++j)
              if (ids[j] == dims[i]) found = 1;
          free (ids);
          if (!found) return 0;
        }
      selected.dims[i] = count[i];
    }
  return mulib_arraycontainer_size (&selected, mulib_netcdf_width (info.type), &need) && need == bytes;
}
int
mulib_netcdf_native_read (const mulib_netcdf_native_file_t *f, int id,
                           const size_t *start, const size_t *count, void *data, size_t n)
{
  void *tmp;
  int ok;
  if ((!data && n) || !mulib_nc_hyperslab_ (f, id, start, count, n, 0)) return 0;
  if (!n) return 1;
  tmp = malloc (n);
  if (!tmp) return 0;
  ok = nc_get_vara (f->id, id, start, count, tmp) == NC_NOERR;
  if (ok) memcpy (data, tmp, n);
  free (tmp);
  return ok;
}
int
mulib_netcdf_native_write (const mulib_netcdf_native_file_t *f, int id,
                            const size_t *start, const size_t *count, const void *data, size_t n)
{
  if ((!data && n) || !mulib_nc_hyperslab_ (f, id, start, count, n, 1)) return 0;
  return !n || nc_put_vara (f->id, id, start, count, data) == NC_NOERR;
}
#endif
#endif
