#include <quoinstone/tex_c.h>
#include <quoinstone/tex.hpp>

#include <memory>
#include <new>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

struct quointex_v1_engine {
    quoinstone::tex::Engine engine = quoinstone::tex::make_engine();
};

struct quointex_v1_result {
    quoinstone::tex::Result result;
};

struct quointex_v1_options {
    quoinstone::tex::Options options;
    std::string filename;
};

namespace {
bool set_format(quoinstone::tex::Options& options, quointex_v1_format format) {
    using F = quoinstone::tex::Format;
    switch (format) {
    case QUOINTEX_V1_PDF: options.format = F::pdf; break;
    case QUOINTEX_V1_HTML: options.format = F::html; break;
    case QUOINTEX_V1_XHTML: options.format = F::xhtml; break;
    case QUOINTEX_V1_EPUB: options.format = F::epub; break;
    case QUOINTEX_V1_POSTSCRIPT: options.format = F::postscript; break;
    case QUOINTEX_V1_MARKDOWN: options.format = F::markdown; break;
    case QUOINTEX_V1_TEXT: options.format = F::text; break;
    case QUOINTEX_V1_DOCIR: options.format = F::docir; break;
    case QUOINTEX_V1_MATHML: options.format = F::mathml; break;
    case QUOINTEX_V1_DVI: options.format = F::dvi; break;
    default: return false;
    }
    return true;
}

quointex_v1_status compile_impl(quointex_v1_engine *engine, const void *source,
    size_t length, const quoinstone::tex::Options& options,
    const std::string& filename, quointex_v1_result **out) {
    auto result = std::make_unique<quointex_v1_result>();
    const char *data = source ? static_cast<const char *>(source) : "";
    result->result = engine->engine.compile(std::string_view(data, length), options, filename);
    auto status = result->result ? QUOINTEX_V1_OK : QUOINTEX_V1_COMPILE_ERROR;
    *out = result.release();
    return status;
}
}

extern "C" {
uint32_t quointex_v1_abi_version(void) { return QUOINSTONE_TEX_C_ABI_VERSION; }

quointex_v1_status quointex_v1_engine_create(quointex_v1_engine **out) {
    if (!out) return QUOINTEX_V1_INVALID_ARGUMENT;
    *out = nullptr;
    try {
        *out = new quointex_v1_engine;
        return QUOINTEX_V1_OK;
    } catch (const std::bad_alloc&) {
        return QUOINTEX_V1_OUT_OF_MEMORY;
    } catch (...) {
        return QUOINTEX_V1_INTERNAL_ERROR;
    }
}

void quointex_v1_engine_destroy(quointex_v1_engine *engine) { delete engine; }

int quointex_v1_format_supported(quointex_v1_format format) {
    return format >= QUOINTEX_V1_PDF && format <= QUOINTEX_V1_DVI;
}

const char *quointex_v1_status_string(quointex_v1_status status) {
    switch (status) {
    case QUOINTEX_V1_OK: return "success";
    case QUOINTEX_V1_INVALID_ARGUMENT: return "invalid argument";
    case QUOINTEX_V1_COMPILE_ERROR: return "compile error";
    case QUOINTEX_V1_OUT_OF_MEMORY: return "out of memory";
    case QUOINTEX_V1_INTERNAL_ERROR: return "internal error";
    default: return "unknown status";
    }
}

quointex_v1_status quointex_v1_options_create(quointex_v1_options **out) {
    if (!out) return QUOINTEX_V1_INVALID_ARGUMENT;
    *out = nullptr;
    try {
        *out = new quointex_v1_options;
        return QUOINTEX_V1_OK;
    } catch (const std::bad_alloc&) {
        return QUOINTEX_V1_OUT_OF_MEMORY;
    } catch (...) {
        return QUOINTEX_V1_INTERNAL_ERROR;
    }
}

void quointex_v1_options_destroy(quointex_v1_options *options) { delete options; }

quointex_v1_status quointex_v1_options_set_format(quointex_v1_options *options,
    quointex_v1_format format) {
    if (!options || !set_format(options->options, format)) return QUOINTEX_V1_INVALID_ARGUMENT;
    return QUOINTEX_V1_OK;
}

quointex_v1_status quointex_v1_options_set_language(quointex_v1_options *options,
    const char *language) {
    if (!options || !language) return QUOINTEX_V1_INVALID_ARGUMENT;
    try {
        std::string value(language);
        options->options.language.swap(value);
        return QUOINTEX_V1_OK;
    } catch (const std::bad_alloc&) {
        return QUOINTEX_V1_OUT_OF_MEMORY;
    } catch (...) {
        return QUOINTEX_V1_INTERNAL_ERROR;
    }
}

quointex_v1_status quointex_v1_options_set_filename(quointex_v1_options *options,
    const char *filename) {
    if (!options || !filename) return QUOINTEX_V1_INVALID_ARGUMENT;
    try {
        std::string value(filename);
        options->filename.swap(value);
        return QUOINTEX_V1_OK;
    } catch (const std::bad_alloc&) {
        return QUOINTEX_V1_OUT_OF_MEMORY;
    } catch (...) {
        return QUOINTEX_V1_INTERNAL_ERROR;
    }
}

quointex_v1_status quointex_v1_options_set_geometry(quointex_v1_options *options,
    double width, double height, double margin, double font_size) {
    if (!options || !std::isfinite(width) || !std::isfinite(height) ||
        !std::isfinite(margin) || !std::isfinite(font_size) ||
        width <= 0 || height <= 0 || margin < 0 || font_size <= 0 ||
        margin >= width / 2 || margin >= height / 2)
        return QUOINTEX_V1_INVALID_ARGUMENT;
    auto& o = options->options;
    o.page_width = width; o.page_height = height; o.margin = margin; o.font_size = font_size;
    o.use_document_geometry = false; o.use_document_font_size = false;
    return QUOINTEX_V1_OK;
}

quointex_v1_status quointex_v1_options_set_max_pages(quointex_v1_options *options,
    size_t max_pages) {
    if (!options || !max_pages) return QUOINTEX_V1_INVALID_ARGUMENT;
    options->options.max_pages = max_pages;
    return QUOINTEX_V1_OK;
}

quointex_v1_status quointex_v1_options_set_semantic(quointex_v1_options *options, int enabled) {
    if (!options) return QUOINTEX_V1_INVALID_ARGUMENT;
    options->options.semantic = enabled != 0;
    return QUOINTEX_V1_OK;
}

quointex_v1_status quointex_v1_compile_with_options(quointex_v1_engine *engine,
    const void *source, size_t length, const quointex_v1_options *options,
    quointex_v1_result **out) {
    if (!out) return QUOINTEX_V1_INVALID_ARGUMENT;
    *out = nullptr;
    if (!engine || !options || (!source && length)) return QUOINTEX_V1_INVALID_ARGUMENT;
    try {
        return compile_impl(engine, source, length, options->options, options->filename, out);
    } catch (const std::bad_alloc&) {
        return QUOINTEX_V1_OUT_OF_MEMORY;
    } catch (...) {
        return QUOINTEX_V1_INTERNAL_ERROR;
    }
}

quointex_v1_status quointex_v1_compile(quointex_v1_engine *engine,
    const void *source, size_t length, quointex_v1_format format,
    quointex_v1_result **out) {
    if (!out) return QUOINTEX_V1_INVALID_ARGUMENT;
    *out = nullptr;
    if (!engine || (!source && length)) return QUOINTEX_V1_INVALID_ARGUMENT;
    try {
        if (!quointex_v1_format_supported(format)) return QUOINTEX_V1_INVALID_ARGUMENT;
        quoinstone::tex::Options options;
        set_format(options, format);
        return compile_impl(engine, source, length, options, {}, out);
    } catch (const std::bad_alloc&) {
        return QUOINTEX_V1_OUT_OF_MEMORY;
    } catch (...) {
        return QUOINTEX_V1_INTERNAL_ERROR;
    }
}

const void *quointex_v1_result_bytes(const quointex_v1_result *result) {
    return result ? result->result.bytes.data() : nullptr;
}
size_t quointex_v1_result_size(const quointex_v1_result *result) {
    return result ? result->result.bytes.size() : 0;
}
const char *quointex_v1_result_error(const quointex_v1_result *result) {
    return result ? result->result.error.c_str() : nullptr;
}
size_t quointex_v1_result_pages(const quointex_v1_result *result) {
    return result ? result->result.pages : 0;
}
void quointex_v1_result_destroy(quointex_v1_result *result) { delete result; }
}
