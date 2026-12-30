#ifdef LAZULI_SDK_AMALGAMATED
#include "Lazuli.hpp"
#else
#include <lazuli/sdk.hpp>
#endif

#include <iostream>

namespace {

lazuli::Value greeting(lazuli::NativeContext&, const lazuli::Value& receiver,
                      const std::vector<lazuli::Value>& arguments, const lazuli::Value&) {
    lazuli::arity(arguments, 1, 1);
    return lazuli::Value::string(receiver.as_string() + ", " + arguments.front().as_string());
}

void set_greeting(const lazuli::Directive& directive, lazuli::DirectiveContext& context) {
    if (directive.target != "greeting" || !directive.value || !directive.params.empty()) {
        throw lazuli::Error("expected # {!host#greeting:\"text\"} in " +
                            std::string(context.source_name));
    }
    context.registry.constant("HOST_GREETING", lazuli::Value::string(*directive.value));
}

}

int main() try {
    const lazuli::sdk::Extension extensions[] = {{
        .install = [](lazuli::Registry& registry) {
            registry.feature("host_greetings", [](lazuli::Registry& feature) {
                feature.method("String", "host_greeting", greeting);
            });
        },
        .directives = {{"host", set_greeting}},
    }};
    auto ruby = lazuli::sdk::make_interpreter({}, extensions);
    const auto result = ruby->eval(R"ruby(
# {!host#greeting:"Hello"}
require "host_greetings"
HOST_GREETING.host_greeting("Ruby")
)ruby", "host_extension.rb");
    if (!result.is_string() || result.as_string() != "Hello, Ruby") {
        std::cerr << "Unexpected result: " << result.inspect() << '\n';
        return 1;
    }
    std::cout << result.as_string() << '\n';
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
