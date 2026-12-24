#pragma once

#include "portable/hedley.h"
#include "ayda/project.hpp"
#include "batteries/registry.hpp"
#include "parser/pegtl_parser.hpp"
#include "static_tree/ast.hpp"
#include "runtime/vm.hpp"
#include "codegen/xbyak_engine.hpp"
#include "papermoon/pass_manager.hpp"
#include "papermoon/semantic_analysis.hpp"
#include "interop/ffi.hpp"
#include "interop/mil.hpp"
#include "interop/scheme.hpp"

namespace moonpie {

HEDLEY_PUBLIC
void init();

HEDLEY_PUBLIC
void shutdown();

} // namespace moonpie
