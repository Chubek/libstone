function(run)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE status)
  if(NOT status STREQUAL "0")
    message(FATAL_ERROR "${status}: ${ARGV}")
  endif()
endfunction()

set(config_arg)
set(ctest_config_arg)
if(NOT CONFIG STREQUAL "")
  set(config_arg --config "${CONFIG}")
  set(ctest_config_arg -C "${CONFIG}")
endif()
set(prefix "${WORK}/prefix")
run("${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${prefix}" ${config_arg})
run("${CMAKE_COMMAND}" -S "${SOURCE}/tests/consumer" -B "${WORK}/consumer"
    "-DCMAKE_PREFIX_PATH=${prefix}" "-DCMAKE_C_COMPILER=${CC}"
    "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_C_FLAGS=${CFLAGS}"
    "-DCMAKE_CXX_FLAGS=${CXXFLAGS}" "-DCMAKE_BUILD_TYPE=${CONFIG}"
    "-DINTEROP_ISA_DIR=${prefix}/${DATADIR}/sandstone/isa")
run("${CMAKE_COMMAND}" --build "${WORK}/consumer" ${config_arg})
if(WIN32)
  set(ENV{PATH} "${prefix}/${BINDIR};$ENV{PATH}")
endif()
run("${CMAKE_CTEST_COMMAND}" --test-dir "${WORK}/consumer"
    --output-on-failure ${ctest_config_arg})

set(cli "${prefix}/${BINDIR}/xbind${EXE_SUFFIX}")
run("${cli}" --capabilities)

function(check_emitter target marker)
  # Optional third argument overrides the installed typedef filename; "NodeJS"
  # is registered with the map file "NodeJs-Default.sexpr".
  set(typedef "${target}-Default.sexpr")
  if(ARGC GREATER 2)
    set(typedef "${ARGV2}")
  endif()
  string(TOLOWER "${target}" command)
  if(NOT EXISTS "${prefix}/${DATADIR}/xbind/typedefs/${typedef}")
    message(FATAL_ERROR "XBind ${target} data not installed: ${typedef}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=XBIND_DATA_DIR
      "${cli}" "--emit-${command}" "${SOURCE}/examples/hello/hello.xbind"
      RESULT_VARIABLE status OUTPUT_VARIABLE bindings)
  if(NOT status STREQUAL "0" OR NOT bindings MATCHES "${marker}")
    message(FATAL_ERROR "Installed CLI could not emit hello ${target} bindings (${status})")
  endif()
endfunction()

check_emitter(Crystal "lib LibHello")
check_emitter(D "extern\\(C\\)")
check_emitter(Go "package hello")
check_emitter(Java "jni\\.h")
check_emitter(Lua "luaopen_hello")
check_emitter(NodeJS "NAPI_MODULE" "NodeJs-Default.sexpr")
check_emitter(OCaml "hello_add")
check_emitter(Pascal "unit hello")
check_emitter(Python "pymodule_define\\(hello")
check_emitter(Ruby "Init_hello")
check_emitter(Rust "extern \"C\"")
check_emitter(SMLNJ "Hello")
check_emitter(Tcl "Hello_Init")
run("${cli}" --emit-java-class "${SOURCE}/examples/hello/hello.xbind")
run("${cli}" --emit-ocaml-ml "${SOURCE}/examples/hello/hello.xbind")
run("${cli}" --emit-smlnj-c "${SOURCE}/examples/hello/hello.xbind")
