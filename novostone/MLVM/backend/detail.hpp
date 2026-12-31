#ifndef MLVM_BEKERN_DETAIL_HPP
#define MLVM_BEKERN_DETAIL_HPP

#include "../catalog.h"
#include "../ir/compiler_detail.hpp"

namespace mlvm::bekern::detail {

using ilkern::detail::Value;
using ilkern::detail::array;
using ilkern::detail::boolean;
using ilkern::detail::clone;
using ilkern::detail::data;
using ilkern::detail::get;
using ilkern::detail::integer;
using ilkern::detail::items;
using ilkern::detail::object;
using ilkern::detail::owned;
using ilkern::detail::push;
using ilkern::detail::put;
using ilkern::detail::string;
using ilkern::detail::text;

using Executor = Value(std::string_view, std::string_view,
                       const mlvm_k_value *, const mlvm_k_value *);
Executor architecture;
Executor binary_formats;
Executor codegen;
Executor isel;
Executor layout;
Executor peephole;
Executor regalloc;
Executor schedule;

Value execute(const mlvm_catalog_entry &, std::string_view,
              const mlvm_k_value *, const mlvm_k_value *);

} // namespace mlvm::bekern::detail

#endif
