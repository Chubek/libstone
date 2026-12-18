#pragma once

#include "MetaClass.hpp"

namespace firestone::meta {

// A named initializer. Both the identifier's scope and spelling must match.
using MetaBinding = std::pair<Syntax, Syntax>;

// A macro-time value with an owned schema and one Syntax value per field.
class MetaObject {
public:
    // Explicit bindings override defaults. Unknown, duplicate, malformed and
    // missing required bindings throw std::invalid_argument.
    explicit MetaObject(MetaClass schema, std::vector<MetaBinding> bindings = {})
        : schema_(std::move(schema)) {
        std::vector<std::optional<Syntax>> bound_values(schema_.fields().size());
        for (auto& [name, value] : bindings) {
            auto index = schema_.field_index(name);
            if (!index) throw std::invalid_argument("unknown metadata field: " + name.text);
            auto& bound = bound_values[*index];
            if (bound) throw std::invalid_argument("duplicate metadata binding: " + name.text);
            validate_syntax(value);
            bound.emplace(std::move(value));
        }

        values_.reserve(bound_values.size());
        for (std::size_t index = 0; index < bound_values.size(); ++index) {
            auto& bound = bound_values[index];
            const auto& field = schema_.fields()[index];
            if (bound) values_.push_back(std::move(*bound));
            else if (field.default_value) values_.push_back(*field.default_value);
            else
                throw std::invalid_argument("missing metadata field: " + field.name.text);
        }
    }

    const MetaClass& schema() const noexcept { return schema_; }

    // Unknown names return nullptr; malformed names throw std::invalid_argument.
    const Syntax* find(const Syntax& name) const {
        auto index = schema_.field_index(name);
        return index ? &values_[*index] : nullptr;
    }

    // (meta-object class-name (meta-field field-name value) ...)
    // The fields appear in schema order, regardless of initializer order.
    Syntax reflect() const {
        SyntaxList children{schema_.name()};
        for (std::size_t index = 0; index < values_.size(); ++index) {
            children.push_back(Syntax::form("meta-field", {
                schema_.fields()[index].name, values_[index]
            }));
        }
        return Syntax::form("meta-object", std::move(children));
    }

private:
    MetaClass schema_;
    SyntaxList values_;
};

} // namespace firestone::meta
