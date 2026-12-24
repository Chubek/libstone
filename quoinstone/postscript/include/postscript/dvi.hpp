#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::postscript {

struct DviOptions {
    std::vector<std::filesystem::path> metrics;
    std::vector<std::filesystem::path> outlines;
    std::size_t max_pages = 1024;
};

struct DviOutput {
    std::string bytes;
    std::size_t pages = 0;
};

std::filesystem::path bundled_texlib();
// TeX DVI (ID 2) with TFM metrics and matching Type 1 outlines.
DviOutput dvi_to_pdf(std::string_view input, const DviOptions& = {});
DviOutput dvi_to_postscript(std::string_view input, const DviOptions& = {});

}
