#include "operator_internal.hpp"
#include <ccamr/bytecode.hpp>
#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <utility>

namespace quoinstone::postscript {
namespace {

auto lower_bound(const std::vector<OperatorInfo>& entries, std::string_view name) {
    return std::lower_bound(entries.begin(), entries.end(), name,
        [](const OperatorInfo& info, std::string_view key) {
            return std::string_view(info.name) < key;
        });
}

bool numeric_name(std::string_view name) {
    const auto hash = name.find('#');
    if (hash == std::string_view::npos) {
        const auto sign = [&] {
            if (!name.empty() && (name.front() == '+' || name.front() == '-'))
                name.remove_prefix(1);
        };
        const auto digits = [&] {
            const auto before = name.size();
            while (!name.empty() && name.front() >= '0' && name.front() <= '9')
                name.remove_prefix(1);
            return before != name.size();
        };
        sign();
        bool has_digits = digits();
        if (!name.empty() && name.front() == '.') {
            name.remove_prefix(1);
            has_digits = digits() || has_digits;
        }
        if (!has_digits) return false;
        if (!name.empty() && (name.front() == 'e' || name.front() == 'E')) {
            name.remove_prefix(1);
            sign();
            if (!digits()) return false;
        }
        return name.empty();
    }

    unsigned base = 0;
    const auto end = name.data() + hash;
    const auto result = std::from_chars(name.data(), end, base);
    if (result.ec != std::errc{} || result.ptr != end || base < 2 || base > 36 ||
        hash + 1 == name.size())
        return false;
    for (unsigned char c : name.substr(hash + 1)) {
        unsigned digit = 36;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'A' && c <= 'Z') digit = c - 'A' + 10;
        else if (c >= 'a' && c <= 'z') digit = c - 'a' + 10;
        if (digit >= base) return false;
    }
    return true;
}

bool valid_name(std::string_view name) {
    // Keep in sync with vm.max_name_length in Runtime/vm.lua.
    if (name.empty() || name.size() > 127) return false;
    if (name == "[" || name == "]" || name == "<<" || name == ">>") return true;
    constexpr std::string_view delimiters = "()<>[]{}/%";
    for (unsigned char c : name)
        if (c <= ' ' || c == 127 || delimiters.find(c) != std::string_view::npos) return false;
    return !numeric_name(name);
}

std::string canonical_stack_effect(std::string_view effect) {
    const auto arrow = effect.find("->");
    if (arrow == std::string_view::npos || effect.find("->", arrow + 2) != std::string_view::npos)
        throw std::invalid_argument("PSStack must contain exactly one ->");
    const auto normalize = [](std::string_view operands) {
        std::string key;
        bool space = false;
        for (unsigned char c : operands) {
            if (c == ' ' || c == '\t') {
                space = !key.empty();
                continue;
            }
            if (c < ' ' || c == 127)
                throw std::invalid_argument("PSStack must be a single line of printable text");
            if (space) key += ' ';
            key += static_cast<char>(c);
            space = false;
        }
        return key;
    };
    return normalize(effect.substr(0, arrow)) + "->" + normalize(effect.substr(arrow + 2));
}

bool attached_before(const ccamr::Directive& directive, const ccamr::Stmt& stmt) {
    return directive.has_statement &&
           directive.statement_span.begin.offset == stmt.span.begin.offset &&
           directive.statement_span.end.offset == stmt.span.end.offset &&
           directive.span.end.offset <= stmt.span.begin.offset;
}

bool names_apply(const ccamr::ExprPtr& expr) {
    const auto* name = expr->get<ccamr::NameExpr>();
    return name && name->name == "apply";
}

void check_module_return(const ccamr::Chunk& chunk, std::string_view name) {
    const auto* ret = chunk.body.statements.back()->get<ccamr::ReturnStmt>();
    const auto* table = ret && ret->values.size() == 1
        ? ret->values.front()->get<ccamr::TableExpr>() : nullptr;
    if (!table || table->fields.size() != 2)
        throw std::invalid_argument("operator must return {name = \"...\", apply = apply}");
    bool has_name = false;
    bool has_apply = false;
    for (const auto& field : table->fields) {
        if (field.kind != ccamr::TableFieldKind::named) break;
        if (field.name == "name") {
            const auto* value = field.value->get<ccamr::StringLit>();
            has_name = value && value->bytes == name;
        } else if (field.name == "apply") has_apply = names_apply(field.value);
    }
    if (!has_name || !has_apply)
        throw std::invalid_argument("operator return must export the PSCommand name and local apply");
}

} // namespace

const OperatorInfo* OperatorCatalog::find(std::string_view name) const noexcept {
    const auto entry = lower_bound(entries_, name);
    return entry != entries_.end() && entry->name == name ? &*entry : nullptr;
}

std::vector<OperatorInfo> OperatorCatalog::complete(std::string_view prefix) const {
    const auto first = lower_bound(entries_, prefix);
    const auto last = std::find_if(first, entries_.end(), [prefix](const OperatorInfo& info) {
        return info.name.compare(0, prefix.size(), prefix) != 0;
    });
    return {first, last};
}

void OperatorRegistry::add(std::string_view trusted_source) {
    OperatorInfo info = detail::parse_operator(trusted_source);
    if (info.name == "true" || info.name == "false" || info.name == "null" ||
        info.name == "systemdict" || info.name == "userdict")
        throw std::invalid_argument("reserved PostScript name: " + info.name);
    const auto duplicate = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        return entry.info.name == info.name;
    });
    if (duplicate != entries_.end())
        throw std::invalid_argument("duplicate PostScript operator: " + info.name);
    entries_.push_back({std::move(info), std::string(trusted_source)});
}

OperatorCatalog OperatorRegistry::catalog() const {
    std::vector<OperatorInfo> entries;
    entries.reserve(entries_.size());
    for (const auto& entry : entries_) entries.push_back(entry.info);
    return detail::make_operator_catalog(std::move(entries));
}

namespace detail {

struct OperatorAccess {
    static OperatorCatalog catalog(std::vector<OperatorInfo> entries) {
        OperatorCatalog catalog;
        catalog.entries_ = std::move(entries);
        return catalog;
    }

    static const auto& entries(const OperatorRegistry& registry) { return registry.entries_; }
};

OperatorInfo parse_operator(std::string_view source) {
    ccamr::Chunk chunk;
    try {
        chunk = ccamr::parse(source);
    } catch (const ccamr::Error& error) {
        throw std::invalid_argument("invalid CCAMR operator source: " + std::string(error.what()));
    }
    const ccamr::Stmt* apply = nullptr;
    for (const auto& stmt : chunk.body.statements) {
        const auto* fn = stmt->get<ccamr::LocalFunctionStmt>();
        if (fn && fn->name == "apply") {
            if (apply || fn->function->params.size() != 1 || fn->function->vararg)
                throw std::invalid_argument("expected one local apply function with one parameter");
            apply = stmt.get();
        }
        const auto* local = stmt->get<ccamr::LocalStmt>();
        if (local && std::any_of(local->names.begin(), local->names.end(),
                                [](const auto& decl) { return decl.name == "apply"; }))
            throw std::invalid_argument("module must not redeclare local apply");
        if (apply) {
            const auto* assign = stmt->get<ccamr::AssignStmt>();
            const auto* fn_decl = stmt->get<ccamr::FunctionDeclStmt>();
            if ((assign && std::any_of(assign->targets.begin(), assign->targets.end(), names_apply)) ||
                (fn_decl && !fn_decl->has_method && fn_decl->path.size() == 1 &&
                 fn_decl->path.front() == "apply"))
                throw std::invalid_argument("module must not replace local apply");
        }
    }
    if (!apply) throw std::invalid_argument("expected local function apply");

    OperatorInfo info;
    std::vector<std::string> effects;
    for (const auto& directive : chunk.directives) {
        if (directive.name != "PSCommand" && directive.name != "PSStack") continue;
        if (!directive.value || !directive.params.empty() || !attached_before(directive, *apply))
            throw std::invalid_argument(directive.name + " must annotate local function apply");
        if (directive.name == "PSCommand") {
            if (!info.name.empty() || directive.target != "apply" || !valid_name(*directive.value))
                throw std::invalid_argument("expected exactly one PSCommand#apply with a valid name");
            info.name = *directive.value;
        } else {
            if (!directive.target.empty())
                throw std::invalid_argument("PSStack must be written without a target");
            auto effect = canonical_stack_effect(*directive.value);
            if (std::find(effects.begin(), effects.end(), effect) != effects.end())
                throw std::invalid_argument("duplicate PSStack overload");
            effects.push_back(std::move(effect));
            info.stack_effects.push_back(*directive.value);
        }
    }
    if (info.name.empty() || info.stack_effects.empty())
        throw std::invalid_argument("expected PSCommand#apply and at least one PSStack");
    check_module_return(chunk, info.name);

    // Validate compilation in the same non-vararg wrapper used by the driver.
    std::string registration;
    append_operator_registration(registration, info.name, source);
    try {
        (void)ccamr::compile(registration);
    } catch (const ccamr::Error& error) {
        throw std::invalid_argument("invalid CCAMR operator " + info.name + ": " + error.what());
    }
    return info;
}

OperatorCatalog make_operator_catalog(std::vector<OperatorInfo> entries) {
    std::sort(entries.begin(), entries.end(), [](const OperatorInfo& a, const OperatorInfo& b) {
        return a.name < b.name;
    });
    const auto duplicate = std::adjacent_find(entries.begin(), entries.end(),
        [](const OperatorInfo& a, const OperatorInfo& b) { return a.name == b.name; });
    if (duplicate != entries.end())
        throw std::invalid_argument("duplicate PostScript operator: " + duplicate->name);
    return OperatorAccess::catalog(std::move(entries));
}

void append_operator_registration(std::string& code, std::string_view name,
                                  std::string_view source) {
    code += "vm.register(\"";
    for (unsigned char c : name) {
        code += '\\';
        code += static_cast<char>('0' + c / 100);
        code += static_cast<char>('0' + c / 10 % 10);
        code += static_cast<char>('0' + c % 10);
    }
    code += "\", (function()\n";
    code += source;
    code += "\nend)())\n";
}

void append_operator_registrations(std::string& code, const OperatorRegistry& registry,
                                   const OperatorCatalog& builtins) {
    const auto& entries = OperatorAccess::entries(registry);
    for (const auto& entry : entries)
        if (builtins.find(entry.info.name))
            throw std::invalid_argument("duplicate built-in PostScript operator: " + entry.info.name);
    for (const auto& entry : entries)
        append_operator_registration(code, entry.info.name, entry.source);
}

} // namespace detail
} // namespace quoinstone::postscript
