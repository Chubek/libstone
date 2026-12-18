#pragma once

#include "MetaObject.hpp"

namespace firestone::meta {

// A structural requirement on a macro-time schema. Extra fields are allowed.
class Protocol {
public:
    // Malformed names and duplicate requirements throw std::invalid_argument.
    explicit Protocol(Syntax name, SyntaxList required_fields = {}, Macro expansion = {})
        : name_(std::move(name)), required_fields_(std::move(required_fields)),
          expansion_(std::move(expansion)) {
        meta_detail::validate_metadata_name(name_);
        for (auto field = required_fields_.cbegin(); field != required_fields_.cend(); ++field) {
            meta_detail::validate_metadata_name(*field);
            if (std::find(required_fields_.cbegin(), field, *field) != field)
                throw std::invalid_argument("duplicate protocol requirement: " + field->text);
        }
    }

    const Syntax& name() const noexcept { return name_; }
    const SyntaxList& required_fields() const noexcept { return required_fields_; }

    bool matches(const MetaClass& schema) const {
        return std::all_of(required_fields_.begin(), required_fields_.end(),
                           [&schema](const Syntax& field) {
                               return schema.field_index(field).has_value();
                           });
    }

    // (protocol protocol-name required-field ...)
    Syntax reflect() const {
        SyntaxList children{name_};
        children.insert(children.end(), required_fields_.begin(), required_fields_.end());
        return Syntax::form("protocol", std::move(children));
    }

    // An absent callback, a schema mismatch, or a callback decline returns
    // nullopt. Otherwise the callback receives the reflected object and the
    // caller's context. Callback exceptions and invalid results propagate.
    std::optional<Syntax> expand(const MetaObject& object, ExpansionContext& context) const {
        if (!expansion_ || !matches(object.schema())) return std::nullopt;
        auto result = expansion_(object.reflect(), context);
        if (result) validate_syntax(*result);
        return result;
    }

private:
    Syntax name_;
    SyntaxList required_fields_;
    Macro expansion_;
};

} // namespace firestone::meta
