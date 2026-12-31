#ifndef MLVM_MEMORY_CATALOG_OPERATIONS_HPP
#define MLVM_MEMORY_CATALOG_OPERATIONS_HPP

#include "../ir/langsys_cfg.hpp"
#include "layout.h"

#include <limits>
#include <map>
#include <vector>

namespace mlvm::ilkern::detail::memory_catalog {

using Json = const mlvm_k_value *;

inline size_t size_value(Json value, std::string_view key)
{
    if (!value || value->kind != MLVM_K_INTEGER || value->as.integer < 0 ||
        static_cast<unsigned long long>(value->as.integer) > SIZE_MAX)
        throw std::invalid_argument(std::string(key) + " must be a nonnegative byte count");
    return static_cast<size_t>(value->as.integer);
}

inline Value byte_count(size_t value)
{
    if (value > static_cast<unsigned long long>(std::numeric_limits<long long>::max()))
        throw std::invalid_argument("byte count exceeds the MLVM integer range");
    return integer(value);
}

inline mlvm_memory_layout explicit_layout(Json shape)
{
    const auto size = size_value(get(shape, "size"), "size");
    const auto alignment = size_value(get(shape, "alignment"), "alignment");
    size_t ignored;
    if (!mlvm_memory_align_up(0, alignment, &ignored))
        throw std::invalid_argument("alignment must be a nonzero power of two");
    return {size, alignment};
}

inline mlvm_memory_layout field_layout(Json shape, Json abi)
{
    if (get(shape, "size") || get(shape, "alignment"))
        return explicit_layout(shape);
    auto type = text(shape);
    if (type.empty())
        type = langsys_cfg::required_name(get(shape, "type"), "field type");
    if (type == "pointer") {
        const auto size = size_value(get(abi, "pointer_size"), "pointer_size");
        const auto alignment = size_value(get(abi, "pointer_alignment"), "pointer_alignment");
        size_t ignored;
        if (!size || !mlvm_memory_align_up(0, alignment, &ignored))
            throw std::invalid_argument("pointer size and power-of-two alignment must be nonzero");
        return {size, alignment};
    }
    return explicit_layout(get(get(abi, "types"), type));
}

inline Value layout(std::string_view operation, Json payload)
{
    const auto *shape = langsys_cfg::argument(payload, "type_graph");
    if (!shape)
        shape = data(payload);
    const auto *abi = langsys_cfg::argument(payload, "target_abi");
    if (!shape || shape->kind != MLVM_K_OBJECT || (abi && abi->kind != MLVM_K_OBJECT))
        throw std::invalid_argument("layout requires a type record and optional target_abi object");
    auto result = object();
    mlvm_memory_layout computed{};
    if (operation == "layout_array") {
        const auto element = field_layout(get(shape, "element"), abi);
        const auto count = size_value(get(shape, "count"), "count");
        size_t stride;
        if (!mlvm_memory_align_up(element.size, element.alignment, &stride) ||
            !mlvm_memory_layout_array(element, count, &computed))
            throw std::invalid_argument("array layout overflows");
        put(result.get(), "count", byte_count(count));
        put(result.get(), "stride", byte_count(stride));
    } else {
        std::vector<mlvm_memory_layout> fields;
        std::vector<std::string_view> names;
        std::set<std::string_view> unique;
        if (operation == "layout_object") {
            if (const auto *header = get(shape, "header")) {
                fields.push_back(field_layout(header, abi));
                names.emplace_back("$header");
                unique.insert(names.back());
            }
            if (const auto *vptr = get(shape, "vptr")) {
                if (vptr->kind != MLVM_K_BOOL)
                    throw std::invalid_argument("vptr must be a bool");
                if (vptr->as.boolean) {
                    fields.push_back(field_layout(string("pointer").get(), abi));
                    names.emplace_back("$vptr");
                    unique.insert(names.back());
                }
            }
        }
        for (const auto *member : items(langsys_cfg::require_array(get(shape, "fields"), "fields"))) {
            const auto name = langsys_cfg::required_name(get(member, "name"), "field name");
            if (!unique.insert(name).second)
                throw std::invalid_argument("duplicate field name: " + std::string(name));
            fields.push_back(field_layout(member, abi));
            names.push_back(name);
        }
        std::vector<size_t> offsets(fields.size());
        const bool ok = operation == "layout_union"
            ? mlvm_memory_layout_union(fields.data(), fields.size(), &computed)
            : mlvm_memory_layout_struct(fields.data(), fields.size(), offsets.data(), offsets.size(), &computed);
        if (!ok)
            throw std::invalid_argument("aggregate layout overflows");
        auto members = object();
        for (size_t i = 0; i < fields.size(); ++i) {
            auto member = object();
            put(member.get(), "offset", byte_count(offsets[i]));
            put(member.get(), "size", byte_count(fields[i].size));
            put(member.get(), "alignment", byte_count(fields[i].alignment));
            put(members.get(), names[i], std::move(member));
        }
        put(result.get(), "fields", std::move(members));
    }
    put(result.get(), "size", byte_count(computed.size));
    put(result.get(), "alignment", byte_count(computed.alignment));
    return result;
}

inline Value allocator(std::string_view operation, Json payload)
{
    const auto *request = langsys_cfg::argument(payload, "allocation");
    if (!request)
        request = data(payload);
    const auto *runtime = langsys_cfg::argument(payload, "target_runtime");
    if (!request || request->kind != MLVM_K_OBJECT || (runtime && runtime->kind != MLVM_K_OBJECT))
        throw std::invalid_argument("allocation and target_runtime must be objects");
    const auto *escape = get(request, "escapes");
    if (escape && escape->kind != MLVM_K_BOOL)
        throw std::invalid_argument("escapes must be a bool");
    const auto *storage_value = get(request, "storage");
    auto storage = storage_value ? langsys_cfg::required_name(storage_value, "storage") : "heap";
    if (storage != "heap" && storage != "stack" && storage != "arena" && storage != "gc")
        throw std::invalid_argument("unknown allocator storage strategy");
    if ((storage == "stack" || storage == "arena") && operation != "lower_deallocate" &&
        (!escape || escape->as.boolean))
        throw std::invalid_argument("scoped allocation requires a nonescaping allocation");
    auto result = object();
    put(result.get(), "storage", string(storage));

    if (operation == "lower_deallocate") {
        const auto value = langsys_cfg::required_name(get(request, "value"), "allocation value");
        auto instructions = array();
        if (storage == "heap") {
            auto instruction = object();
            put(instruction.get(), "op", string("call"));
            put(instruction.get(), "callee",
                string(langsys_cfg::required_name(get(runtime, "deallocate"), "target_runtime.deallocate")));
            auto operands = array();
            push(operands.get(), string(value));
            put(instruction.get(), "operands", std::move(operands));
            push(instructions.get(), std::move(instruction));
        }
        put(result.get(), "reclamation", string(storage == "heap" ? "explicit" :
                                                storage == "gc" ? "collector" : "scope"));
        put(result.get(), "instructions", std::move(instructions));
        return result;
    }
    const auto shape = explicit_layout(request);
    size_t padded;
    if (!mlvm_memory_align_up(shape.size, shape.alignment, &padded))
        throw std::invalid_argument("aligned allocation overflows");
    put(result.get(), "size", byte_count(shape.size));
    put(result.get(), "alignment", byte_count(shape.alignment));
    put(result.get(), "aligned_size", byte_count(padded));
    if (operation == "size_class") {
        const auto classes = langsys_cfg::require_array(get(runtime, "size_classes"), "target_runtime.size_classes");
        size_t previous = 0, selected = 0;
        for (const auto *entry : items(classes)) {
            const auto bin = size_value(entry, "size class");
            if (bin <= previous)
                throw std::invalid_argument("size classes must be strictly increasing and positive");
            if (!selected && bin >= padded && bin % shape.alignment == 0)
                selected = bin;
            previous = bin;
        }
        put(result.get(), "size_class", selected ? byte_count(selected) : clone(nullptr));
    } else if (operation == "lower_allocate") {
        auto instruction = object(), operands = array();
        put(instruction.get(), "op", string(storage == "stack" ? "alloca" : "call"));
        if (storage != "stack") {
            const auto key = storage == "heap" ? "allocate" : storage == "gc" ? "gc_allocate" : "arena_allocate";
            put(instruction.get(), "callee", string(langsys_cfg::required_name(get(runtime, key), key)));
        }
        if (storage == "arena")
            push(operands.get(), string(langsys_cfg::required_name(get(request, "arena"), "arena handle")));
        push(operands.get(), byte_count(shape.size));
        push(operands.get(), byte_count(shape.alignment));
        put(instruction.get(), "operands", std::move(operands));
        put(instruction.get(), "result", string(langsys_cfg::required_name(get(request, "result"), "allocation result")));
        auto instructions = array();
        push(instructions.get(), std::move(instruction));
        put(result.get(), "instructions", std::move(instructions));
    }
    return result;
}

// A trace linearizes a specific control-flow path. Borrow names identify
// loans, which remain live until end_borrow; owned names have affine state.
inline Value ownership(Json payload)
{
    struct Owner {
        std::string_view state = "live";
        std::set<std::string_view> active;
        size_t mutable_loans = 0;
    };
    struct Loan {
        std::string_view owner;
        bool writable, live = true;
    };
    const auto *events = langsys_cfg::require_array(langsys_cfg::argument(payload, "events"), "ownership events");
    const auto *initial = langsys_cfg::argument(payload, "owned");
    std::map<std::string_view, Owner> owners;
    std::map<std::string_view, Loan> loans;
    if (initial)
        for (const auto *name : items(langsys_cfg::require_array(initial, "owned")))
            if (!owners.try_emplace(langsys_cfg::required_name(name, "owner")).second)
                throw std::invalid_argument("duplicate initial owner");
    auto diagnostics = array();
    bool invalid = false;
    size_t index = 0;
    for (const auto *event : items(events)) {
        const auto op = langsys_cfg::required_name(get(event, "op"), "ownership event opcode");
        const auto value = langsys_cfg::required_name(get(event, "value"), "ownership event value");
        const auto ordinal = index++;
        const auto diagnose = [&](std::string_view code) {
            invalid = true;
            auto record = object();
            put(record.get(), "code", string(code));
            put(record.get(), "severity", string("error"));
            put(record.get(), "index", byte_count(ordinal));
            put(record.get(), "value", string(value));
            push(diagnostics.get(), std::move(record));
        };
        if (op == "own" || op == "alloc") {
            if (loans.contains(value) || !owners.try_emplace(value).second)
                throw std::invalid_argument("duplicate ownership name");
            continue;
        }
        if (op == "end_borrow" || op == "use" || op == "write") {
            if (const auto it = loans.find(value); it != loans.end()) {
                auto &loan = it->second;
                if (!loan.live)
                    diagnose("borrow-ended");
                else if (op == "end_borrow") {
                    auto &owner = owners.at(loan.owner);
                    owner.active.erase(value);
                    owner.mutable_loans -= loan.writable;
                    loan.live = false;
                } else if (op == "write" && !loan.writable) {
                    diagnose("mutable-aliasing");
                }
                continue;
            }
            if (op == "end_borrow")
                throw std::invalid_argument("end_borrow references an unknown loan");
        }
        if (op != "move" && op != "free" && op != "drop" && op != "borrow" && op != "borrow_mut" &&
            op != "use" && op != "write")
            throw std::invalid_argument("unsupported ownership event: " + std::string(op));
        const auto it = owners.find(value);
        if (it == owners.end())
            throw std::invalid_argument("ownership event references an unknown owner: " + std::string(value));
        auto &owner = it->second;
        if (owner.state != "live") {
            if (op == "borrow" || op == "borrow_mut")
                diagnose("borrow-after-release");
            else if (owner.state == "moved")
                diagnose("use-after-move");
            else
                diagnose(op == "free" || op == "drop" ? "double-free" : "use-after-free");
            continue;
        }
        if (op == "borrow" || op == "borrow_mut") {
            const bool writable = op == "borrow_mut";
            if (owner.mutable_loans || (writable && !owner.active.empty())) {
                diagnose("mutable-aliasing");
                continue;
            }
            const auto loan = langsys_cfg::required_name(get(event, "result"), "borrow result");
            if (owners.contains(loan) || !loans.try_emplace(loan, Loan{value, writable}).second)
                throw std::invalid_argument("duplicate borrow name");
            owner.active.insert(loan);
            owner.mutable_loans += writable;
        } else if (op == "move" || op == "free" || op == "drop") {
            if (!owner.active.empty()) {
                diagnose(op == "move" ? "move-while-borrowed" : "drop-while-borrowed");
                continue;
            }
            if (op == "move") {
                if (const auto *target = get(event, "result")) {
                    auto destination = langsys_cfg::required_name(target, "move result");
                    if (loans.contains(destination) || !owners.try_emplace(destination).second)
                        throw std::invalid_argument("duplicate move destination");
                }
                owner.state = "moved";
            } else {
                owner.state = "released";
            }
        } else if (owner.mutable_loans || (op == "write" && !owner.active.empty())) {
            diagnose(owner.mutable_loans ? "access-during-mutable-borrow" : "mutable-aliasing");
        }
    }

    auto result = object(), ownership = object(), borrows = object();
    for (const auto &[name, owner] : owners)
        put(ownership.get(), name, string(owner.state));
    for (const auto &[name, loan] : loans) {
        auto facts = object();
        put(facts.get(), "origin", string(loan.owner));
        put(facts.get(), "mutable", boolean(loan.writable));
        put(facts.get(), "active", boolean(loan.live));
        put(borrows.get(), name, std::move(facts));
    }
    put(result.get(), "ownership", std::move(ownership));
    put(result.get(), "borrows", std::move(borrows));
    put(result.get(), "valid", boolean(!invalid));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

inline Value lifetime(std::string_view operation, Json payload)
{
    const auto *events = langsys_cfg::require_array(langsys_cfg::argument(payload, "events"), "ownership events");
    const auto *initial = langsys_cfg::argument(payload, "owned");
    auto expanded = array();
    const auto event = [](std::string_view op, std::string_view name) {
        auto value = object();
        put(value.get(), "op", string(op));
        put(value.get(), "value", string(name));
        return value;
    };
    if (operation == "place_drops") {
        auto checked = ownership(payload);
        if (!get(checked.get(), "valid")->as.boolean)
            throw std::invalid_argument("cannot place drops on an invalid ownership path");
        std::vector<std::string_view> owner_order, active_loan_order;
        for (const auto *name : items(initial))
            owner_order.push_back(text(name));
        for (const auto *entry : items(events)) {
            const auto code = text(get(entry, "op"));
            const auto value = text(get(entry, "value"));
            const auto result = text(get(entry, "result"));
            if (code == "own" || code == "alloc")
                owner_order.push_back(value);
            else if (code == "move" && !result.empty())
                owner_order.push_back(result);
            else if (code == "borrow" || code == "borrow_mut")
                active_loan_order.push_back(result);
            push(expanded.get(), clone(entry));
        }
        const auto *loans = get(checked.get(), "borrows");
        for (auto it = active_loan_order.rbegin(); it != active_loan_order.rend(); ++it)
            if (const auto *loan = get(loans, *it); loan && get(loan, "active")->as.boolean)
                push(expanded.get(), event("end_borrow", *it));
        const auto *states = get(checked.get(), "ownership");
        for (auto it = owner_order.rbegin(); it != owner_order.rend(); ++it)
            if (text(get(states, *it)) == "live")
                push(expanded.get(), event("drop", *it));
    } else {
        const auto name = langsys_cfg::required_name(langsys_cfg::argument(payload, "value"), "extended owner");
        const auto through = size_value(langsys_cfg::argument(payload, "through"), "lifetime extension index");
        const auto original = items(events);
        if (through >= original.size())
            throw std::invalid_argument("lifetime extension index is outside the path");
        Json drop = nullptr;
        size_t position = 0;
        for (size_t i = 0; i < original.size(); ++i)
            if (text(get(original[i], "op")) == "drop" && text(get(original[i], "value")) == name) {
                if (drop)
                    throw std::invalid_argument("extended owner has multiple drops on one path");
                drop = original[i];
                position = i;
            }
        if (!drop)
            throw std::invalid_argument("lifetime extension requires an explicit drop of the chosen owner");
        for (size_t i = 0; i < original.size(); ++i) {
            if (original[i] != drop || position >= through)
                push(expanded.get(), clone(original[i]));
            if (i == through && position < through)
                push(expanded.get(), clone(drop));
        }
    }

    auto rewritten = object();
    if (initial)
        put(rewritten.get(), "owned", clone(initial));
    put(rewritten.get(), "events", std::move(expanded));
    auto result = ownership(rewritten.get());
    if (!get(result.get(), "valid")->as.boolean)
        throw std::invalid_argument("rewritten ownership path has conflicting events");
    put(result.get(), "events", clone(get(rewritten.get(), "events")));
    return result;
}

} // namespace mlvm::ilkern::detail::memory_catalog

#endif
