#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"

#include <dlfcn.h>
#include <errno.h>
#include "neotmg_plugin.h"

struct native_handle {
    void *library;
    const struct neotmg_plugin *plugin;
    void (*finalize)(void *context);
};

struct native_buffer {
    char *data;
    size_t size;
    size_t capacity;
};

struct native_run {
    const struct neotmg_plugin *plugin;
    void *scratch;
    struct native_buffer output;
    struct native_buffer error;
    int buffer_failed;
    int limit_failed;
    size_t max_bytes;
};

static const char *const role_names[] = {
    NULL, "parser", "action", "pass", "selector",
    "frontend", "validator", "generator", "sink"
};

static int
free_handle(pTHX_ SV *sv, MAGIC *magic)
{
    struct native_handle *handle = (struct native_handle *)magic->mg_ptr;

    PERL_UNUSED_ARG(sv);
    magic->mg_ptr = NULL;
    if (handle) {
        if (handle->finalize)
            handle->finalize(handle->plugin->context);
        if (handle->library)
            dlclose(handle->library);
        Safefree(handle);
    }
    return 0;
}

#ifdef USE_ITHREADS
static int
dup_handle(pTHX_ MAGIC *magic, CLONE_PARAMS *params)
{
    PERL_UNUSED_ARG(params);
    /* A cloned Perl value cannot take ownership of the original library. */
    magic->mg_ptr = NULL;
    return 0;
}
#endif

static const MGVTBL handle_vtable = {
    .svt_free = free_handle,
#ifdef USE_ITHREADS
    .svt_dup = dup_handle,
#endif
};

static struct native_handle *
get_handle(pTHX_ SV *self)
{
    MAGIC *magic;

    if (SvROK(self) && SvMAGICAL(SvRV(self))) {
        magic = mg_findext(SvRV(self), PERL_MAGIC_ext, &handle_vtable);
        if (magic && magic->mg_ptr)
            return (struct native_handle *)magic->mg_ptr;
    }
    croak("Invalid NeoTMG native handle (open it in this interpreter)");
}

static int
valid_role(uint32_t role)
{
    return role > 0 && role < sizeof(role_names) / sizeof(role_names[0]);
}

static const char *
validate_plugin(const struct neotmg_plugin *plugin, uint32_t version)
{
    size_t i, j;
    const struct neotmg_entry *entry, *earlier;

    if (!plugin)
        return "plugin returned no descriptor";
    if (plugin->abi_version != version)
        return "unsupported native plugin ABI version";
    if (plugin->struct_size < (version == NEOTMG_ABI_VERSION_V2 ?
                               sizeof(struct neotmg_plugin_v2_descriptor) : sizeof(*plugin)))
        return "truncated native plugin descriptor";
    if (!!plugin->allocate != !!plugin->release)
        return "native plugin must provide both allocator hooks or neither";
    if (plugin->entry_count > 4096)
        return "native plugin entry count exceeds host limit";
    if (plugin->entry_count && !plugin->entries)
        return "native plugin has no entry table";
    for (i = 0; i < plugin->entry_count; ++i) {
        entry = &plugin->entries[i];
        if (!valid_role(entry->role) ||
                (version == NEOTMG_ABI_VERSION && entry->role > NEOTMG_ROLE_SELECTOR) ||
                !entry->name || !*entry->name
                || !entry->transform)
            return "invalid native plugin entry";
        for (j = 0; j < i; ++j) {
            earlier = &plugin->entries[j];
            if (entry->role == earlier->role && !strcmp(entry->name, earlier->name))
                return "duplicate native plugin role/name";
        }
    }
    return NULL;
}

static struct neotmg_bytes
byte_view(pTHX_ SV *value)
{
    struct neotmg_bytes bytes = { NULL, 0 };
    SV *copy = sv_2mortal(newSVsv(value));
    STRLEN size;

    if (SvOK(copy)) {
        bytes.data = SvPVbyte(copy, size);
        bytes.size = size;
    }
    return bytes;
}

static const struct neotmg_entry *
find_entry(const struct neotmg_plugin *plugin, struct neotmg_bytes role,
           struct neotmg_bytes name)
{
    size_t i;
    const struct neotmg_entry *entry;
    const char *role_name;

    if (!role.size || !name.size)
        return NULL;
    for (i = 0; i < plugin->entry_count; ++i) {
        entry = &plugin->entries[i];
        role_name = role_names[entry->role];
        if (strlen(role_name) == role.size && !memcmp(role_name, role.data, role.size)
                && strlen(entry->name) == name.size
                && !memcmp(entry->name, name.data, name.size))
            return entry;
    }
    return NULL;
}

static void *
allocate(const struct neotmg_plugin *plugin, size_t size)
{
    return plugin->allocate ? plugin->allocate(plugin->context, size) : malloc(size);
}

static void
release(const struct neotmg_plugin *plugin, void *memory)
{
    if (memory) {
        if (plugin->release)
            plugin->release(plugin->context, memory);
        else
            free(memory);
    }
}

static void
free_run(pTHX_ void *context)
{
    struct native_run *run = context;

    release(run->plugin, run->error.data);
    release(run->plugin, run->output.data);
    release(run->plugin, run->scratch);
    Safefree(run);
}

static const char *
stage_input(struct native_run *run, struct neotmg_call *call)
{
    struct neotmg_bytes *inputs[] = { &call->data, &call->arg, &call->kind };
    size_t i, size, total = 0;
    char *next;

    for (i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        if (!inputs[i]->data)
            continue;
        size = inputs[i]->size ? inputs[i]->size : 1;
        if (size > SIZE_MAX - total)
            return "native input is too large";
        total += size;
    }
    /* Allocator contract requires nonzero size (all inputs may be empty). */
    if (total > run->max_bytes)
        return "native plugin input exceeds host byte limit";
    run->scratch = allocate(run->plugin, total ? total : 1);
    if (!run->scratch)
        return "native plugin allocator failed for input scratch";
    next = run->scratch;
    for (i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        if (!inputs[i]->data)
            continue;
        if (inputs[i]->size)
            memcpy(next, inputs[i]->data, inputs[i]->size);
        inputs[i]->data = next;
        next += inputs[i]->size ? inputs[i]->size : 1;
    }
    return NULL;
}

static int
append_buffer(struct native_run *run, struct native_buffer *buffer,
              const void *data, size_t size)
{
    size_t required, capacity;
    char *grown;

    if (!size)
        return NEOTMG_OK;
    if (size > run->max_bytes - buffer->size) {
        run->limit_failed = 1;
        return NEOTMG_ERROR;
    }
    if (!data || size > SIZE_MAX - buffer->size) {
        run->buffer_failed = 1;
        return NEOTMG_ERROR;
    }
    required = buffer->size + size;
    if (required > buffer->capacity) {
        capacity = required;
        if (buffer->capacity <= SIZE_MAX / 2 && capacity < buffer->capacity * 2)
            capacity = buffer->capacity * 2;
        if (capacity > run->max_bytes)
            capacity = run->max_bytes;
        grown = allocate(run->plugin, capacity);
        if (!grown) {
            run->buffer_failed = 1;
            return NEOTMG_ERROR;
        }
        if (buffer->size)
            memcpy(grown, buffer->data, buffer->size);
        release(run->plugin, buffer->data);
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->size, data, size);
    buffer->size = required;
    return NEOTMG_OK;
}

static int
write_output(void *context, const void *data, size_t size)
{
    struct native_run *run = context;

    return append_buffer(run, &run->output, data, size);
}

static int
write_error(void *context, const void *data, size_t size)
{
    struct native_run *run = context;

    return append_buffer(run, &run->error, data, size);
}

MODULE = NeoTMG::Native  PACKAGE = NeoTMG::Native
PROTOTYPES: DISABLE

SV *
_open(path)
    SV *path
  PREINIT:
    struct native_handle *handle;
    struct neotmg_bytes path_bytes;
    const char *filename;
    const char *error;
    neotmg_plugin_query query;
    neotmg_plugin_v2_query query_v2;
    const struct neotmg_plugin_v2_descriptor *descriptor_v2;
    void *symbol;
    SV *referent;
    SV *object;
    MAGIC *magic;
  CODE:
    path_bytes = byte_view(aTHX_ path);
    filename = path_bytes.data;
    if (!path_bytes.size || memchr(filename, '\0', path_bytes.size))
        croak("Invalid NeoTMG native plugin path");
    referent = newSV(0);
    object = sv_2mortal(newRV_noinc(referent));
    magic = sv_magicext(referent, NULL, PERL_MAGIC_ext, &handle_vtable, NULL, 0);
    magic->mg_len = -1;
#ifdef USE_ITHREADS
    magic->mg_flags |= MGf_DUP;
#endif
    Newxz(handle, 1, struct native_handle);
    magic->mg_ptr = (char *)handle;
    handle->library = dlopen(filename, RTLD_NOW | RTLD_LOCAL);
    if (!handle->library)
        croak("%s: %s", filename, dlerror());
    dlerror();
    symbol = dlsym(handle->library, NEOTMG_PLUGIN_SYMBOL_V2);
    error = dlerror();
    if (!error && symbol) {
        query_v2 = (neotmg_plugin_v2_query)symbol;
        descriptor_v2 = query_v2();
        handle->plugin = descriptor_v2 ? &descriptor_v2->base : NULL;
        error = validate_plugin(handle->plugin, NEOTMG_ABI_VERSION_V2);
        if (error)
            croak("%s: %s", filename, error);
        if (descriptor_v2->initialize &&
                descriptor_v2->initialize(handle->plugin->context) != NEOTMG_OK)
            croak("%s: native plugin initialization failed", filename);
        handle->finalize = descriptor_v2->finalize;
    } else {
        dlerror();
        symbol = dlsym(handle->library, NEOTMG_PLUGIN_SYMBOL);
        error = dlerror();
        if (error || !symbol)
            croak("%s: missing %s or %s: %s", filename, NEOTMG_PLUGIN_SYMBOL,
                  NEOTMG_PLUGIN_SYMBOL_V2, error ? error : "null symbol");
        query = (neotmg_plugin_query)symbol;
        handle->plugin = query();
        error = validate_plugin(handle->plugin, NEOTMG_ABI_VERSION);
        if (error)
            croak("%s: %s", filename, error);
    }
    sv_bless(object, gv_stashpv("NeoTMG::Native::Handle", GV_ADD));
    RETVAL = newSVsv(object);
  OUTPUT:
    RETVAL

MODULE = NeoTMG::Native  PACKAGE = NeoTMG::Native::Handle

UV
abi_version(self)
    SV *self
  CODE:
    RETVAL = get_handle(aTHX_ self)->plugin->abi_version;
  OUTPUT:
    RETVAL

bool
has(self, role, name)
    SV *self
    SV *role
    SV *name
  PREINIT:
    struct native_handle *handle;
    struct neotmg_bytes role_bytes, name_bytes;
  CODE:
    handle = get_handle(aTHX_ sv_2mortal(newSVsv(self)));
    role_bytes = byte_view(aTHX_ role);
    name_bytes = byte_view(aTHX_ name);
    RETVAL = find_entry(handle->plugin, role_bytes, name_bytes) != NULL;
  OUTPUT:
    RETVAL

SV *
entries(self)
    SV *self
  PREINIT:
    const struct neotmg_plugin *plugin;
    const struct neotmg_entry *entry;
    AV *entries, *pair;
    size_t i;
  CODE:
    plugin = get_handle(aTHX_ self)->plugin;
    entries = newAV();
    RETVAL = newRV_noinc((SV *)entries);
    for (i = 0; i < plugin->entry_count; ++i) {
        entry = &plugin->entries[i];
        pair = newAV();
        av_push(entries, newRV_noinc((SV *)pair));
        av_push(pair, newSVpv(role_names[entry->role], 0));
        av_push(pair, newSVpv(entry->name, 0));
    }
  OUTPUT:
    RETVAL

SV *
run(self, role, name, data, arg = &PL_sv_undef, kind = &PL_sv_undef)
    SV *self
    SV *role
    SV *name
    SV *data
    SV *arg
    SV *kind
  PREINIT:
    const struct neotmg_plugin *plugin;
    const struct neotmg_entry *entry;
    struct neotmg_bytes role_bytes, name_bytes;
    struct native_run *run;
    struct neotmg_call call;
    const char *error;
    int status;
    const char *limit_text, *digit;
    char *end;
    unsigned long long parsed_limit;
  CODE:
    plugin = get_handle(aTHX_ sv_2mortal(newSVsv(self)))->plugin;
    role_bytes = byte_view(aTHX_ role);
    name_bytes = byte_view(aTHX_ name);
    entry = find_entry(plugin, role_bytes, name_bytes);
    if (!entry)
        croak("Unknown NeoTMG native role/name");
    call.data = byte_view(aTHX_ data);
    call.arg = byte_view(aTHX_ arg);
    call.kind = byte_view(aTHX_ kind);
    if (!call.data.data)
        croak("NeoTMG native data must be defined");

    ENTER;
    SAVETMPS;
    Newxz(run, 1, struct native_run);
    run->plugin = plugin;
    SAVEDESTRUCTOR_X(free_run, run);
    run->max_bytes = 64u * 1024u * 1024u;
    limit_text = getenv("NEOTMG_MAX_NATIVE_BYTES");
    if (limit_text) {
        for (digit = limit_text; *digit; ++digit)
            if (*digit < '0' || *digit > '9')
                croak("NEOTMG_MAX_NATIVE_BYTES must be a positive integer");
        errno = 0;
        parsed_limit = strtoull(limit_text, &end, 10);
        if (errno || end == limit_text || *end || !parsed_limit || parsed_limit > SIZE_MAX)
            croak("NEOTMG_MAX_NATIVE_BYTES must be a positive integer");
        run->max_bytes = (size_t)parsed_limit;
    }
    error = stage_input(run, &call);
    if (error)
        croak("%s", error);
    call.host_context = run;
    call.write = write_output;
    call.error = write_error;
    status = entry->transform(plugin->context, &call);

    if (run->limit_failed)
        croak("NeoTMG native plugin result or diagnostic exceeds host byte limit");
    if (run->buffer_failed)
        croak("NeoTMG native plugin could not store result or diagnostic bytes");
    if (status != NEOTMG_OK) {
        if (run->error.size)
            croak_sv(sv_2mortal(newSVpvn(run->error.data, run->error.size)));
        croak("NeoTMG native %s '%s' failed (status %d)",
              role_names[entry->role], entry->name, status);
    }
    RETVAL = newSVpvn(run->output.data ? run->output.data : "", run->output.size);
    FREETMPS;
    LEAVE;
  OUTPUT:
    RETVAL
