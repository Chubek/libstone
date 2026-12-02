#pragma once

#include <dynamo/ssa.hpp>

#include <json/json.h>

namespace dynamo::detail {

Json::Value encode_ssa_program(const SsaProgram &program);

} // namespace dynamo::detail
