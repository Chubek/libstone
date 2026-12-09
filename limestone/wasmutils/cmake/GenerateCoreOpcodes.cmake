include_guard(GLOBAL)

# Register with the target that compiles WASM-Core-Opcodes.cpp. Each target
# owns its output so standalone builds and a combined build use the same rule.
function(wasmutils_generate_core_opcodes target)
  find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
  set(generator "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/generate_core2_opcodes.py")
  set(index "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/core2-opcodes.tsv")
  set(include_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/${target}")
  set(table "${include_dir}/wasmutils-generated/WASM-Core-Opcodes.inc")
  add_custom_command(
    OUTPUT "${table}"
    COMMAND "${Python3_EXECUTABLE}" -I -B "${generator}"
      --index "${index}" --output "${table}"
    DEPENDS "${generator}" "${index}"
    COMMENT "Generating WebAssembly Core 2.0 opcodes for ${target}"
    VERBATIM)
  target_sources(${target} PRIVATE "${table}")
  target_include_directories(${target} PRIVATE "${include_dir}")
endfunction()
