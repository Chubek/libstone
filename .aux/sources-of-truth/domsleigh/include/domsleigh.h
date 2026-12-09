#ifndef DOMSLEIGH_H
#define DOMSLEIGH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(DOMSLEIGH_BUILD_SHARED)
#  if defined(DOMSLEIGH_BUILDING)
#    define DOMSLEIGH_API __declspec(dllexport)
#  else
#    define DOMSLEIGH_API __declspec(dllimport)
#  endif
#else
#  define DOMSLEIGH_API
#endif

typedef struct DomsleighHandle DomsleighHandle;

typedef enum DomsleighStatus {
  DOMSLEIGH_OK = 0,
  DOMSLEIGH_ERR = -1,
  DOMSLEIGH_ERR_ARGUMENT = -2,
  DOMSLEIGH_ERR_PYTHON = -3
} DomsleighStatus;

DOMSLEIGH_API int domsleigh_initialize(void);
DOMSLEIGH_API void domsleigh_shutdown(void);

DOMSLEIGH_API const char *domsleigh_last_error(void);
DOMSLEIGH_API void domsleigh_clear_error(void);

DOMSLEIGH_API DomsleighHandle *domsleigh_handle_retain(DomsleighHandle *handle);
DOMSLEIGH_API void domsleigh_handle_free(DomsleighHandle *handle);
DOMSLEIGH_API void domsleigh_free(DomsleighHandle *handle);

DOMSLEIGH_API const char *domsleigh_handle_type(const DomsleighHandle *handle);

DOMSLEIGH_API DomsleighHandle *domsleigh_parse(const char *source,
                                               size_t size,
                                               const char *kind);
DOMSLEIGH_API DomsleighHandle *domsleigh_parse_file(const char *path,
                                                    const char *kind);
DOMSLEIGH_API DomsleighHandle *domsleigh_parse_pspec(const char *source,
                                                     size_t size);
DOMSLEIGH_API DomsleighHandle *domsleigh_parse_cspec(const char *source,
                                                     size_t size);
DOMSLEIGH_API DomsleighHandle *domsleigh_parse_slaspec(const char *source,
                                                       size_t size);
DOMSLEIGH_API DomsleighHandle *domsleigh_parse_pcode_ir(const char *source,
                                                        size_t size);

DOMSLEIGH_API DomsleighHandle *domsleigh_load_architecture(const char *path,
                                                           const char *name);
DOMSLEIGH_API DomsleighHandle *domsleigh_load_processor(const char *processor,
                                                        const char *variant,
                                                        int rich,
                                                        int strict);
DOMSLEIGH_API DomsleighHandle *domsleigh_load_pcps(const char *processor,
                                                   const char *variant,
                                                   int strict);
DOMSLEIGH_API DomsleighHandle *domsleigh_load_pdps(const char *processor,
                                                   const char *variant,
                                                   int strict);
DOMSLEIGH_API DomsleighHandle *domsleigh_load_richspec(const char *path);

DOMSLEIGH_API DomsleighHandle *domsleigh_request(const char *processor,
                                                 const char *variant,
                                                 const char *items_csv,
                                                 const char *format,
                                                 int strict);

DOMSLEIGH_API char *domsleigh_request_dump(const char *processor,
                                           const char *variant,
                                           const char *items_csv,
                                           const char *format,
                                           int strict);
DOMSLEIGH_API char *domsleigh_list_processors(void);
DOMSLEIGH_API char *domsleigh_discover_architectures(const char *root);

DOMSLEIGH_API char *domsleigh_preprocess_text(const char *source,
                                              size_t size,
                                              const char *filename,
                                              const char *include_paths_csv,
                                              int strict);
DOMSLEIGH_API char *domsleigh_preprocess_file(const char *path,
                                              const char *include_paths_csv,
                                              int strict);
DOMSLEIGH_API char *domsleigh_preprocess(const char *source,
                                         const char *filename);

DOMSLEIGH_API char *domsleigh_serialize(const DomsleighHandle *handle,
                                        const char *format);
DOMSLEIGH_API char *domsleigh_to_json(const DomsleighHandle *handle);
DOMSLEIGH_API int domsleigh_write_file(const DomsleighHandle *handle,
                                       const char *path,
                                       const char *format);

DOMSLEIGH_API void domsleigh_free_string(char *text);

#ifdef __cplusplus
}
#endif

#endif
