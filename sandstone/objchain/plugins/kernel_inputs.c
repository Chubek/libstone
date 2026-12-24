#include "kernel_internal.h"
#include <ar.h>
#include <stdlib.h>
#include <string.h>

#define THIN_MAGIC "!<thin>\n"

typedef struct {
    size_t offset, size;
    int selected;
} ArchiveMember;

typedef struct {
    const char *path;
    OcBytes bytes, long_names;
    ArchiveMember *members;
    size_t member_count, member_capacity;
    OcArchiveSymbol *symbols;
    size_t symbol_count;
    int thin;
} KernelArchive;

typedef struct {
    OcObject object;
    OcIndex names;
    const char *entry;
} InputLink;

static void archive_free(KernelArchive *archive)
{
    free(archive->bytes.p);
    free(archive->members);
    free(archive->symbols);
}

static int decimal_field(const char *text, size_t width, size_t *value)
{
    size_t i = 0, number = 0;
    for (; i < width && text[i] >= '0' && text[i] <= '9'; ++i) {
        unsigned digit = (unsigned)(text[i] - '0');
        if (number > (SIZE_MAX - digit) / 10)
            return -1;
        number = number * 10 + digit;
    }
    if (!i)
        return -1;
    for (; i < width; ++i)
        if (text[i] != ' ')
            return -1;
    *value = number;
    return 0;
}

static uint64_t index_word(const unsigned char *p, size_t width)
{
    uint64_t word = 0;
    for (size_t i = 0; i < width; ++i)
        word = (word << 8) | p[i];
    return word;
}

static size_t archive_member_at(const KernelArchive *archive, uint64_t offset)
{
    size_t low = 0, high = archive->member_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (archive->members[mid].offset < offset)
            low = mid + 1;
        else
            high = mid;
    }
    return low < archive->member_count && archive->members[low].offset == offset
           ? low : archive->member_count;
}

static int archive_index(KernelArchive *archive, OcBytes index, size_t width, OcError *error)
{
    if (index.n < width)
        goto malformed;
    uint64_t count = index_word(index.p, width);
    if (count > index.n / width - 1 || count > OC_MAX / sizeof *archive->symbols)
        goto malformed;
    if (!count)
        return 0;
    archive->symbols = calloc((size_t)count, sizeof *archive->symbols);
    if (!archive->symbols)
        return oc_error(error, "out of memory");
    archive->symbol_count = (size_t)count;
    const unsigned char *name = index.p + width * (archive->symbol_count + 1);
    const unsigned char *end = index.p + index.n;
    for (size_t i = 0; i < archive->symbol_count; ++i) {
        const unsigned char *next = memchr(name, 0, (size_t)(end - name));
        size_t member = archive_member_at(archive, index_word(index.p + width * (i + 1), width));
        if (!next || next == name || member == archive->member_count)
            goto malformed;
        archive->symbols[i] = (OcArchiveSymbol){(const char *)name, member};
        name = next + 1;
    }
    return 0;
malformed:
    return oc_error(error, "%s: malformed GNU archive symbol index", archive->path);
}

static int archive_open(KernelArchive *archive, int whole_archive, OcError *error)
{
    OcBytes index = {0};
    size_t width = 0;
    const OcBytes *bytes = &archive->bytes;
    for (size_t offset = SARMAG; offset < bytes->n; ) {
        struct ar_hdr header;
        size_t size;
        if (!oc_range(bytes->n, offset, sizeof header))
            goto malformed;
        memcpy(&header, bytes->p + offset, sizeof header);
        if (memcmp(header.ar_fmag, ARFMAG, sizeof header.ar_fmag) ||
            decimal_field(header.ar_size, sizeof header.ar_size, &size))
            goto malformed;
        int index32 = !memcmp(header.ar_name, "/ ", 2);
        int index64 = !memcmp(header.ar_name, "/SYM64/ ", 8);
        int long_names = !memcmp(header.ar_name, "// ", 3);
        int metadata = index32 || index64 || long_names;
        /* In a thin archive only the name and symbol tables have contents;
         * a regular member's recorded size describes its external file. */
        size_t stored = archive->thin && !metadata ? 0 : size;
        size_t data = offset + sizeof header;
        if (!oc_range(bytes->n, data, stored) ||
            !oc_range(bytes->n, data + stored, stored & 1))
            goto malformed;
        if (index32 || index64) {
            if (width)
                goto malformed;
            width = index32 ? 4 : 8;
            index = (OcBytes){.p = bytes->p + data, .n = stored};
        } else if (long_names) {
            if (archive->long_names.p)
                goto malformed;
            archive->long_names = (OcBytes){.p = bytes->p + data, .n = stored};
        } else {
            void *members = oc_reserve(archive->members, &archive->member_capacity,
                                       archive->member_count + 1, sizeof *archive->members, error);
            if (!members)
                return -1;
            archive->members = members;
            archive->members[archive->member_count++] = (ArchiveMember){.offset = offset, .size = stored};
        }
        offset = data + stored + (stored & 1);
    }
    if (whole_archive || !archive->member_count)
        return 0;
    if (!width)
        return oc_error(error, "%s: archive without a symbol index requires --whole-archive", archive->path);
    return archive_index(archive, index, width, error);
malformed:
    return oc_error(error, "%s: malformed GNU archive", archive->path);
}

static char *archive_member_name(const KernelArchive *archive, const ArchiveMember *member,
                                 size_t *nested_offset, OcError *error)
{
    struct ar_hdr header;
    memcpy(&header, archive->bytes.p + member->offset, sizeof header);
    const char *start = header.ar_name;
    size_t length = sizeof header.ar_name;
    *nested_offset = SIZE_MAX;
    if (*start == '/') {
        size_t offset;
        const OcBytes *names = &archive->long_names;
        /* GNU ar can leave a slash in the last byte of a padded /offset
         * field when rewriting a thin archive. The offset is unchanged. */
        size_t field = length - 1 - (start[length - 1] == '/');
        const char *colon = memchr(start + 1, ':', field);
        size_t name_field = colon ? (size_t)(colon - (start + 1)) : field;
        if (decimal_field(start + 1, name_field, &offset) || offset >= names->n ||
            (offset && names->p[offset - 1] != '\n'))
            goto malformed;
        /* /name-offset:member-offset references a member of an ordinary
         * archive rather than a standalone object file. */
        if (colon && (!archive->thin ||
                      decimal_field(colon + 1, field - name_field - 1, nested_offset) ||
                      *nested_offset == SIZE_MAX))
            goto malformed;
        start = (const char *)names->p + offset;
        const char *end = memchr(start, '\n', names->n - offset);
        if (!end || end - start < 2 || end[-1] != '/')
            goto malformed;
        length = (size_t)(end - start - 1);
    } else {
        if (!memcmp(start, "#1/", 3))
            goto malformed; /* BSD extended names are outside the GNU format. */
        while (length && start[length - 1] == ' ')
            --length;
        if (length && start[length - 1] == '/')
            --length;
    }
    if (!length || memchr(start, '\0', length))
        goto malformed;
    char *name = malloc(length + 1);
    if (!name) {
        oc_error(error, "out of memory");
        return NULL;
    }
    memcpy(name, start, length);
    name[length] = '\0';
    return name;
malformed:
    oc_error(error, "%s: malformed or unsupported GNU archive member name", archive->path);
    return NULL;
}

static int merge_bytes(InputLink *link, const char *path, const OcBytes *bytes, OcError *error)
{
    OcObject object = {0};
    int rc = oc_elf_read_bytes(path, bytes, &object, error);
    if (!rc && object.machine != EM_X86_64)
        rc = oc_error(error, "%s: native kernel link requires an AMD64 ELF object", path);
    if (!rc && !link->object.machine) {
        link->object.machine = object.machine;
        link->object.elf_flags = object.elf_flags;
    }
    if (!rc && link->object.elf_flags != object.elf_flags)
        rc = oc_error(error, "%s: ELF flags differ from first input", path);
    if (!rc)
        rc = oc_transfer_object(&link->object, &link->names, &object, error);
    oc_free(&object);
    return rc;
}

static int archive_extract(InputLink *link, KernelArchive *archive, size_t i, OcError *error)
{
    ArchiveMember *member = archive->members + i;
    size_t nested_offset;
    char *name = archive_member_name(archive, member, &nested_offset, error);
    if (!name)
        return -1;
    int rc;
    if (archive->thin) {
        char *path = oc_plan_path(archive->path, name, error);
        OcBytes bytes = {0};
        rc = path ? oc_read(path, &bytes, error) : -1;
        if (!rc && nested_offset != SIZE_MAX) {
            KernelArchive nested = {.path = path, .bytes = bytes};
            if (bytes.n < SARMAG || memcmp(bytes.p, ARMAG, SARMAG)) {
                rc = oc_error(error, "%s: thin member reference requires an ordinary GNU archive", path);
            } else if (!(rc = archive_open(&nested, 1, error))) {
                size_t index = archive_member_at(&nested, nested_offset);
                if (index == nested.member_count)
                    rc = oc_error(error, "%s: invalid thin member reference", path);
                else
                    rc = archive_extract(link, &nested, index, error);
            }
            archive_free(&nested);
        } else {
            if (!rc)
                rc = merge_bytes(link, path, &bytes, error);
            free(bytes.p);
        }
        free(path);
    } else {
        char path[256];
        snprintf(path, sizeof path, "%.120s(%.120s)", archive->path, name);
        OcBytes bytes = {.p = archive->bytes.p + member->offset + sizeof(struct ar_hdr),
                         .n = member->size};
        rc = merge_bytes(link, path, &bytes, error);
    }
    if (!rc)
        member->selected = 1;
    free(name);
    return rc;
}

static int unresolved(const InputLink *link, const char *name)
{
    uint32_t id;
    int entry = link->entry && !strcmp(link->entry, name);
    if (!oc_find(&link->names, name, &id))
        return entry;
    const OcSymbol *symbol = link->object.sym + id;
    return symbol->section == OC_UNDEF && (entry || ELF64_ST_BIND(symbol->info) == STB_GLOBAL);
}

static int archive_search(InputLink *link, KernelArchive *archive, int *changed, OcError *error)
{
    int extracted;
    do {
        extracted = 0;
        for (size_t i = 0; i < archive->symbol_count; ++i) {
            const OcArchiveSymbol *symbol = archive->symbols + i;
            if (archive->members[symbol->member].selected || !unresolved(link, symbol->name))
                continue;
            if (archive_extract(link, archive, symbol->member, error))
                return -1;
            if (unresolved(link, symbol->name))
                return oc_error(error, "%s: archive index names a symbol its member does not define: %s",
                                archive->path, symbol->name);
            extracted = *changed = 1;
        }
    } while (extracted);
    return 0;
}

static int load_input(InputLink *link, const OcKernelInput *input, KernelArchive *archive,
                      OcError *error)
{
    if (input->kind != OC_KERNEL_INPUT_FILE || !input->path || !*input->path)
        return oc_error(error, "invalid native kernel input");
    OcBytes bytes = {0};
    int rc = oc_read(input->path, &bytes, error);
    int thin = !rc && bytes.n >= SARMAG && !memcmp(bytes.p, THIN_MAGIC, SARMAG);
    if (rc || bytes.n < SARMAG || (!thin && memcmp(bytes.p, ARMAG, SARMAG))) {
        if (!rc)
            rc = merge_bytes(link, input->path, &bytes, error);
        free(bytes.p);
        return rc;
    }
    *archive = (KernelArchive){.path = input->path, .bytes = bytes, .thin = thin};
    if (archive_open(archive, input->whole_archive, error))
        return -1;
    if (!input->whole_archive) {
        int changed;
        return archive_search(link, archive, &changed, error);
    }
    for (size_t i = 0; i < archive->member_count; ++i)
        if (archive_extract(link, archive, i, error))
            return -1;
    return 0;
}

static int load_group(InputLink *link, const OcKernelInput *inputs, size_t count, OcError *error)
{
    if (!count)
        return 0;
    if (count > OC_MAX / sizeof(KernelArchive))
        return oc_error(error, "too many inputs in archive group");
    KernelArchive *archives = calloc(count, sizeof *archives);
    if (!archives)
        return oc_error(error, "out of memory");
    int rc = -1;
    for (size_t i = 0; i < count; ++i)
        if (load_input(link, inputs + i, archives + i, error))
            goto done;
    /* Each pass only revisits lazy archives; objects and whole archives
     * have already contributed all their sections in command-line order. */
    int changed;
    do {
        changed = 0;
        for (size_t i = 0; i < count; ++i)
            if (archive_search(link, archives + i, &changed, error))
                goto done;
    } while (changed);
    rc = 0;
done:
    for (size_t i = 0; i < count; ++i)
        archive_free(archives + i);
    free(archives);
    return rc;
}

int oc_kernel_combine(OcObject *out, const OcKernelInput *inputs, size_t count, const char *entry,
                      const char *const *undefined, size_t undefined_count, OcError *error)
{
    if (!out || !inputs || !count || (undefined_count && !undefined))
        return oc_error(error, "invalid native kernel input list");
    InputLink link = {.entry = entry};
    int rc = -1;
    for (size_t i = 0; i < undefined_count; ++i) {
        const char *name = undefined[i];
        uint32_t id;
        if (!name || !*name) {
            oc_error(error, "empty forced undefined symbol");
            goto done;
        }
        if (oc_find(&link.names, name, &id))
            continue;
        OcSymbol symbol = {.name = (char *)name, .section = OC_UNDEF,
                           .info = ELF64_ST_INFO(STB_GLOBAL, STT_NOTYPE)};
        if (oc_symbol(&link.object, symbol, &id, error) ||
            oc_index(&link.names, link.object.sym[id].name, id, error))
            goto done;
    }
    for (size_t i = 0; i < count; ++i) {
        if (inputs[i].kind == OC_KERNEL_GROUP_START) {
            size_t end = i + 1;
            while (end < count && inputs[end].kind == OC_KERNEL_INPUT_FILE)
                ++end;
            if (end == count || inputs[end].kind != OC_KERNEL_GROUP_END) {
                oc_error(error, "unterminated or nested archive group");
                goto done;
            }
            if (load_group(&link, inputs + i + 1, end - i - 1, error))
                goto done;
            i = end;
        } else {
            KernelArchive archive = {0};
            int failed = load_input(&link, inputs + i, &archive, error);
            archive_free(&archive);
            if (failed)
                goto done;
        }
    }
    if (!link.object.machine) {
        oc_error(error, "no ELF objects selected for native kernel link");
        goto done;
    }
    *out = link.object;
    link.object = (OcObject){0};
    rc = 0;
done:
    oc_free(&link.object);
    free(link.names.p);
    return rc;
}
