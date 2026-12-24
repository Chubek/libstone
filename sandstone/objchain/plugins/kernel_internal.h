#ifndef OBJCHAIN_KERNEL_INTERNAL_H
#define OBJCHAIN_KERNEL_INTERNAL_H

#include "objchain.h"

typedef enum {
    OC_KERNEL_ORPHAN_PLACE,
    OC_KERNEL_ORPHAN_WARN,
    OC_KERNEL_ORPHAN_ERROR,
    OC_KERNEL_ORPHAN_DISCARD
} OcKernelOrphans;

typedef struct {
    uint32_t section; /* Output section index, or OC_UNDEF for discarded inputs. */
    uint64_t offset;
} OcKernelPlacement;

typedef struct {
    OcSection section; /* Fully laid out contents; b is empty for SHT_NOBITS. */
    uint64_t vma, lma;
    uint64_t segments; /* Bits in the script's PHDRS table; zero if none. */
} OcKernelSection;

typedef struct {
    char *name;
    uint32_t type, flags;
    int explicit_flags, filehdr, phdrs;
} OcKernelSegment;

typedef struct {
    OcKernelSection *sections;
    size_t section_count, section_capacity;
    OcKernelPlacement *inputs; /* Indexed by the combined object's section IDs. */
    uint32_t *symbol_sections; /* Overrides for script symbols with absolute values. */
    OcKernelSegment *segments;
    size_t segment_count, segment_capacity;
    char *entry;
} OcKernelLayout;

typedef enum {
    OC_KERNEL_INPUT_FILE,
    OC_KERNEL_GROUP_START,
    OC_KERNEL_GROUP_END
} OcKernelInputKind;

typedef struct {
    OcKernelInputKind kind;
    const char *path;
    int whole_archive;
} OcKernelInput;

typedef struct {
    uint64_t page_size;
    uint32_t build_id_input; /* Input section ID or OC_UNDEF. */
    int emit_relocs, discard_local_labels;
} OcKernelWriteOptions;

int oc_kernel_combine(OcObject *, const OcKernelInput *, size_t, const char *,
                      const char *const *, size_t, OcError *);
int oc_kernel_layout(OcKernelLayout *, OcObject *, const char *script_path,
                     OcKernelOrphans, uint64_t max_page_size, OcError *);
void oc_kernel_layout_free(OcKernelLayout *);
int oc_kernel_write(const char *, OcObject *, OcKernelLayout *, const char *entry,
                    const OcKernelWriteOptions *, OcError *);
void oc_kernel_build_id(unsigned char *, size_t, size_t);
int oc_kernel_partial(const char *, const OcObject *, OcError *);

#endif
