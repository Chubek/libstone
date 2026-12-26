#pragma once
#include <quoinstone/document.hpp>
namespace quoinstone::document::detail {
// Resolve shared cross-reference/index facilities into existing DocumentIR.
// No legacy parser, typesetter, file I/O, or independent output engine.
void resolve_extensions(Document&);
}
