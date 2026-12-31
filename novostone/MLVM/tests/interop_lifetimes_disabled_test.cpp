#include "../interop/lifetimes.h"
#include "../ir/compiler_detail.hpp"

#include <iostream>

int main()
{
    using namespace mlvm::ilkern::detail;
    auto *context = mlvm_interop_context_create(2);
    if (!context)
        return 1;
    auto authorization = owned(mlvm_interop_authorize_plugin(context, "/trusted/plugin.so", nullptr, nullptr));
    auto payload = object();
    put(payload.get(), "name", string("plugin"));
    auto options = object();
    put(options.get(), "operation", string("load_plugin"));
    auto result = owned(mlvm_interop_run(context, "langsys.interop.plugin_boundary", payload.get(), options.get()));
    const auto authorization_diagnostics = items(get(authorization.get(), "diagnostics"));
    const auto diagnostics = items(get(get(result.get(), "result"), "diagnostics"));
    const bool pass = text(get(authorization.get(), "status")) == "error" &&
        authorization_diagnostics.size() == 1 &&
        text(get(authorization_diagnostics.front(), "code")) == "unimplemented-operation" &&
        text(get(get(result.get(), "result"), "status")) == "error" && diagnostics.size() == 1 &&
        text(get(diagnostics.front(), "code")) == "unimplemented-operation" &&
        mlvm_interop_context_destroy(context) == MLVM_INTEROP_LIFETIME_OK;
    if (!pass)
        std::cerr << "disabled plugin provider failed to report unavailable\n";
    return pass ? 0 : 1;
}
