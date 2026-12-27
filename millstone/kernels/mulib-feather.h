/** @file mulib-feather.h
 * @brief Feather v2 Arrow IPC file reader (V1 FEA1 is not supported).
 * Define MULIB_IMPL_FEATHER and ARROWIPC with its dependencies.
 */
#ifndef MULIB_FEATHER_H
#define MULIB_FEATHER_H
#include "mulib-arrowipc.h"
#ifdef __cplusplus
extern "C" {
#endif
/** Open Feather v2 file. Uses Arrow IPC validated file/block access;
 * primitive uncompressed columns use mulib_arrowipc_column. */
int mulib_feather_open (const void *data, size_t size, size_t max_metadata,
                        size_t max_messages, mulib_arrowipc_file_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_FEATHER) && !defined(MULIB_FEATHER_IMPLEMENTED)
#define MULIB_FEATHER_IMPLEMENTED
int
mulib_feather_open (const void *data, size_t size, size_t max_metadata,
                     size_t max_messages, mulib_arrowipc_file_t *out)
{ return mulib_arrowipc_open_file (data, size, max_metadata, max_messages, out); }
#endif
