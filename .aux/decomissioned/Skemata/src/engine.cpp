#include "skemata/skemata.hpp"

#include <stdexcept>
#include <utility>

namespace skemata {

void Engine::register_operation(std::string name, Operation operation)
{
    if (name.empty()) {
        throw std::invalid_argument("operation name must not be empty");
    }
    if (!operation) {
        throw std::invalid_argument("operation '" + name + "' has no callback");
    }

    const auto [position, inserted] =
        operations_.try_emplace(std::move(name), std::move(operation));
    if (!inserted) {
        throw std::invalid_argument("operation '" + position->first +
                                    "' is already registered");
    }
}

std::string Engine::run(Action action, const Format& format, std::string_view input) const
{
    validate_format(format);

    std::string key;
    switch (action) {
    case Action::serialize:
        key = "serialization";
        break;
    case Action::deserialize:
        key = "deserialization";
        break;
    case Action::validate:
        key = "validator";
        break;
    case Action::generate:
        key = "binding";
        break;
    default:
        throw std::invalid_argument("unknown Skemata action");
    }

    const bool allow_codec = action == Action::serialize || action == Action::deserialize;
    auto selection = format.aspects.find(key);
    if (selection == format.aspects.end() && allow_codec) {
        selection = format.aspects.find("codec");
    }
    if (selection == format.aspects.end()) {
        throw std::runtime_error("format '" + format.name + "' has no '" + key +
                                 "'" + (allow_codec ? " or 'codec'" : "") + " aspect");
    }

    const auto operation = operations_.find(selection->second);
    if (operation == operations_.end()) {
        throw std::runtime_error("format '" + format.name + "' aspect '" +
                                 selection->first + "' refers to unregistered operation '" +
                                 selection->second + "'");
    }
    return operation->second(action, format, input);
}

} // namespace skemata
