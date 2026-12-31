#pragma once

#include "trampoline.hpp"

#include <set>

namespace mlvm::ilkern::detail::generator_sections {

struct LiveLocation {
    Text name;
    std::uint16_t reg;
    std::int32_t offset;
    std::uint16_t size;
    bool indirect, reference;
};

inline std::vector<LiveLocation> gc_locations(Node source, unsigned pointer_size)
{
    std::vector<LiveLocation> result;
    std::set<Text> seen;
    for (auto item : sequence(get(source, "live"), "live")) {
        const auto name = required_text(get(item, "name"), "live value name");
        const auto kind = required_text(get(item, "kind"), "live value location");
        if (kind != "register" && kind != "stack")
            throw std::invalid_argument("GC locations support register or stack values");
        const auto reg = unsigned_number(get(item, "dwarf_register"), "DWARF register");
        const auto size = unsigned_number(get(item, "size"), "live value size");
        const auto offset_value = get(item, "offset");
        const auto offset = offset_value ? number(offset_value, "stack offset") : 0;
        const auto reference = get(item, "reference");
        if (!reference || reference->kind != MLVM_K_BOOL)
            throw std::invalid_argument("GC locations require a boolean reference classification");
        const bool ref = reference->as.boolean;
        if (!seen.insert(name).second || reg > UINT16_MAX || !size || size > UINT16_MAX ||
            (ref && size != pointer_size) || (kind == "register" && offset) ||
            offset < INT32_MIN || offset > INT32_MAX)
            throw std::invalid_argument("invalid or duplicate GC live value location: " + std::string(name));
        result.push_back({name, static_cast<std::uint16_t>(reg), static_cast<std::int32_t>(offset),
                          static_cast<std::uint16_t>(size), kind == "stack", ref});
    }
    return result;
}

inline Value stackmap(Node source, unsigned pointer_size)
{
    const auto functions = sequence(get(source, "functions"), "functions");
    const bool big = big_endian(source);
    if (functions.empty() || functions.size() > UINT32_MAX)
        throw std::invalid_argument("stack map requires a nonempty function table in u32 range");
    Bytes table, records;
    std::set<std::uint64_t> ids;
    for (const auto function : functions) {
        const auto address = unsigned_number(get(function, "address"), "function address");
        const auto stack_size = unsigned_number(get(function, "stack_size"), "stack_size");
        const auto sites = sequence(get(function, "safepoints"), "safepoints");
        if (pointer_size == 4 && address > UINT32_MAX)
            throw std::invalid_argument("function address does not fit the target pointer size");
        fixed(table, address, 8, big);
        fixed(table, stack_size, 8, big);
        fixed(table, sites.size(), 8, big);
        for (const auto site : sites) {
            const auto id = unsigned_number(get(site, "id"), "safepoint id");
            const auto offset = unsigned_number(get(site, "offset"), "instruction offset");
            const auto live = gc_locations(site, pointer_size);
            if (offset > UINT32_MAX || live.size() > UINT16_MAX || !ids.insert(id).second)
                throw std::invalid_argument("invalid offset, count, or duplicate safepoint ID");
            fixed(records, id, 8, big);
            fixed(records, offset, 4, big);
            fixed(records, 0, 2, big); // reserved
            fixed(records, live.size(), 2, big);
            for (const auto &location : live) {
                fixed(records, location.indirect ? 3 : 1, 1); // Indirect or Register
                fixed(records, 0, 1);
                fixed(records, location.size, 2, big);
                fixed(records, location.reg, 2, big);
                fixed(records, 0, 2, big);
                fixed(records, static_cast<std::uint32_t>(location.offset), 4, big);
            }
            records.resize((records.size() + 7) & ~size_t{7}, 0);
            fixed(records, 0, 2, big); // padding
            fixed(records, 0, 2, big); // no live-out registers
            records.resize((records.size() + 7) & ~size_t{7}, 0);
        }
    }
    if (ids.size() > UINT32_MAX)
        throw std::invalid_argument("stack-map record count exceeds u32 range");
    Bytes bytes{3, 0, 0, 0}; // LLVM stack map version 3 and reserved fields
    fixed(bytes, functions.size(), 4, big);
    fixed(bytes, 0, 4, big); // no large constants
    fixed(bytes, ids.size(), 4, big);
    bytes.insert(bytes.end(), table.begin(), table.end());
    bytes.insert(bytes.end(), records.begin(), records.end());
    auto value = section(".llvm_stackmaps", bytes);
    put(value.get(), "version", integer(3));
    put(value.get(), "record_count", integer(ids.size()));
    return value;
}

inline Value gc_metadata(Text op, Node source)
{
    if (op == "emit_safepoint_poll") {
        const auto ready = get(source, "call_safe");
        if (text(get(source, "abi")) != "amd64-sysv" || !ready ||
            ready->kind != MLVM_K_BOOL || !ready->as.boolean)
            throw std::invalid_argument("call-based GC poll requires a validated AMD64 SysV safepoint");
        auto code = array();
        push(code.get(), string("call " + std::string(jump_symbol(get(source, "poll_symbol")))));
        auto value = encode_amd64(std::move(code));
        put(value.get(), "resume_offset", integer(5));
        return value;
    }
    const auto width = get(source, "pointer_size");
    const auto pointer_size = width ? number(width, "pointer_size") : 8;
    if (pointer_size != 4 && pointer_size != 8)
        throw std::invalid_argument("pointer_size must be 4 or 8");
    if (op == "emit_stack_map")
        return stackmap(source, static_cast<unsigned>(pointer_size));

    const auto locations = gc_locations(source, static_cast<unsigned>(pointer_size));
    auto value = object();
    auto roots = array();
    auto bytes = array();
    unsigned bitmap = 0;
    for (size_t i = 0; i < locations.size(); ++i) {
        const auto &location = locations[i];
        if (location.reference) {
            auto root = object();
            put(root.get(), "name", string(location.name));
            put(root.get(), "kind", string(location.indirect ? "stack" : "register"));
            put(root.get(), "dwarf_register", integer(location.reg));
            put(root.get(), "offset", integer(location.offset));
            push(roots.get(), std::move(root));
            bitmap |= 1u << (i % 8);
        }
        if (i % 8 == 7 || i + 1 == locations.size()) {
            push(bytes.get(), integer(bitmap));
            bitmap = 0;
        }
    }
    put(value.get(), "pointer_size", integer(pointer_size));
    if (op == "emit_gc_roots")
        put(value.get(), "roots", std::move(roots));
    else {
        put(value.get(), "bits", std::move(bytes));
        put(value.get(), "location_count", integer(locations.size()));
    }
    return value;
}

} // namespace mlvm::ilkern::detail::generator_sections
