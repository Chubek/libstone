#ifndef ARCHBFO_H
#define ARCHBFO_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define ARCHBFO_ABI_VERSION 1u
typedef struct abfo_registry abfo_registry;
typedef struct abfo_object abfo_object;
typedef enum {ABFO_OK=0,ABFO_INVALID=1,ABFO_ERROR=2} abfo_status;
typedef enum {ABFO_SECTION=1,ABFO_SYMBOL=2,ABFO_RELOCATION=3,ABFO_SEGMENT=4,ABFO_MEMBER=5} abfo_role;
unsigned abfo_abi_version(void);
const char *abfo_last_error(void);
abfo_registry *abfo_registry_create(void);
void abfo_registry_destroy(abfo_registry *);
abfo_status abfo_install(abfo_registry *,const char *source,size_t length);
typedef struct abfo_provider_v1 {
    uint32_t version;
    size_t struct_size;
    void *context;
    /* Borrowed buffer remains valid until install_provider returns. */
    abfo_status (*descriptor)(void *,const uint8_t **,size_t *,int *is_bfoir);
} abfo_provider_v1;
abfo_status abfo_install_provider(abfo_registry *,const abfo_provider_v1 *);
abfo_status abfo_install_bfoir(abfo_registry *,const uint8_t *,size_t);
abfo_status abfo_open(abfo_registry *,const uint8_t *,size_t,const char *format,abfo_object **);
void abfo_object_destroy(abfo_object *);
const char *abfo_object_format(const abfo_object *);
size_t abfo_entity_count(const abfo_object *,abfo_role);
abfo_status abfo_entity_uint(const abfo_object *,abfo_role,size_t,const char *,uint64_t *);
abfo_status abfo_entity_text(const abfo_object *,abfo_role,size_t,const char *,const char **,size_t *);
abfo_status abfo_entity_bytes(const abfo_object *,abfo_role,size_t,const uint8_t **,size_t *);
abfo_status abfo_exact_bytes(const abfo_object *,const uint8_t **,size_t *);
#ifdef __cplusplus
}
#endif
#endif
