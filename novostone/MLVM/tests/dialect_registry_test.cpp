#include <MLVM/dialect/registry.hpp>

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

using mlvm::dialect::Registry;
using std::string_view;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void test_registration() {
    Registry registry;
    auto* handle = registry.native_handle();
    const char* pure[] = {"pure"};
    const char* invalid_effects[] = {"pure", "io"};
    const char* repeated_effects[] = {"read", "read"};
    const char* invalid_types[] = {nullptr};
    mlvm_dialect_operation operations[] = {
        {"calc.add", {}, {}, 0, 0, {pure, 1}},
        {"calc.load", {}, {}, 0, 0, {invalid_effects, 2}},
    };
    mlvm_dialect_descriptor descriptor{"calc", operations, 2};
    const char* diagnostic = nullptr;

    check(mlvm_dialect_registry_register(handle, &descriptor, &diagnostic) ==
          MLVM_DIALECT_INVALID && diagnostic, "mixed pure effect was accepted");
    check(!registry.find_dialect("calc") && !registry.find("calc.add"),
          "failed registration published a partial schema");
    operations[1].effects = {repeated_effects, 2};
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_INVALID, "duplicate effects were accepted");
    operations[1].effects = {};
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_INVALID, "missing effects were accepted");
    operations[1].effects = {pure, 1};
    operations[1].operands = {invalid_types, 1};
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_INVALID, "invalid type name was accepted");
    operations[1].operands = {};
    operations[1].name = "calc.add";
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_DUPLICATE, "duplicate operation was accepted");
    operations[1].name = "calculator.load";
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_INVALID, "operation from another namespace was accepted");
    operations[1].name = "calc.";
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_INVALID, "empty local operation name was accepted");
    operations[1].name = "calc.load";
    descriptor.namespace_name = "bad.namespace";
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_INVALID, "namespace with a dot was accepted");
    descriptor.namespace_name = "calc";
    check(mlvm_dialect_registry_register(handle, &descriptor, &diagnostic) ==
          MLVM_DIALECT_OK && !diagnostic, "valid schema could not be registered");
    check(mlvm_dialect_registry_register(handle, &descriptor, nullptr) ==
          MLVM_DIALECT_DUPLICATE, "duplicate namespace was accepted");
    const auto* schema = registry.find_dialect("calc");
    check(schema && schema->operation_count == 2 &&
          registry.find("calc.load") == &schema->operations[1], "lookup does not expose the registered schema");
    check(!registry.find("calc") && !registry.find("Calc.add"),
          "lookup accepted an unqualified or differently cased name");
}

void test_signature_and_lifetime() {
    Registry registry;
    {
        char namespace_name[] = "flow";
        char operation_name[] = "flow.read";
        char type_name[] = "ptr";
        char read_effect[] = "read";
        const char* operands[] = {type_name, "i64"};
        const char* results[] = {"i32"};
        const char* effects[] = {read_effect, "trap"};
        const mlvm_dialect_operation op{
            operation_name, {operands, 2}, {results, 1}, 1, 2, {effects, 2}
        };
        const mlvm_dialect_descriptor schema{namespace_name, &op, 1};
        check(mlvm_dialect_registry_register(registry.native_handle(), &schema, nullptr) ==
              MLVM_DIALECT_OK, "C descriptor registration failed");
        namespace_name[0] = operation_name[0] = type_name[0] = read_effect[0] = '_';
    }
    const auto* flow = registry.find_dialect("flow");
    const auto* read = registry.find("flow.read");
    check(flow && read && read == flow->operations &&
          string_view(read->effects.items[0]) == "read" &&
          string_view(read->effects.items[1]) == "trap", "registry did not retain an owned schema copy");

    registry.add({"flow_extra", {{"flow_extra.read", {}, {}, 0, 0, {"pure"}}}});
    check(registry.find_dialect("flow") == flow && registry.find("flow.read") == read &&
          registry.find("flow_extra.read"), "new registration invalidated an existing view");
    Registry moved = std::move(registry);
    check(moved.find("flow.read") == read, "moving the registry invalidated an existing view");

    const char* operands[] = {"ptr", "i64"};
    const char* results[] = {"i32"};
    mlvm_dialect_instance input{"flow.read", {operands, 2}, {results, 1}, 1, 2};
    const auto* handle = moved.native_handle();
    const char* diagnostic = nullptr;
    check(mlvm_dialect_registry_verify(handle, &input, &diagnostic) == MLVM_DIALECT_OK &&
          !diagnostic, "exact operation signature was rejected");
    std::swap(operands[0], operands[1]);
    check(mlvm_dialect_registry_verify(handle, &input, &diagnostic) == MLVM_DIALECT_MISMATCH &&
          diagnostic && string_view(diagnostic) == "operand signature mismatch",
          "reordered operands were accepted");
    std::swap(operands[0], operands[1]);
    input.results.count = 0;
    check(mlvm_dialect_registry_verify(handle, &input, nullptr) == MLVM_DIALECT_MISMATCH,
          "incorrect result arity was accepted");
    input.results = {nullptr, 1};
    check(mlvm_dialect_registry_verify(handle, &input, nullptr) == MLVM_DIALECT_INVALID,
          "missing result array was accepted");
    check(moved.verify({"flow.read", {"ptr", "i64"}, {"i64"}, 1, 2}) ==
          "result signature mismatch", "incorrect result type was accepted");
    check(moved.verify({"flow.read", {"ptr", "i64"}, {"i32"}, 0, 2}) ==
          "region count mismatch", "incorrect region count was accepted");
    check(moved.verify({"flow.read", {"ptr", "i64"}, {"i32"}, 1, 0}) ==
          "successor count mismatch", "incorrect successor count was accepted");
    check(moved.verify({"flow.read", {"ptr", "i64"}, {"i32"}, 1, 2}).empty(),
          "C++ verification failed for a C-registered schema");
    input.name = "flow.missing";
    input.results = {results, 1};
    check(mlvm_dialect_registry_verify(handle, &input, nullptr) == MLVM_DIALECT_NOT_FOUND,
          "unregistered operation was accepted");

    bool rejected = false;
    try {
        moved.add({std::string("new\0ns", 6), {}});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected && !moved.find_dialect("new") &&
          !moved.find(std::string("flow.read\0alias", 15)), "C++ API truncated an embedded NUL");
}

} // namespace

int main() {
    test_registration();
    test_signature_and_lifetime();
}
