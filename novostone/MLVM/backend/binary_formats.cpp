#include "detail.hpp"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <map>
#include <set>
#include <utility>

namespace mlvm::bekern::detail {
namespace {

bool is_object(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_OBJECT;
}

bool is_array(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_ARRAY;
}

Value strings(std::initializer_list<std::string_view> values)
{
    auto result = array();
    for (auto value : values)
        push(result.get(), string(value));
    return result;
}

Value string_fields(std::initializer_list<std::pair<std::string_view, std::string_view>> values)
{
    auto result = object();
    for (const auto &[key, value] : values)
        put(result.get(), key, string(value));
    return result;
}

const mlvm_k_value *format_specs()
{
    static const Value specs = [] {
        auto formats = object();
#include "binary_format_facts.inc"
        return formats;
    }();
    return specs.get();
}

const mlvm_k_value *pick(const mlvm_k_value *value, std::string_view key,
                         std::string_view alias)
{
    if (const auto *field = get(value, key))
        return field;
    return get(value, alias);
}

template<typename MakeValue>
void set_default(mlvm_k_value *record, std::string_view key, MakeValue make_value)
{
    if (!get(record, key))
        put(record, key, make_value());
}

std::string ascii_case(std::string value, bool upper)
{
    for (auto &character : value) {
        if (upper && character >= 'a' && character <= 'z')
            character -= 'a' - 'A';
        else if (!upper && character >= 'A' && character <= 'Z')
            character += 'a' - 'A';
    }
    return value;
}

std::string quoted(std::string_view value)
{
    const char quote = value.find('\'') != value.npos && value.find('"') == value.npos ? '"' : '\'';
    std::string result(1, quote);
    for (unsigned char character : value) {
        if (character == '\\' || character == quote) {
            result += '\\';
            result += static_cast<char>(character);
        } else if (character == '\n') {
            result += "\\n";
        } else if (character == '\r') {
            result += "\\r";
        } else if (character == '\t') {
            result += "\\t";
        } else if (character < 32 || character == 127) {
            constexpr std::string_view hex = "0123456789abcdef";
            result += "\\x";
            result += hex[character / 16];
            result += hex[character % 16];
        } else {
            result += static_cast<char>(character);
        }
    }
    result += quote;
    return result;
}

std::string python_string(const mlvm_k_value *value, bool repr = false)
{
    if (!value)
        return "None";
    switch (value->kind) {
    case MLVM_K_NULL:
        return "None";
    case MLVM_K_BOOL:
        return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER:
        return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        // Python switches to scientific notation outside this range.
        const auto magnitude = value->as.number < 0 ? -value->as.number : value->as.number;
        const auto format = magnitude != 0 && (magnitude < 1e-4 || magnitude >= 1e16)
                            ? std::chars_format::scientific : std::chars_format::fixed;
        char buffer[64];
        const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value->as.number, format);
        std::string result(buffer, converted.ptr);
        if (result.find_first_of(".einf") == result.npos)
            result += ".0";
        return result;
    }
    case MLVM_K_STRING:
        return repr ? quoted(text(value)) : std::string(text(value));
    case MLVM_K_ARRAY: {
        std::string result = "[";
        for (const auto *item : items(value)) {
            if (result.size() > 1)
                result += ", ";
            result += python_string(item, true);
        }
        return result + ']';
    }
    case MLVM_K_OBJECT: {
        std::string result = "{";
        for (size_t i = 0; i < value->as.object.len; ++i) {
            if (i)
                result += ", ";
            result += quoted(value->as.object.keys[i]) + ": " +
                      python_string(value->as.object.values[i], true);
        }
        return result + '}';
    }
    }
    throw std::invalid_argument("invalid value kind");
}

std::vector<const mlvm_k_value *> bfd_items(const mlvm_k_value *value)
{
    // BFD wraps every supplied non-list, including explicit null.
    if (value && !is_array(value))
        return {value};
    return items(value);
}

Value named_record(const mlvm_k_value *value, std::string_view key = "name")
{
    if (is_object(value))
        return clone(value);
    auto record = object();
    put(record.get(), key, string(python_string(value)));
    return record;
}

Value counted(std::string_view key, Value records)
{
    auto result = object();
    put(result.get(), "count", integer(records->as.array.len));
    put(result.get(), key, std::move(records));
    return result;
}

Value relocation_records(const mlvm_k_value *payload)
{
    auto relocations = array();
    const auto *entries = pick(payload, "relocations", "jumps");
    if (!is_array(entries))
        return relocations;
    for (const auto *entry : items(entries)) {
        auto record = named_record(entry, "type");
        const auto *kind = pick(record.get(), "type", "name");
        const auto name = ascii_case(kind ? python_string(kind) : "", true);
        const auto contains = [&name](std::string_view part) {
            return name.find(part) != name.npos;
        };
        bool pcrel = false;
        int bits = 0;
        std::string_view half;
        if (contains("PCREL") || contains("PC32") || contains("PREL") ||
            contains("REL32") || contains("GOTPC")) {
            pcrel = true;
            bits = 32;
        } else if (contains("CALL") || contains("JUMP") || contains("BRANCH") ||
                   contains("REL24") || contains("WDISP")) {
            pcrel = true;
            bits = 26;
        } else if (contains("ABS64") || (name.starts_with("R_") && contains("64"))) {
            bits = 64;
        } else if (contains("HI20") || contains("HI16") || contains("HA")) {
            bits = 16;
            half = "high";
        } else if (contains("LO12") || contains("LO16") || contains("_LO")) {
            bits = 12;
            half = "low";
        } else if (contains("32")) {
            bits = 32;
        }
        set_default(record.get(), "order", [&] { return integer(relocations->as.array.len); });
        set_default(record.get(), "pcrel", [&] { return boolean(pcrel); });
        set_default(record.get(), "bits", [&] { return integer(bits); });
        if (!half.empty())
            set_default(record.get(), "half", [&] { return string(half); });
        push(relocations.get(), std::move(record));
    }
    return relocations;
}

Value arch_format(std::string_view arch, const mlvm_k_value *spec,
                  std::string_view operation, const mlvm_k_value *payload)
{
    const auto *container = get(spec, "native_container");
    const auto canonical = items(get(spec, "sections"));
    const auto *sections = get(payload, "sections");

    if (operation == "describe_format") {
        auto result = object();
        put(result.get(), "architecture", string(arch));
        put(result.get(), "format", clone(spec));
        return result;
    }
    if (operation == "encode_relocation") {
        auto result = counted("relocations", relocation_records(payload));
        put(result.get(), "architecture", string(arch));
        return result;
    }
    if (operation == "plan_sections") {
        auto plan = array();
        std::set<std::string> requested;
        if (is_array(sections)) {
            for (const auto *entry : items(sections)) {
                const auto name = python_string(is_object(entry) ? get(entry, "name") : entry);
                requested.insert(name);
                push(plan.get(), string_fields({{"name", name}, {"flags", "alloc"}}));
            }
        }
        for (const auto *entry : canonical) {
            const auto name = text(entry);
            if (!requested.contains(std::string(name))) {
                const auto flags = name == ".bss" ? "alloc+write+nobits" : "alloc";
                push(plan.get(), string_fields({{"name", name}, {"flags", flags}}));
            }
        }
        auto result = counted("sections", std::move(plan));
        put(result.get(), "format", clone(container));
        put(result.get(), "alignment", integer(text(container) == "wasm" ? 1 : 8));
        return result;
    }
    if (operation == "map_sections") {
        auto mapped = array();
        const auto *entries = pick(payload, "section_map", "sections");
        if (is_array(entries)) {
            for (const auto *entry : items(entries)) {
                auto record = named_record(entry);
                put(record.get(), "container", clone(container));
                push(mapped.get(), std::move(record));
            }
        }
        return counted("section_map", std::move(mapped));
    }
    if (operation != "validate_object" && operation != "emit_object")
        return {};
    // The source emitter rejects its default generator as a non-sequence.
    if ((sections || operation == "emit_object") && !is_array(sections))
        throw std::invalid_argument("'sections' must be a sequence");
    if (operation == "validate_object") {
        auto result = object();
        auto issues = array();
        std::set<std::string_view> known{".text", ".data", ".bss", ".rodata"};
        for (const auto *entry : canonical)
            known.insert(text(entry));
        for (const auto *entry : items(sections)) {
            const auto *field = is_object(entry) ? get(entry, "name") : entry;
            const auto name = field ? python_string(field) : "";
            if (!name.empty() && !known.contains(name) &&
                !get(get(spec, "special_sections"), name)) {
                const auto message = std::string(arch) + ": section " + name +
                                     " is not in the canonical layout";
                push(issues.get(), string_fields({
                    {"section", name}, {"severity", "warning"}, {"message", message},
                }));
            }
        }
        put(result.get(), "valid", boolean(issues->as.array.len == 0));
        put(result.get(), "issues", std::move(issues));
        return result;
    }

    auto result = counted("sections", clone(sections));
    put(result.get(), "container", clone(container));
    put(result.get(), "relocations", clone(get(spec, "relocations")));
    return result;
}

std::string bfd_name(std::string_view arch, std::string_view container,
                     const mlvm_k_value *spec)
{
    if (container != "elf")
        return std::string(container == "pe" ? "pei" : container) + "-" + std::string(arch);
    const auto *elf = get(spec, "elf");
    const auto bits = text(get(elf, "class"), "ELF64").ends_with("64") ? "64" : "32";
    const auto endianness = ascii_case(std::string(text(get(elf, "endianness"))), false);
    const auto endian = endianness.find("big") != endianness.npos ? "big" : "little";
    if (arch == "amd64")
        arch = "x86-64";
    else if (arch == "arm32")
        arch = "arm";
    else if (arch == "riscv64")
        arch = "riscv";
    return std::string("elf") + bits + "-" + endian + std::string(arch);
}

const mlvm_k_value *bfd_targets()
{
    static const Value targets = [] {
        auto records = array();
        const auto *specs = format_specs();
        for (size_t index = 0; index < specs->as.object.len; ++index) {
            const std::string_view arch = specs->as.object.keys[index];
            const auto *spec = specs->as.object.values[index];
            for (const auto *entry : items(get(spec, "containers"))) {
                const auto container = text(entry);
                auto record = string_fields({
                    {"name", bfd_name(arch, container, spec)},
                    {"arch", arch},
                    {"container", container},
                });
                put(record.get(), "native", boolean(container == text(get(spec, "native_container"))));
                const auto *details = pick(spec, container == "mach-o" ? "mach_o" : container, "elf");
                put(record.get(), "machine", clone(get(details, "machine")));
                push(records.get(), std::move(record));
            }
        }
        return records;
    }();
    return targets.get();
}

const mlvm_k_value *select_target(const mlvm_k_value *payload)
{
    const auto selector = [payload](std::string_view key, std::string_view alias) {
        const auto *value = pick(payload, key, alias);
        return value ? ascii_case(python_string(value), false) : std::string();
    };
    const auto requested = selector("target", "bfd_target");
    const auto arch = selector("arch", "architecture");
    const auto container = selector("container", "format");
    const mlvm_k_value *native = nullptr;
    for (const auto *candidate : items(bfd_targets())) {
        const auto candidate_arch = text(get(candidate, "arch"));
        if (!requested.empty() &&
            (requested == text(get(candidate, "name")) || requested == candidate_arch))
            return candidate;
        if (!arch.empty() && arch == candidate_arch) {
            if (container.empty() || container == text(get(candidate, "container")))
                return candidate;
            if (get(candidate, "native")->as.boolean)
                native = candidate;
        }
    }
    if (native)
        return native;
    const auto &unknown = !requested.empty() ? requested : !arch.empty() ? arch : container;
    throw std::invalid_argument(quoted("unknown BFD target: " + unknown));
}

Value bfd_section_plan(const mlvm_k_value *payload, const mlvm_k_value *spec,
                       const mlvm_k_value *mapped_target = nullptr)
{
    auto sections = array();
    const auto *requested = get(payload, "sections");
    if (!requested)
        requested = get(spec, "sections");
    for (const auto *item : bfd_items(requested)) {
        auto section = named_record(item);
        const auto *name = get(section.get(), "name");
        if (!name)
            throw std::invalid_argument("'name'");
        const bool code = text(name) == ".text";
        set_default(section.get(), "index", [&] { return integer(sections->as.array.len); });
        set_default(section.get(), "alignment", [&] { return integer(code ? 16 : 8); });
        set_default(section.get(), "flags", [&] { return string(code ? "alloc+exec" : "alloc"); });
        if (mapped_target) {
            put(section.get(), "container", clone(get(mapped_target, "container")));
            put(section.get(), "bfd_target", clone(get(mapped_target, "name")));
        }
        push(sections.get(), std::move(section));
    }
    return sections;
}

Value bfd_relocation_plan(const mlvm_k_value *payload, const mlvm_k_value *spec)
{
    const auto known = items(get(spec, "relocations"));
    const auto first = known.empty() ? std::string_view("R_ABS") : text(known.front());
    const auto default_type = first.substr(0, first.find(' '));
    auto relocations = array();
    for (const auto *entry : bfd_items(get(payload, "relocations"))) {
        auto record = named_record(entry, "type");
        set_default(record.get(), "index", [&] { return integer(relocations->as.array.len); });
        set_default(record.get(), "section", [] { return string(".text"); });
        set_default(record.get(), "offset", [] { return integer(0); });
        set_default(record.get(), "type", [&] { return string(default_type); });
        push(relocations.get(), std::move(record));
    }
    return relocations;
}

Value bfd_symbol_index(const mlvm_k_value *payload)
{
    auto symbols = array();
    for (const auto *entry : bfd_items(get(payload, "symbols"))) {
        auto symbol = named_record(entry);
        set_default(symbol.get(), "index", [&] { return integer(symbols->as.array.len); });
        set_default(symbol.get(), "binding", [] { return string("local"); });
        set_default(symbol.get(), "section", [] { return string(".text"); });
        set_default(symbol.get(), "value", [] { return integer(0); });
        push(symbols.get(), std::move(symbol));
    }
    return symbols;
}

const mlvm_k_value *symbol_name(const mlvm_k_value *symbol)
{
    const auto *name = get(symbol, "name");
    if (!name)
        throw std::invalid_argument("'name'");
    return name;
}

std::vector<std::string> undefined_names(const mlvm_k_value *undefined)
{
    std::vector<std::string> names;
    if (!undefined)
        return names;
    if (is_array(undefined)) {
        for (const auto *entry : items(undefined))
            names.push_back(python_string(entry));
    } else if (is_object(undefined)) {
        for (size_t i = 0; i < undefined->as.object.len; ++i)
            names.emplace_back(undefined->as.object.keys[i]);
    } else if (undefined->kind == MLVM_K_STRING) {
        auto characters = text(undefined);
        while (!characters.empty()) {
            size_t bytes = 1;
            while (bytes < characters.size() &&
                   (static_cast<unsigned char>(characters[bytes]) & 0xc0) == 0x80)
                ++bytes;
            names.emplace_back(characters.substr(0, bytes));
            characters.remove_prefix(bytes);
        }
    } else {
        throw std::invalid_argument("'undefined' must be iterable");
    }
    return names;
}

Value resolve_symbols(const mlvm_k_value *symbols, const mlvm_k_value *undefined)
{
    std::set<std::string_view> defined_names;
    std::map<long double, const mlvm_k_value *> defined_numbers;
    bool defined_null = false;
    for (const auto *symbol : items(symbols)) {
        const auto *section = get(symbol, "section");
        const auto section_name = text(section);
        if (section->kind == MLVM_K_NULL || section_name == "UND" || section_name == "undefined")
            continue;
        if (is_array(section) || is_object(section))
            throw std::invalid_argument("BFD symbol section must be hashable");
        const auto *name = symbol_name(symbol);
        switch (name->kind) {
        case MLVM_K_NULL:
            defined_null = true;
            break;
        case MLVM_K_STRING:
            defined_names.insert(text(name));
            break;
        case MLVM_K_BOOL:
            defined_numbers.try_emplace(name->as.boolean, name);
            break;
        case MLVM_K_INTEGER:
            defined_numbers.try_emplace(name->as.integer, name);
            break;
        case MLVM_K_NUMBER:
            defined_numbers.try_emplace(name->as.number, name);
            break;
        default:
            throw std::invalid_argument("BFD symbol name must be hashable");
        }
    }
    auto unresolved_names = undefined_names(undefined);
    std::erase_if(unresolved_names, [&](const auto &name) { return defined_names.contains(name); });
    std::sort(unresolved_names.begin(), unresolved_names.end());

    if ((defined_null && (!defined_names.empty() || !defined_numbers.empty())) ||
        (!defined_names.empty() && !defined_numbers.empty()))
        throw std::invalid_argument("BFD symbol names must be comparable");
    auto defined = array();
    if (defined_null)
        push(defined.get(), clone(nullptr));
    for (const auto name : defined_names)
        push(defined.get(), string(name));
    for (const auto &[number, name] : defined_numbers)
        push(defined.get(), clone(name));
    auto unresolved = array();
    for (const auto &name : unresolved_names)
        push(unresolved.get(), string(name));
    auto result = object();
    put(result.get(), "defined", std::move(defined));
    put(result.get(), "unresolved", std::move(unresolved));
    return result;
}

Value bfd_archive(const mlvm_k_value *symbols, const mlvm_k_value *members)
{
    auto index = array();
    auto names = array();
    if (!members || (is_array(members) && members->as.array.len == 0))
        return index;
    for (const auto *symbol : items(symbols))
        push(names.get(), clone(symbol_name(symbol)));
    for (const auto *member : bfd_items(members)) {
        auto record = object();
        put(record.get(), "member", integer(index->as.array.len));
        put(record.get(), "name", string(python_string(member)));
        put(record.get(), "symbols", clone(names.get()));
        push(index.get(), std::move(record));
    }
    return index;
}

Value bfd_operation(std::string_view family, std::string_view operation,
                    const mlvm_k_value *payload)
{
    if (family == "bfd_targets" && operation == "list_bfd_targets")
        return counted("targets", clone(bfd_targets()));
    auto result = object();
    if (family == "bfd_targets") {
        if (operation != "select_bfd_target" && operation != "describe_bfd_target")
            return {};
        const auto *target = select_target(payload);
        if (operation == "describe_bfd_target") {
            const auto arch = text(get(target, "arch"));
            const auto alias = std::string(text(get(target, "container"))) + "-" + std::string(arch);
            put(result.get(), "aliases", strings({text(get(target, "name")), arch, alias}));
        }
        put(result.get(), "target", clone(target));
        return result;
    }
    if (family == "bfd_sections") {
        if (operation != "plan_bfd_sections" && operation != "map_bfd_sections" &&
            operation != "encode_bfd_relocations")
            return {};
        const auto *target = select_target(payload);
        const auto *spec = get(format_specs(), text(get(target, "arch")));
        if (operation == "encode_bfd_relocations")
            result = counted("relocations", bfd_relocation_plan(payload, spec));
        else if (operation == "map_bfd_sections")
            put(result.get(), "section_map", bfd_section_plan(payload, spec, target));
        else
            result = counted("sections", bfd_section_plan(payload, spec));
        put(result.get(), "target", clone(target));
        return result;
    }
    if (family == "bfd_symbols") {
        if (operation != "index_bfd_symbols" && operation != "resolve_bfd_symbols" &&
            operation != "plan_bfd_archive")
            return {};
        const auto *target = select_target(payload);
        auto symbols = bfd_symbol_index(payload);
        if (operation == "index_bfd_symbols")
            result = counted("symbols", std::move(symbols));
        else if (operation == "resolve_bfd_symbols")
            result = resolve_symbols(symbols.get(), get(payload, "undefined"));
        else
            put(result.get(), "archive_index", bfd_archive(symbols.get(), get(payload, "members")));
        put(result.get(), "target", clone(target));
        return result;
    }
    if (family == "bfd_object") {
        if (operation != "normalize_bfd_object" && operation != "summarize_bfd_object" &&
            operation != "plan_bfd_output")
            return {};
        const auto *target = select_target(payload);
        const auto *spec = get(format_specs(), text(get(target, "arch")));
        auto sections = bfd_section_plan(payload, spec);
        auto relocations = bfd_relocation_plan(payload, spec);
        auto symbols = bfd_symbol_index(payload);
        if (operation == "summarize_bfd_object") {
            put(result.get(), "target", clone(target));
            put(result.get(), "format", clone(get(target, "container")));
            put(result.get(), "sections", integer(sections->as.array.len));
            put(result.get(), "symbols", integer(symbols->as.array.len));
            put(result.get(), "relocations", integer(relocations->as.array.len));
            return result;
        }
        auto descriptor = object();
        put(descriptor.get(), "target", clone(target));
        put(descriptor.get(), "sections", std::move(sections));
        put(descriptor.get(), "relocations", std::move(relocations));
        put(descriptor.get(), "symbols", std::move(symbols));
        const auto *endianness = get(payload, "endianness");
        put(descriptor.get(), "endianness", endianness ? clone(endianness) : string("little"));
        put(descriptor.get(), "format", clone(get(target, "container")));
        put(result.get(), "object", std::move(descriptor));
        if (operation == "plan_bfd_output")
            put(result.get(), "write_order", strings({"header", "sections", "symbols",
                                                     "relocations", "string_tables"}));
        return result;
    }
    return {};
}

} // namespace

Value binary_formats(std::string_view name, std::string_view operation,
                     const mlvm_k_value *payload, const mlvm_k_value *)
{
    constexpr std::string_view prefix = "bekern.arch.";
    constexpr std::string_view suffix = "_binformat";
    if (!name.starts_with(prefix))
        return {};
    name.remove_prefix(prefix.size());
    if (name.starts_with("bfd_"))
        return bfd_operation(name, operation, payload);
    // These encoding kernels also advertise the shared relocation operation.
    if (operation == "encode_relocation" &&
        (name == "amdgpu_encoding" || name == "directx_encoding" ||
         name == "nvptx_encoding" || name == "spirv_encoding")) {
        const auto arch = name.substr(0, name.size() - std::string_view("_encoding").size());
        return arch_format(arch, get(format_specs(), arch), operation, payload);
    }
    if (!name.ends_with(suffix))
        return {};
    name.remove_suffix(suffix.size());
    if (const auto *spec = get(format_specs(), name))
        return arch_format(name, spec, operation, payload);
    return {};
}

} // namespace mlvm::bekern::detail
