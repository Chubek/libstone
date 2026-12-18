#pragma once

#include "Common.hpp"

#include <algorithm>

namespace firestone::meta {

namespace meta_detail {

inline void validate_metadata_name(const Syntax& name) {
    if (name.kind != SyntaxKind::identifier)
        throw std::invalid_argument("metadata name must be an identifier");
    validate_syntax(name);
}

} // namespace meta_detail

struct MetaField {
    Syntax name;
    std::optional<Syntax> default_value = std::nullopt; // Absent means required.
};

// A macro-time field schema in declaration order. Names compare by spelling
// and scope. Construction rejects malformed names/defaults and duplicate fields
// with std::invalid_argument.
class MetaClass {
public:
    explicit MetaClass(Syntax name, std::vector<MetaField> fields = {})
        : name_(std::move(name)), fields_(std::move(fields)) {
        meta_detail::validate_metadata_name(name_);
        for (auto field = fields_.cbegin(); field != fields_.cend(); ++field) {
            meta_detail::validate_metadata_name(field->name);
            if (find_field(fields_.cbegin(), field, field->name) != field)
                throw std::invalid_argument("duplicate metadata field: " + field->name.text);
            if (field->default_value) validate_syntax(*field->default_value);
        }
    }

    const Syntax& name() const noexcept { return name_; }
    const std::vector<MetaField>& fields() const noexcept { return fields_; }

    // Unknown names return nullopt; malformed names throw std::invalid_argument.
    std::optional<std::size_t> field_index(const Syntax& name) const {
        meta_detail::validate_metadata_name(name);
        auto field = find_field(fields_.cbegin(), fields_.cend(), name);
        if (field == fields_.cend()) return std::nullopt;
        return static_cast<std::size_t>(field - fields_.cbegin());
    }

    // (meta-class class-name (meta-field field-name [default]) ...)
    Syntax reflect() const {
        SyntaxList children{name_};
        for (const auto& field : fields_) {
            SyntaxList declaration{field.name};
            if (field.default_value) declaration.push_back(*field.default_value);
            children.push_back(Syntax::form("meta-field", std::move(declaration)));
        }
        return Syntax::form("meta-class", std::move(children));
    }

private:
    using FieldIterator = std::vector<MetaField>::const_iterator;

    static FieldIterator find_field(FieldIterator first, FieldIterator last, const Syntax& name) {
        return std::find_if(first, last, [&name](const MetaField& field) {
            return field.name == name;
        });
    }

    Syntax name_;
    std::vector<MetaField> fields_;
};

} // namespace firestone::meta
