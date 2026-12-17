set(examples "${CMAKE_CURRENT_LIST_DIR}/../../examples")
file(MAKE_DIRECTORY "${WORK}")

function(run_checked)
    execute_process(COMMAND ${ARGV}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error
        TIMEOUT 20)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "${ARGV} failed (${status}):\n${output}${error}")
    endif()
endfunction()

run_checked("${EMITTER}" "${WORK}")
foreach(layout IN ITEMS baseline optimized)
    set(object "${WORK}/${layout}.o")
    set(program "${WORK}/call_${layout}")
    file(READ "${object}" header LIMIT 20 HEX)
    # ELF64 LE, ET_REL, EM_X86_64.
    if(NOT header MATCHES "^7f454c46020101[0-9a-f]+01003e00$")
        message(FATAL_ERROR "${layout}: expected an AMD64 ELF64 relocatable object: ${header}")
    endif()
    run_checked("${CC}" -std=c11 -Wl,-z,noexecstack "${examples}/call_pgo_amd64.c" "${object}" -o "${program}")
    run_checked("${program}" "${WORK}/training.tsv")
    file(SHA256 "${object}" ${layout}_hash)
endforeach()
if(baseline_hash STREQUAL optimized_hash)
    message(FATAL_ERROR "Baseline and optimized ELF objects are identical")
endif()
