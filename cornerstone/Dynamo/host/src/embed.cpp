#include <dynamo/embed.h>
#include <dynamo/bundle.hpp>
#include <dynamo/ccamr_profile.hpp>
#include <dynamo/ir_gen.hpp>
#include <dynamo/semantic_ext.hpp>
#include <dynamo/ssa.hpp>

#include "json_integer.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string_view>

struct dynamo_model_v1 {
    dynamo::Model value;
};
struct dynamo_model_v2 {
    dynamo::sem::SemanticModel value;
};
struct dynamo_artifact_v2 {
    std::string bytes;
};

namespace {
namespace sem = dynamo::sem;
namespace bundle = sem::a10::bundle;

bool valid_error(char *p, size_t n) { return (p && n) || (!p && !n); }
void message(char *p, size_t n, const char *text) noexcept {
    if (!p || !n) return;
    size_t len = std::min(n - 1, std::strlen(text));
    std::memcpy(p, text, len);
    p[len] = '\0';
}

template <typename F>
dynamo_status_v2 embed_call(char *error, size_t cap, F &&run) noexcept {
    if (!valid_error(error, cap)) return DYNAMO_INVALID_ARGUMENT_V2;
    message(error, cap, "");
    try {
        return run();
    } catch (const std::bad_alloc &) {
        message(error, cap, "allocation failed");
    } catch (const std::exception &e) {
        message(error, cap, e.what());
    } catch (...) {
        message(error, cap, "internal error");
    }
    return DYNAMO_INTERNAL_ERROR_V2;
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

uint32_t dynamo_embed_abi_version_v2(void) { return DYNAMO_EMBED_ABI_VERSION_V2; }

dynamo_status_v2 dynamo_model_load_v2(const char *json, size_t size,
    dynamo_model_v2 **out, char *error, size_t cap) {
    if (out) *out = nullptr;
    return embed_call(error, cap, [&]() -> dynamo_status_v2 {
        if (!json || !out) {
            message(error, cap, "invalid argument");
            return DYNAMO_INVALID_ARGUMENT_V2;
        }
        const auto text = std::string_view(json, size);
        const sem::Budget budget;
        if (size > budget.max_nodes) {
            message(error, cap, "model byte budget exhausted");
            return DYNAMO_BUDGET_EXHAUSTED_V2;
        }
        Json::Value root;
        try {
            root = dynamo::detail::json_document(text, "canonical model");
            if (!root["operations"].isArray()) {
                message(error, cap, "missing operations array");
                return DYNAMO_INVALID_SOURCE_V2;
            }
            for (const auto &op : root["operations"]) {
                if (!op.isObject() || !op["semantics"].isString()) {
                    message(error, cap, "missing operation semantics");
                    return DYNAMO_INVALID_SOURCE_V2;
                }
                const auto source = op["semantics"].asString();
                auto tree = sem::a02::detail::SexpReader(source, budget.max_depth,
                                                        budget.max_nodes).parse();
                auto checked = sem::a02::detail::build_semexpr(tree);
                if (checked.status != sem::a02::ProfileStatus::Ok) {
                    message(error, cap, checked.reason.c_str());
                    return DYNAMO_INVALID_SOURCE_V2;
                }
            }
        } catch (const sem::a02::detail::sexp_limit_error &e) {
            message(error, cap, e.what());
            return DYNAMO_BUDGET_EXHAUSTED_V2;
        } catch (const dynamo::InputRejected &e) {
            message(error, cap, e.what());
            return e.code() == dynamo::detail::input_code::too_deep
                ? DYNAMO_BUDGET_EXHAUSTED_V2 : DYNAMO_INVALID_SOURCE_V2;
        } catch (const std::runtime_error &e) {
            message(error, cap, e.what());
            return DYNAMO_INVALID_SOURCE_V2;
        }
        auto ingested = sem::a02::ingest_semantic_model(text, {});
        if (ingested.status != sem::a02::ProfileStatus::Ok) {
            message(error, cap, ingested.detail.c_str());
            return ingested.status == sem::a02::ProfileStatus::BudgetExceeded
                ? DYNAMO_BUDGET_EXHAUSTED_V2 : DYNAMO_INVALID_SOURCE_V2;
        }
        const auto valid = sem::a01::validate_strict(ingested.model);
        if (!valid.ok() || ingested.model.size() == 0) {
            message(error, cap, valid.ok() ? "empty model" : valid.to_string().c_str());
            return DYNAMO_INVALID_SOURCE_V2;
        }
        // The v1 canonical reader deliberately accepts defaults and may skip
        // unknown fields. Do not silently drop input at the new ABI boundary.
        const auto roundtrip = dynamo::detail::json_document(ingested.model.to_json(), "canonical model");
        if (root != roundtrip) {
            message(error, cap, "model does not round-trip in dynamo.semantic-model/v1");
            return DYNAMO_INVALID_SOURCE_V2;
        }
        *out = new dynamo_model_v2{std::move(ingested.model)};
        return DYNAMO_OK_V2;
    });
}

void dynamo_model_destroy_v2(dynamo_model_v2 *model) { delete model; }

dynamo_status_v2 dynamo_model_artifact_v2(const dynamo_model_v2 *model, uint32_t kind,
    dynamo_artifact_v2 **out, char *error, size_t cap) {
    if (out) *out = nullptr;
    return embed_call(error, cap, [&]() -> dynamo_status_v2 {
        if (!model || !out) {
            message(error, cap, "invalid argument");
            return DYNAMO_INVALID_ARGUMENT_V2;
        }
        std::string bytes;
        switch (kind) {
        case DYNAMO_ARTIFACT_MODEL_JSON_V2:
            bytes = model->value.to_json();
            break;
        case DYNAMO_ARTIFACT_C11_V2: {
            auto generated = sem::a03::generate_c11(model->value);
            if (!generated.ok) {
                message(error, cap, generated.errors.front().c_str());
                return DYNAMO_UNSUPPORTED_V2;
            }
            bytes = std::move(generated.c11_header);
            break;
        }
        case DYNAMO_ARTIFACT_REFERENCE_V2:
            bytes = "# Dynamo operation reference\n\n";
            for (const auto &op : model->value.operations()) {
                bytes += "    " + sem::a03::c_escape(sem::a03::descriptor_line(op)) + "\n";
                for (const auto &arg : op.operands)
                    bytes += "      in " + sem::a03::c_escape(arg.name + ": " + arg.type.to_string()) + "\n";
                for (const auto &res : op.results)
                    bytes += "      out " + sem::a03::c_escape(res.name + ": " + res.type.to_string()) + "\n";
                bytes += "      semantics: " + sem::a03::c_escape(sem::expr_to_sexp(op.semantics)) + "\n\n";
            }
            break;
        default:
            message(error, cap, "unknown artifact kind");
            return DYNAMO_UNSUPPORTED_V2;
        }
        *out = new dynamo_artifact_v2{std::move(bytes)};
        return DYNAMO_OK_V2;
    });
}

dynamo_status_v2 dynamo_model_execute_v2(const dynamo_model_v2 *model,
    const char *operation, const uint64_t *args, size_t count, size_t max_steps,
    uint64_t *out, char *error, size_t cap) {
    return embed_call(error, cap, [&]() -> dynamo_status_v2 {
        if (!model || !operation || (!args && count) || !out || !max_steps || max_steps > 100000) {
            message(error, cap, "invalid argument or step limit");
            return DYNAMO_INVALID_ARGUMENT_V2;
        }
        const auto *op = model->value.find(operation);
        if (!op || op->operands.size() != count) {
            message(error, cap, "unknown operation or wrong arity");
            return DYNAMO_INVALID_ARGUMENT_V2;
        }
        if (!sem::a03::detail::constraints_hold(*op) || sem::a03::detail::scalar_body(*op, "").empty()) {
            message(error, cap, "operation is outside the total scalar subset");
            return DYNAMO_UNSUPPORTED_V2;
        }
        std::map<std::string, sem::Value> env;
        for (size_t i = 0; i < count; ++i) {
            const auto &operand = op->operands[i];
            const auto width = sem::a03::detail::scalar_width(operand.type);
            env.emplace(operand.name, sem::Value{sem::convert_to_width(args[i], width), width});
        }
        sem::MachineState state;
        state.max_steps = max_steps;
        auto result = sem::eval(op->semantics, env, state);
        if (state.budget_exhausted) {
            message(error, cap, "step budget exhausted");
            return DYNAMO_BUDGET_EXHAUSTED_V2;
        }
        if (!result.defined || state.trapped || state.width_refused) {
            message(error, cap, "scalar evaluation failed");
            return DYNAMO_UNSUPPORTED_V2;
        }
        *out = result.value.bits;
        return DYNAMO_OK_V2;
    });
}

dynamo_status_v2 dynamo_bundle_replay_v2(const char *json, size_t size,
    dynamo_artifact_v2 **out, char *error, size_t cap) {
    if (out) *out = nullptr;
    return embed_call(error, cap, [&]() -> dynamo_status_v2 {
        if (!json || !out) {
            message(error, cap, "invalid argument");
            return DYNAMO_INVALID_ARGUMENT_V2;
        }
        bundle::ReplayOptions opts;
        opts.accept_trust = false;
        const auto text = std::string_view(json, size);
        bundle::ReplayReport report;
        try {
            if (size <= bundle::kMaxBundleBytes)
                dynamo::detail::check_json_structure(text, "certificate bundle",
                                                     bundle::kMaxJsonDepth);
            report = bundle::replay_bundle(text, opts);
        } catch (const dynamo::InputRejected &e) {
            if (e.code() == dynamo::detail::input_code::too_deep)
                report.refusal.code = "bundle.too-deep";
            else if (e.code() == dynamo::detail::input_code::too_large)
                report.refusal.code = "bundle.too-large";
            else
                report.refusal.code = "bundle.malformed-json";
            report.refusal.detail = e.what();
        }
        *out = new dynamo_artifact_v2{report.canonical()};
        if (!report.ok) {
            message(error, cap, report.refusal.code.c_str());
            return DYNAMO_REPLAY_REFUSED_V2;
        }
        return DYNAMO_OK_V2;
    });
}

dynamo_status_v2 dynamo_artifact_data_v2(const dynamo_artifact_v2 *artifact,
    const char **data, size_t *size) {
    if (data) *data = nullptr;
    if (size) *size = 0;
    if (!artifact || !data || !size) return DYNAMO_INVALID_ARGUMENT_V2;
    *data = artifact->bytes.c_str();
    *size = artifact->bytes.size();
    return DYNAMO_OK_V2;
}

void dynamo_artifact_destroy_v2(dynamo_artifact_v2 *artifact) { delete artifact; }
}
