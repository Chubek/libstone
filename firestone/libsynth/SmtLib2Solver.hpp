#ifndef FIRESTONE_LIBSYNTH_SMTLIB2_SOLVER_HPP
#define FIRESTONE_LIBSYNTH_SMTLIB2_SOLVER_HPP

#include "SmtTypes.hpp"
#include <smtlib2/smtlib2.hpp>

#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace libstone::firestone::synth {

// In-process default solver. Every query gets a fresh Session: the SMT-LIB
// scripts exported by LibSynth are self-contained. Unknown, unsupported
// fragments, malformed replies and missing models are never promoted to a
// definitive answer.
class SmtLib2Solver {
    smtlib2::SatLimits limits_{};
    std::size_t max_variables_ = smtlib2::BoolSolver::default_max_variables;

    static SmtStatus status(smtlib2::CheckResult result) noexcept {
        switch (result) {
        case smtlib2::CheckResult::sat: return SmtStatus::Sat;
        case smtlib2::CheckResult::unsat: return SmtStatus::Unsat;
        case smtlib2::CheckResult::unknown: return SmtStatus::Unknown;
        }
        return SmtStatus::Unknown;
    }

    static bool safe_name(std::string_view name) noexcept {
        if (name.empty()) return false;
        const auto first = static_cast<unsigned char>(name.front());
        if (!(std::isalpha(first) || first == '_')) return false;
        for (const char c : name) {
            const auto u = static_cast<unsigned char>(c);
            if (!(std::isalnum(u) || u == '_')) return false;
        }
        return true;
    }

    static Value narrow(smtlib2::BVBinding binding) {
        if (binding.width == 0) {
            if (binding.value > 1) throw std::runtime_error("bad Boolean model");
            return Value{binding.value != 0};
        }
        if (binding.width != 64) throw std::runtime_error("unexpected bit-vector width");
        return Value{std::bit_cast<std::int64_t>(binding.value)};
    }

    static Value wide(const smtlib2::WideBVBinding& binding) {
        const auto& integer = binding.value;
        if (integer.negative() || integer.bit_length() > 64)
            throw std::runtime_error("bad wide bit-vector model");
        const auto bits = std::stoull(integer.to_string());
        if (binding.width == 0) {
            if (bits > 1) throw std::runtime_error("bad Boolean model");
            return Value{bits != 0};
        }
        if (binding.width != 64) throw std::runtime_error("unexpected bit-vector width");
        return Value{std::bit_cast<std::int64_t>(bits)};
    }

    static std::string term_name(const smtlib2::SExpr& term) {
        return smtlib2::print(term);
    }

public:
    explicit SmtLib2Solver(smtlib2::SatLimits limits = {},
                           std::size_t max_variables = smtlib2::BoolSolver::default_max_variables)
        : limits_(limits), max_variables_(max_variables) {}

    const smtlib2::SatLimits& limits() const noexcept { return limits_; }
    std::size_t max_variables() const noexcept { return max_variables_; }

    SmtStatus operator()(std::string_view query) const {
        return (*this)(query, std::span<const std::string>{}).status;
    }

    SmtModelAnswer operator()(std::string_view query,
                              std::span<const std::string> input_names) const {
        try {
            smtlib2::Session session(max_variables_, limits_);
            const auto replies = session.execute(query);
            std::optional<SmtStatus> check;
            for (const auto& reply : replies) {
                if (reply.kind != smtlib2::ResponseKind::check_result) continue;
                if (const auto* result = std::get_if<smtlib2::CheckResult>(&reply.payload))
                    check = status(*result);
            }
            if (!check) return {SmtStatus::Unknown};
            if (*check != SmtStatus::Sat || input_names.empty()) return {*check};

            for (std::size_t i = 0; i < input_names.size(); ++i) {
                if (!safe_name(input_names[i])) return {SmtStatus::Unknown};
                for (std::size_t j = 0; j < i; ++j)
                    if (input_names[i] == input_names[j]) return {SmtStatus::Unknown};
            }

            std::string command = "(get-value (";
            for (const auto& name : input_names) {
                command += name;
                command += ' ';
            }
            command += "))\n";
            const auto model_replies = session.execute(command);
            std::vector<Value> values;
            values.reserve(input_names.size());
            bool decoded = false;
            for (const auto& reply : model_replies) {
                if (reply.kind != smtlib2::ResponseKind::values) continue;
                decoded = true;
                if (const auto* bv = std::get_if<smtlib2::BVValuesResponse>(&reply.payload)) {
                    if (bv->bindings.size() != input_names.size()) return {SmtStatus::Unknown};
                    for (std::size_t i = 0; i < bv->bindings.size(); ++i) {
                        const auto& [term, binding] = bv->bindings[i];
                        if (term_name(term) != input_names[i]) return {SmtStatus::Unknown};
                        values.push_back(narrow(binding));
                    }
                } else if (const auto* wide_bv =
                               std::get_if<smtlib2::WideBVValuesResponse>(&reply.payload)) {
                    if (wide_bv->bindings.size() != input_names.size())
                        return {SmtStatus::Unknown};
                    for (std::size_t i = 0; i < wide_bv->bindings.size(); ++i) {
                        const auto& [term, binding] = wide_bv->bindings[i];
                        if (term_name(term) != input_names[i]) return {SmtStatus::Unknown};
                        values.push_back(wide(binding));
                    }
                } else if (const auto* plain = std::get_if<smtlib2::ValuesResponse>(&reply.payload)) {
                    if (plain->bindings.size() != input_names.size())
                        return {SmtStatus::Unknown};
                    for (std::size_t i = 0; i < plain->bindings.size(); ++i) {
                        const auto& [term, binding] = plain->bindings[i];
                        if (term_name(term) != input_names[i]) return {SmtStatus::Unknown};
                        values.emplace_back(binding);
                    }
                } else {
                    return {SmtStatus::Unknown};
                }
            }
            if (!decoded || values.size() != input_names.size()) return {SmtStatus::Unknown};
            return {SmtStatus::Sat, Inputs{std::move(values)}};
        } catch (const std::exception&) {
            return {SmtStatus::Unknown};
        } catch (...) {
            return {SmtStatus::Unknown};
        }
    }
};

using Smtlib2Solver = SmtLib2Solver;

} // namespace libstone::firestone::synth
#endif
