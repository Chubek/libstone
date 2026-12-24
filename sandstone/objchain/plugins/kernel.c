#include "kernel_internal.h"
#include "objchain_plugin.h"
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *entry, *script, *map;
    OcKernelInput *inputs;
    const char **roots;
    size_t input_count, root_count;
    OcKernelOrphans orphans;
    OcKernelWriteOptions image;
    int relocatable, build_id, strip_debug, fatal_warnings;
} KernelLink;

/* Options that take a value accept either a separate operand or the
 * attached form used by Kbuild. */
static int option_value(const char *arg, const char *name, int joined,
                        const char *const *args, size_t count, size_t *at,
                        const char **value, OcError *error)
{
    size_t length = strlen(name);
    if (strncmp(arg, name, length))
        return 0;
    if (!arg[length]) {
        if (*at + 1 == count || !*args[*at + 1])
            return oc_error(error, "missing argument to %s", name);
        *value = args[++*at];
    } else if (arg[length] == '=') {
        if (!arg[length + 1])
            return oc_error(error, "missing argument to %s", name);
        *value = arg + length + 1;
    } else if (joined) {
        *value = arg + length;
    } else {
        return 0;
    }
    return 1;
}

static int parse_link(KernelLink *link, const ObjChainLinkRequest *request, OcError *error)
{
    const char *const *args = request->options;
    size_t count = request->option_count;
    int operands = 0, whole_archive = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *arg = args[i], *value;
        int match;
        if (!*arg)
            return oc_error(error, "empty linker argument");
        if (operands || (arg[0] != '-' && arg[0] != '@')) {
            link->inputs[link->input_count++] =
                (OcKernelInput){OC_KERNEL_INPUT_FILE, arg, whole_archive};
        } else if (!strcmp(arg, "--")) {
            operands = 1;
        } else if (!strcmp(arg, "--whole-archive")) {
            whole_archive = 1;
        } else if (!strcmp(arg, "--no-whole-archive")) {
            whole_archive = 0;
        } else if (!strcmp(arg, "--start-group") || !strcmp(arg, "-(")) {
            link->inputs[link->input_count++] = (OcKernelInput){.kind = OC_KERNEL_GROUP_START};
        } else if (!strcmp(arg, "--end-group") || !strcmp(arg, "-)")) {
            link->inputs[link->input_count++] = (OcKernelInput){.kind = OC_KERNEL_GROUP_END};
        } else if (!strcmp(arg, "-r") || !strcmp(arg, "--relocatable")) {
            link->relocatable = 1;
        } else if (!strcmp(arg, "--emit-relocs") || !strcmp(arg, "-q")) {
            link->image.emit_relocs = 1;
        } else if (!strcmp(arg, "--strip-debug") || !strcmp(arg, "-S")) {
            link->strip_debug = 1;
        } else if (!strcmp(arg, "--discard-locals") || !strcmp(arg, "-X")) {
            link->image.discard_local_labels = 1;
        } else if (!strcmp(arg, "--discard-none")) {
            link->image.discard_local_labels = 0;
        } else if (!strcmp(arg, "--build-id") || !strcmp(arg, "--build-id=sha1")) {
            link->build_id = 1;
        } else if (!strcmp(arg, "--build-id=none")) {
            link->build_id = 0;
        } else if (!strcmp(arg, "--fatal-warnings")) {
            link->fatal_warnings = 1;
        } else if (!strcmp(arg, "--no-fatal-warnings")) {
            link->fatal_warnings = 0;
        } else if (!strcmp(arg, "-static") || !strcmp(arg, "-Bstatic") ||
                   !strcmp(arg, "--no-pie") || !strcmp(arg, "-no-pie") ||
                   !strcmp(arg, "--no-relax") || !strcmp(arg, "--no-dynamic-linker") ||
                   !strcmp(arg, "--no-warn-rwx-segments") || !strcmp(arg, "--no-warn-execstack") ||
                   !strcmp(arg, "--no-undefined") || !strcmp(arg, "-EL")) {
            /* The native kernel linker has these properties unconditionally. */
        } else if ((match = option_value(arg, "-T", 1, args, count, &i, &value, error)) ||
                   (match = option_value(arg, "--script", 0, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            if (link->script)
                return oc_error(error, "multiple kernel linker scripts are unsupported");
            link->script = value;
        } else if ((match = option_value(arg, "-e", 1, args, count, &i, &value, error)) ||
                   (match = option_value(arg, "--entry", 0, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            link->entry = value;
        } else if ((match = option_value(arg, "-u", 1, args, count, &i, &value, error)) ||
                   (match = option_value(arg, "--undefined", 0, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            link->roots[link->root_count++] = value;
        } else if ((match = option_value(arg, "-Map", 0, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            link->map = value;
        } else if ((match = option_value(arg, "-m", 1, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            if (strcmp(value, "elf_x86_64"))
                return oc_error(error, "unsupported kernel emulation: %s", value);
        } else if ((match = option_value(arg, "-z", 1, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            if (!strncmp(value, "max-page-size=", 14)) {
                const char *number = value + 14;
                char *end;
                errno = 0;
                uintmax_t page_size = strtoumax(number, &end, 0);
                if (*number < '0' || *number > '9' || *end || errno ||
                    page_size > UINT64_MAX || !oc_alignment((uint64_t)page_size))
                    return oc_error(error, "invalid max-page-size: %s", number);
                link->image.page_size = (uint64_t)page_size;
            } else if (strcmp(value, "noexecstack") && strcmp(value, "norelro") &&
                       strcmp(value, "noseparate-code")) {
                return oc_error(error, "unsupported -z option: %s", value);
            }
        } else if ((match = option_value(arg, "--orphan-handling", 0, args, count, &i, &value, error))) {
            if (match < 0)
                return -1;
            if (!strcmp(value, "place"))
                link->orphans = OC_KERNEL_ORPHAN_PLACE;
            else if (!strcmp(value, "warn"))
                link->orphans = OC_KERNEL_ORPHAN_WARN;
            else if (!strcmp(value, "error"))
                link->orphans = OC_KERNEL_ORPHAN_ERROR;
            else if (!strcmp(value, "discard"))
                link->orphans = OC_KERNEL_ORPHAN_DISCARD;
            else
                return oc_error(error, "unknown orphan policy: %s", value);
        } else {
            return oc_error(error, "unsupported kernel linker argument: %s", arg);
        }
    }

    for (size_t i = 0; i < request->input_count; ++i)
        link->inputs[link->input_count++] =
            (OcKernelInput){OC_KERNEL_INPUT_FILE, request->inputs[i], whole_archive};
    if (!link->input_count)
        return oc_error(error, "no kernel link inputs");
    if (!link->relocatable && !link->script)
        return oc_error(error, "kernel executable links require a linker script (-T)");
    if (link->relocatable && (link->script || link->build_id || link->map ||
                              link->image.discard_local_labels))
        return oc_error(error, "script, build ID, map and local-label filtering require a final link");
    if (link->fatal_warnings && link->orphans == OC_KERNEL_ORPHAN_WARN)
        link->orphans = OC_KERNEL_ORPHAN_ERROR;
    return 0;
}

static int strip_debug(OcObject *object, OcError *error)
{
    uint32_t *sections = calloc(object->ns + 1, sizeof *sections);
    uint32_t *symbols = calloc(object->ny + 1, sizeof *symbols);
    if (!sections || !symbols) {
        free(sections);
        free(symbols);
        return oc_error(error, "out of memory");
    }
    size_t kept = 0;
    for (size_t i = 0; i < object->ns; ++i) {
        OcSection *section = &object->sec[i];
        const char *name = section->name;
        if (!(section->flags & SHF_ALLOC) &&
            (!strncmp(name, ".debug", 6) || !strncmp(name, ".zdebug", 7) ||
             !strncmp(name, ".stab", 5) || !strcmp(name, ".gdb_index"))) {
            object->name_total -= strlen(name) + 1;
            object->contents_total -= (size_t)section->size;
            free(section->name);
            free(section->b.p);
            sections[i] = OC_UNDEF;
        } else {
            sections[i] = (uint32_t)kept;
            object->sec[kept++] = *section;
        }
    }
    size_t input_section_count = object->ns;
    object->ns = kept;
    kept = 0;
    for (size_t i = 0; i < object->ny; ++i) {
        OcSymbol symbol = object->sym[i];
        if (symbol.section < input_section_count) {
            symbol.section = sections[symbol.section];
            if (symbol.section == OC_UNDEF) {
                object->name_total -= strlen(symbol.name) + 1;
                free(symbol.name);
                symbols[i] = OC_UNDEF;
                continue;
            }
        }
        symbols[i] = (uint32_t)kept;
        object->sym[kept++] = symbol;
    }
    object->ny = kept;
    kept = 0;
    int rc = 0;
    for (size_t i = 0; i < object->nr; ++i) {
        OcReloc reloc = object->rel[i];
        reloc.section = sections[reloc.section];
        if (reloc.section == OC_UNDEF)
            continue;
        if (reloc.symbol != OC_UNDEF) {
            reloc.symbol = symbols[reloc.symbol];
            if (reloc.symbol == OC_UNDEF) {
                rc = oc_error(error, "%s references a discarded debug symbol",
                              object->sec[reloc.section].name);
                break;
            }
        }
        object->rel[kept++] = reloc;
    }
    object->nr = kept;
    free(sections);
    free(symbols);
    return rc;
}

static int allocate_common(OcObject *object, OcError *error)
{
    uint32_t common = OC_UNDEF;
    for (size_t i = 0; i < object->ny; ++i) {
        OcSymbol *symbol = &object->sym[i];
        if (symbol->section != OC_COMMON)
            continue;
        if (common == OC_UNDEF &&
            oc_section(object, "COMMON", SHT_NOBITS, SHF_ALLOC | SHF_WRITE, 1, &common, error))
            return -1;
        OcSection *section = &object->sec[common];
        uint64_t align = symbol->value;
        if (align > section->align)
            section->align = align;
        if (oc_contents(object, common, NULL, (size_t)((0 - section->size) & (align - 1)), error))
            return -1;
        symbol->section = common;
        symbol->value = section->size;
        if (oc_contents(object, common, NULL, (size_t)symbol->size, error))
            return -1;
    }
    return 0;
}

static int add_build_id(OcObject *object, uint32_t *id, OcError *error)
{
    static const struct {
        Elf64_Nhdr header;
        unsigned char name[4], descriptor[20];
    } note = {{4, 20, NT_GNU_BUILD_ID}, {'G', 'N', 'U', 0}, {0}};
    if (oc_section(object, ".note.gnu.build-id", SHT_NOTE, SHF_ALLOC, 4, id, error))
        return -1;
    return oc_contents(object, *id, &note, sizeof note, error);
}

static int write_map(const char *path, const OcKernelLayout *layout, OcError *error)
{
    OcBytes map = {0};
    int rc = -1;
    for (size_t i = 0; i < layout->section_count; ++i) {
        const OcKernelSection *out = &layout->sections[i];
        char range[80];
        int length = snprintf(range, sizeof range, " 0x%016" PRIx64 " 0x%016" PRIx64 "\n",
                              out->vma, out->section.size);
        if (oc_add(&map, out->section.name, strlen(out->section.name), error) ||
            oc_add(&map, range, (size_t)length, error))
            goto done;
    }
    rc = oc_write(path, map.p, map.n, error);
done:
    free(map.p);
    return rc;
}

static int link_kernel(const ObjChainPluginHost *host, const ObjChainLinkRequest *request,
                       ObjChainError *diagnostic)
{
    (void)host;
    OcError error = {0};
    OcObject object = {0};
    OcKernelLayout layout = {0};
    KernelLink link = {
        .entry = request->entry,
        .image = {.page_size = 4096, .build_id_input = OC_UNDEF},
        .relocatable = request->mode == OBJCHAIN_LINK_REL
    };
    int rc = -1;
    if (request->mode != OBJCHAIN_LINK_REL && request->mode != OBJCHAIN_LINK_EXEC &&
        request->mode != OBJCHAIN_LINK_STATIC) {
        oc_error(&error, "kernel links support relocatable and static ELF output");
        goto done;
    }
    if (request->option_count >= SIZE_MAX / sizeof *link.inputs ||
        request->input_count >= SIZE_MAX / sizeof *link.inputs - request->option_count) {
        oc_error(&error, "too many linker arguments");
        goto done;
    }
    link.inputs = calloc(request->option_count + request->input_count + 1, sizeof *link.inputs);
    link.roots = calloc(request->option_count + 1, sizeof *link.roots);
    if (!link.inputs || !link.roots) {
        oc_error(&error, "out of memory");
        goto done;
    }
    if (parse_link(&link, request, &error) ||
        oc_kernel_combine(&object, link.inputs, link.input_count, link.entry,
                          link.roots, link.root_count, &error))
        goto done;
    if (object.machine != EM_X86_64) {
        oc_error(&error, "kernel plugin currently supports only AMD64 ELF objects");
        goto done;
    }
    if (link.strip_debug && strip_debug(&object, &error))
        goto done;
    if (link.relocatable) {
        rc = oc_kernel_partial(request->output, &object, &error);
        goto done;
    }
    if (allocate_common(&object, &error) ||
        (link.build_id && add_build_id(&object, &link.image.build_id_input, &error)) ||
        oc_kernel_layout(&layout, &object, link.script, link.orphans, link.image.page_size, &error) ||
        oc_kernel_write(request->output, &object, &layout, link.entry, &link.image, &error) ||
        (link.map && write_map(link.map, &layout, &error)))
        goto done;
    rc = 0;

done:
    if (rc && diagnostic)
        snprintf(diagnostic->message, sizeof diagnostic->message, "%s", error.text);
    free(link.inputs);
    free(link.roots);
    oc_kernel_layout_free(&layout);
    oc_free(&object);
    return rc;
}

const ObjChainPlugin *objchain_plugin_init(void)
{
    static const ObjChainPlugin plugin = {OBJCHAIN_PLUGIN_ABI, "linux-kernel", link_kernel};
    return &plugin;
}
