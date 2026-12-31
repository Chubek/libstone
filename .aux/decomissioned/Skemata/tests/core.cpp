#include "skemata/skemata.hpp"

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

template <typename Function>
void require_error(Function function, std::string_view message) {
    try {
        function();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(std::string(message));
}

void exercise() {
    const auto format = skemata::parse(R"skml(
        format smoke {
            schema = "scalar";
            codec = "identity";
            validator = "validate_smoke";
            binding = "generate_smoke";
        }
    )skml");
    require(format.name == "smoke", "format name was lost");
    require(format.aspects.at("schema") == "scalar", "schema was lost");
    skemata::validate_format(format);

    const auto ir = skemata::lower_ir(format);
    require(ir.find("smoke") != std::string::npos, "IR omitted format name");
    require(ir.find("identity") != std::string::npos, "IR omitted codec value");
    require(ir == skemata::lower_ir(format), "IR is not deterministic");

    const auto full = skemata::parse(R"skml(
        format full {
            data_model = "data"; schema = "schema"; serialization = "encode";
            deserialization = "decode"; codec = "codec"; validator = "validate";
            wire_format = "wire"; payload = "payload"; envelope = "envelope";
            frame = "frame"; protocol = "protocol"; container = "container";
            idl = "IDL"; binding = "binding";
        }
    )skml");
    const auto full_ir = skemata::lower_ir(full);
    for (const auto& entry : full.aspects) {
        require(full_ir.find("\"op\":\"" + entry.first + '"') != std::string::npos,
                "IR omitted a recognized DX-A aspect");
    }

    require_error([] { skemata::parse(R"(format broken { schema = "scalar" })"); },
                  "missing semicolon was accepted");
    require_error([] {
        skemata::parse(R"(format duplicate { schema = "x"; schema = "y"; })");
    }, "duplicate aspect was accepted");
    require_error([] {
        skemata::validate_format(skemata::parse(R"(format bad { unknown = "x"; })"));
    }, "unknown aspect was accepted");
    require_error([] {
        skemata::validate_format({"bad", {{"schema", "\xed\xa0\x80"}}});
    }, "a UTF-8 encoded surrogate was accepted");

    using skemata::Action;
    skemata::Engine engine;
    const std::string bytes("a\0b\xff", 4);
    require_error([&] { engine.run(Action::serialize, format, bytes); },
                  "core supplied an implicit codec");
    engine.register_operation("identity",
        [](Action action, const skemata::Format& spec, std::string_view input) {
            require(action == Action::serialize || action == Action::deserialize,
                    "codec called for an unrelated action");
            require(spec.name == "smoke", "operation did not receive the format");
            return std::string(input);
        });
    require(engine.run(Action::serialize, format, bytes) == bytes, "bytes changed during serialization");
    require(engine.run(Action::deserialize, format, bytes) == bytes, "bytes changed during deserialization");
    require_error([&] { engine.run(Action::validate, format, bytes); },
                  "validation fell back to the codec");
}

} // namespace

int main() {
    try {
        exercise();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
