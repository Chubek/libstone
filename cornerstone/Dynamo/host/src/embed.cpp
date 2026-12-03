#include <dynamo/embed.h>
#include <dynamo/ssa.hpp>

#include <algorithm>
#include <cstring>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string_view>

struct dynamo_model_v1 {
    dynamo::Model value;
};

namespace {
bool valid_error(char *p, size_t n) { return (p && n) || (!p && !n); }
void message(char *p, size_t n, const char *text) noexcept {
    if (!p || !n) return;
    size_t len = std::min(n - 1, std::strlen(text));
    std::memcpy(p, text, len);
    p[len] = '\0';
}
}

extern "C" {
uint32_t dynamo_embed_abi_version_v1(void) { return DYNAMO_EMBED_ABI_VERSION; }

dynamo_status_v1 dynamo_model_build_v1(const char *name, const char *kind,
    const char *path, const char *text, const dynamo_facet_source_v1 *facets,
    size_t count, dynamo_model_v1 **out, char *error, size_t cap) {
    if (out) *out = nullptr;
    if (!valid_error(error, cap)) return DYNAMO_INVALID_ARGUMENT_V1;
    message(error, cap, "");
    if (!out || !name || !kind || !path || !text || (!facets && count)) {
        message(error, cap, "invalid argument");
        return DYNAMO_INVALID_ARGUMENT_V1;
    }
    try {
        dynamo::Project project{name, kind, {path, text}, {}};
        for (size_t i = 0; i < count; ++i) {
            if (!facets[i].kind || !facets[i].path || !facets[i].text) {
                message(error, cap, "invalid facet source");
                return DYNAMO_INVALID_ARGUMENT_V1;
            }
            project.facets.push_back({facets[i].kind, {facets[i].path, facets[i].text}});
        }
        *out = new dynamo_model_v1{dynamo::build(project)};
        return DYNAMO_OK_V1;
    } catch (const std::bad_alloc &) {
        message(error, cap, "allocation failed");
        return DYNAMO_INTERNAL_ERROR_V1;
    } catch (const std::exception &e) {
        message(error, cap, e.what());
        return DYNAMO_INVALID_SOURCE_V1;
    } catch (...) {
        message(error, cap, "internal error");
        return DYNAMO_INTERNAL_ERROR_V1;
    }
}
void dynamo_model_destroy_v1(dynamo_model_v1 *model) { delete model; }
dynamo_status_v1 dynamo_model_name_v1(const dynamo_model_v1 *m, const char **out) {
    if (out) *out = nullptr;
    if (!m || !out) return DYNAMO_INVALID_ARGUMENT_V1;
    *out = m->value.name().c_str();
    return DYNAMO_OK_V1;
}
dynamo_status_v1 dynamo_model_operation_count_v1(const dynamo_model_v1 *m, size_t *out) {
    if (out) *out = 0;
    if (!m || !out) return DYNAMO_INVALID_ARGUMENT_V1;
    *out = m->value.operation_count();
    return DYNAMO_OK_V1;
}
dynamo_status_v1 dynamo_model_operation_name_v1(const dynamo_model_v1 *m, size_t i,
                                                 const char **out) {
    if (out) *out = nullptr;
    if (!m || !out) return DYNAMO_INVALID_ARGUMENT_V1;
    if (i >= m->value.operation_count()) return DYNAMO_OUT_OF_RANGE_V1;
    *out = m->value.operations()[i].name.c_str();
    return DYNAMO_OK_V1;
}
dynamo_status_v1 dynamo_model_verify_ssa_v1(const dynamo_model_v1 *m,
    const char *json, size_t size, size_t *count, char *error, size_t cap) {
    if (count) *count = 0;
    if (!valid_error(error, cap)) return DYNAMO_INVALID_ARGUMENT_V1;
    message(error, cap, "");
    if (!m || !json || !count) {
        message(error, cap, "invalid argument");
        return DYNAMO_INVALID_ARGUMENT_V1;
    }
    try {
        auto program = dynamo::parse_ssa_program(std::string_view(json, size));
        auto diagnostics = dynamo::verify_ssa_program(m->value, program);
        *count = diagnostics.size();
        if (!diagnostics.empty()) {
            message(error, cap, diagnostics.front().message.c_str());
            return DYNAMO_INVALID_PROGRAM_V1;
        }
        return DYNAMO_OK_V1;
    } catch (const std::bad_alloc &) {
        message(error, cap, "allocation failed");
        return DYNAMO_INTERNAL_ERROR_V1;
    } catch (const std::invalid_argument &e) {
        message(error, cap, e.what());
        return DYNAMO_INVALID_PROGRAM_V1;
    } catch (...) {
        message(error, cap, "internal error");
        return DYNAMO_INTERNAL_ERROR_V1;
    }
}
}
