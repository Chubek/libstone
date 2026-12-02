#ifndef DYNAMO_EMIT_C11_HPP
#define DYNAMO_EMIT_C11_HPP

#include <string>

namespace dynamo {

struct IrModel;

// Emit a standalone C11 operation metadata header. The caller owns file I/O;
// this does not implement any project-authored [abi].header declarations.
std::string emit_c11(const IrModel &model);

} // namespace dynamo

#endif
