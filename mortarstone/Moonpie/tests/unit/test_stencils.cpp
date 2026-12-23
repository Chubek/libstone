#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "moonpie/stencils/loader.hpp"

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_builtin_symbol_catalog_is_complete() {
    const auto names = moonpie::stencils::builtin_stencil_symbols();
    require(names.size() == 10, "builtin stencil catalog should list all shipped stencils");
    require(names[0] == "moonpie_stencil_fast_add", "catalog should keep arithmetic stencil first");
    require(names[9] == "moonpie_stencil_process_run", "catalog should include process stencil");
}

void test_compiled_object_exports_required_symbols() {
    const std::filesystem::path object_file =
        std::string{MOONPIE_BUILD_ROOT} + "/stencils/CMakeFiles/stencils.dir/ffi-library.c.o";
    const auto ffi_lookup = moonpie::stencils::load_stencil(object_file.string(), "moonpie_stencil_ffi_lookup");
    require(!ffi_lookup.code.empty(), "ffi lookup stencil should be extractable from compiled object");

    const std::filesystem::path process_object =
        std::string{MOONPIE_BUILD_ROOT} + "/stencils/CMakeFiles/stencils.dir/process.c.o";
    const auto process_run = moonpie::stencils::load_stencil(process_object.string(), "moonpie_stencil_process_run");
    require(!process_run.code.empty(), "process stencil should be extractable from compiled object");
}

} // namespace

int main() {
    try {
        test_builtin_symbol_catalog_is_complete();
        test_compiled_object_exports_required_symbols();
        std::cout << "stencil tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stencil test failure: " << error.what() << '\n';
        return 1;
    }
}
