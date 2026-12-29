#include "SDK/HenpeckPlugin.h"
#include <string.h>
static int invoke(void *context, const henpeck_plugin_request_v1 *r, henpeck_plugin_emit_v1 emit, void *sink) {
    (void)context;
    if (!r || r->abi_version != HENPECK_PLUGIN_ABI || r->struct_size < sizeof(*r) || !emit) return HENPECK_PLUGIN_ERROR;
    if (r->role != HENPECK_PLUGIN_FILTER) return HENPECK_PLUGIN_NO_RESULT;
    if (r->goal.size < 5 || memcmp(r->goal.data, "HPG1;", 5) != 0) return HENPECK_PLUGIN_ERROR;
    return emit(sink, r->presentation.data, r->presentation.size);
}
static const henpeck_plugin_v1 descriptor = {
    HENPECK_PLUGIN_ABI, sizeof(henpeck_plugin_v1), HENPECK_PLUGIN_FILTER, "native.echo", 0, invoke};
const henpeck_plugin_v1 *henpeck_get_plugin_v1(void) { return &descriptor; }
