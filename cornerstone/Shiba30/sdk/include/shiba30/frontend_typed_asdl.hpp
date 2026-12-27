#ifndef SHIBA30_FRONTEND_TYPED_ASDL_HPP
#define SHIBA30_FRONTEND_TYPED_ASDL_HPP
#include <shiba30/frontend_providers.hpp>
namespace shiba30::frontend {
/* Each old_id is the originating prepared AST node, including original field
   wrappers or primitive leaves when retained. It is an old arena identity,
   NOT a physical file offset. The destination node may have widened spans
   enclosing relocated children; origin identities remain available here. */
struct asdl_origin {
    sh_id new_id, old_id;
};
struct asdl_typed_options {
    std::string executable, schema_path, root_type, script, stdlib;
    provider_limits limits{};
    /* Called synchronously after a successfully published replacement tree.
       Use a separate capture per translation or synchronize externally. */
    std::function<void(const std::vector<asdl_origin>&)> on_transformed;
};
/* script is trusted Lua source returning {model=TypedAST.Model(...),
   transform=function(root, checked) ... end}. Run the actual ASDL
   runtime via a bounded external process. A self-contained, unrefined
   ASDL schema describes the native wrapper-based AST representation.
   The model publishes semantic type spellings for all structural nodes
   and has no implicit C semantics. Both APIs reject --no-scripts.
   Retain the installers, as with other provider factories. */
provider_install asdl_typed_model(std::string name, asdl_typed_options options);
/* Run a type-preserving ASDL transform with fresh checks on its result.
   SH_TRANSFORM and SH_DESUGAR are supported. The CST remains unchanged;
   the caller's semantic model is re-run by the frontend when enabled. */
provider_install asdl_transform(asdl_typed_options options, sh_phase phase=SH_TRANSFORM);
}
#endif
