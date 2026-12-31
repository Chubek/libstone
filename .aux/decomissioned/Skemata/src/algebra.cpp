#include "skemata/skemata.hpp"

#include "dxa_source.hpp"
#include "Frontend/Language.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace skemata {
namespace {

bool identifier_start(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
}

bool is_identifier(std::string_view name)
{
    return !name.empty() && identifier_start(name.front()) &&
        std::all_of(name.begin() + 1, name.end(), [](char ch) {
            return identifier_start(ch) || (ch >= '0' && ch <= '9');
        });
}

bool valid_utf8(std::string_view text)
{
    for (std::size_t offset = 0; offset < text.size();) {
        const auto first = static_cast<unsigned char>(text[offset++]);
        if (first < 0x80)
            continue;

        std::size_t remaining;
        std::uint32_t codepoint;
        std::uint32_t minimum;
        if (first >= 0xc2 && first <= 0xdf) {
            remaining = 1;
            codepoint = first & 0x1f;
            minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            remaining = 2;
            codepoint = first & 0x0f;
            minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            remaining = 3;
            codepoint = first & 0x07;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (remaining > text.size() - offset)
            return false;
        for (std::size_t end = offset + remaining; offset < end; ++offset) {
            const auto next = static_cast<unsigned char>(text[offset]);
            if ((next & 0xc0) != 0x80)
                return false;
            codepoint = (codepoint << 6) | (next & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff))
            return false;
    }
    return true;
}

const henpeck::LanguageModule& algebra()
{
    static const auto checked = henpeck::LanguageParser(detail::dxa_source).parse();
    return checked;
}

} // namespace

void validate_format(const Format& format)
{
    if (!is_identifier(format.name)) {
        throw std::runtime_error("invalid format name: '" + format.name + "'");
    }

    const auto& language = algebra().language;
    const auto& fields = language.constructor("exchange").fields;
    for (const auto& [key, value] : format.aspects) {
        if (std::none_of(fields.begin(), fields.end(), [&](const auto& field) {
                return field.name == key;
            })) {
            throw std::runtime_error("format '" + format.name +
                                     "' has unknown aspect '" + key + "'");
        }
        if (!valid_utf8(value))
            throw std::runtime_error("invalid UTF-8 in DX-A aspect '" + key + "'");
    }

    // Only the checked constructor shape and presence/nonemptiness bits enter
    // Henpeck. Caller strings are never inserted into its term syntax.
    std::string term = "exchange(";
    std::string_view empty_aspect;
    for (const auto& field : fields) {
        if (term.back() != '(') {
            term += ',';
        }
        const auto property = format.aspects.find(field.name);
        if (property == format.aspects.end()) {
            term += "absent()";
        } else if (property->second.empty()) {
            if (empty_aspect.empty()) {
                empty_aspect = field.name;
            }
            term += "present(false)";
        } else {
            term += "present(true)";
        }
    }
    term += ')';

    const auto result = henpeck::plugins::DSLGen(language).evaluate(term);
    if (result.value != henpeck::lp::Integer(1)) {
        if (!empty_aspect.empty()) {
            throw std::runtime_error("format '" + format.name +
                                     "' has empty aspect '" + std::string(empty_aspect) + "'");
        }
        throw std::runtime_error("invalid DX-A properties for format '" + format.name + "'");
    }
}

} // namespace skemata
