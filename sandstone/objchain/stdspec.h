#ifndef OBJCHAIN_STDSPEC_H
#define OBJCHAIN_STDSPEC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A zero machine in the legacy object model means AMD64. */
const char *oc_target_name(uint16_t machine);
const char *oc_target_arch(uint16_t machine);
uint16_t oc_target_machine(const char *name);
int oc_target_width(uint16_t machine, uint32_t type);
const char *oc_target_reloc_name(uint16_t machine, uint32_t type);
int oc_target_reloc_code(uint16_t machine, const char *name, uint32_t *type);
int oc_target_reloc_declarable(uint16_t machine, uint32_t type);
int oc_target_section(uint16_t machine, uint32_t type);
const char *oc_identify(const unsigned char *data, size_t size);

#ifdef __cplusplus
}
#endif
#endif
