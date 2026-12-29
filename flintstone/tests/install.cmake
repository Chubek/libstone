string(RANDOM LENGTH 8 ALPHABET abcdef0123456789 suffix)
set(prefix "${PREFIX_ROOT}/install-${suffix}")
set(relocated "${PREFIX_ROOT}/relocated-${suffix}")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BINARY}" --prefix "${prefix}"
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Installation failed: ${output}\n${error}")
endif()
file(RENAME "${prefix}" "${relocated}")
if(BUILD_TOOLS AND NOT IS_ABSOLUTE "${BINDIR}")
  execute_process(COMMAND "${relocated}/${BINDIR}/flintstone${EXECUTABLE_SUFFIX}" --optimize
    --run affine --arg 10 "${SOURCE}/examples/affine.flint"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT status EQUAL 0 OR NOT output STREQUAL "42\n")
    message(FATAL_ERROR "Relocated CLI optimization failed: ${output}\n${error}")
  endif()
endif()
set(consumer "${PREFIX_ROOT}/consumer-${suffix}")
file(MAKE_DIRECTORY "${consumer}")
file(WRITE "${consumer}/CMakeLists.txt" "cmake_minimum_required(VERSION 3.20)\nproject(InstalledConsumer LANGUAGES C CXX)\nfind_package(Flintstone CONFIG REQUIRED COMPONENTS core native codegen)\nadd_executable(consumer main.cpp c.c)\ntarget_link_libraries(consumer PRIVATE Flintstone::native Flintstone::codegen)\n")
if(BUILD_SDK)
  file(APPEND "${consumer}/CMakeLists.txt"
    "find_package(Flintstone CONFIG REQUIRED COMPONENTS sdk)\ninclude(\"${SOURCE}/tests/sdk.cmake\")\nflintstone_sdk_smoke(sdk_consumer \"${SOURCE}/tests/sdk.cpp\")\n")
endif()
file(WRITE "${consumer}/c.c" [=[
#include <Flintstone.h>
int c_header(void) {
  const size_t count = flintstone_binding_target_count();
  return count > 0 && flintstone_binding_target_at(count - 1) != NULL &&
         flintstone_binding_target_at(count) == NULL;
}
]=])
file(WRITE "${consumer}/main.cpp" [=[
#include <Flintstone.hpp>
#include <targets/Native.hpp>
#include <targets/Firestone.hpp>
#include <frontend/visitor.hpp>
#include <iostream>
extern "C" int c_header(void);
int main() {
  flintstone::Registry registry;
  auto module = flintstone::parse("module m level core {import \"math\";func @f()->i32{^e:%x:i32=func.call(6:i32,7:i32) attrs {callee=\"std.math.max_i32\";};%r:i32=arith.mul(%x,6:i32);func.return(%r);}}");
  flintstone::resolve_imports(module, registry);
  domsymas::Builder bank;
  auto scalar = flintstone::parse("module m level core {func @f()->i32 {^e:func.return(42:i32);}}");
  flintstone::FirestoneTarget target;
  firestone::isel::Rule rule;
  rule.name = "literal"; rule.instruction = "IMM";
  rule.pattern = firestone::rewrite::parse("constant");
  target.rules.add(rule);
  target.registers = firestone::regalloc::Machine::uniform(1);
  if (!flintstone::plan_firestone(scalar, scalar.function("f"), registry, target).allocation.feasible) return 1;
  if (!c_header() || std::get<std::int64_t>(flintstone::execute(module,registry,"f")) != 42) return 1;
  return 0;
}
]=])
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${consumer}" -B "${consumer}/build"
  "-DCMAKE_PREFIX_PATH=${relocated}" "-DCMAKE_C_COMPILER=${CC}" "-DCMAKE_CXX_COMPILER=${CXX}"
  "-DCMAKE_C_FLAGS=${C_FLAGS}" "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}" "-DCMAKE_EXE_LINKER_FLAGS=${LINK_FLAGS}"
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Relocated package configuration failed: ${output}\n${error}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${consumer}/build" --parallel 2
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Installed consumer build failed: ${output}\n${error}")
endif()
execute_process(COMMAND "${consumer}/build/consumer" RESULT_VARIABLE status ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Installed consumer execution failed: ${error}")
endif()
if(BUILD_SDK)
  execute_process(COMMAND "${consumer}/build/sdk_consumer" "${relocated}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "Relocated SDK execution failed: ${output}\n${error}")
  endif()
endif()
