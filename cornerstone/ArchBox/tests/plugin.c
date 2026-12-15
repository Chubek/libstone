#include "archbox/plugin.h"

#include <stdio.h>

int archbox_test_plugin_anchor(void)
{
    return ARCHBOX_PLUGIN_ERROR;
}

int32_t archbox_plugin_configure_v1(const archbox_plugin_api_v1 *api, char *diagnostic,
                                    size_t capacity)
{
    if (api->abi_version == ARCHBOX_PLUGIN_ABI_VERSION && api->size >= sizeof(*api))
        snprintf(diagnostic, capacity, "test plugin entry reached");
    return archbox_test_plugin_anchor();
}
