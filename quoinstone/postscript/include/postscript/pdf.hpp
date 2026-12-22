#pragma once

#include <postscript/output.hpp>

namespace quoinstone::postscript {

/// Render recorded vector pages as a complete PDF 1.4 document.
/// Throws std::invalid_argument for empty input or unsupported rendering
/// features, std::length_error for size limits, or std::bad_alloc.
std::string encode_pdf(const std::vector<RecordedPage>& pages);

} // namespace quoinstone::postscript
