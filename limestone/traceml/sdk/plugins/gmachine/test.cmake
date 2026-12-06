function(run cap input output pattern)
  execute_process(COMMAND "${CLI}" --plugin "${PLUGIN}" run "${cap}"
    INPUT_FILE "${input}" OUTPUT_VARIABLE actual ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0 OR NOT actual MATCHES "${pattern}")
    message(FATAL_ERROR "${cap}: ${rc}: ${actual} ${err}")
  endif()
  if(NOT "${output}" STREQUAL "")
    file(WRITE "${output}" "${actual}")
  endif()
endfunction()
function(fail cap contents pattern expected_rc)
  file(WRITE "${WORK}/gmachine-invalid.txt" "${contents}")
  execute_process(COMMAND "${CLI}" --plugin "${PLUGIN}" run "${cap}"
    INPUT_FILE "${WORK}/gmachine-invalid.txt" OUTPUT_VARIABLE actual ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL expected_rc OR NOT actual STREQUAL "" OR NOT err MATCHES "${pattern}")
    message(FATAL_ERROR "${cap} accepted bad input or returned the wrong error: ${rc}: ${actual} ${err}")
  endif()
endfunction()
set(tape "${WORK}/gmachine-test.tape")
set(rewritten "${WORK}/gmachine-test-rewritten.tape")
run(gmachine.parse "${EXAMPLE}" "${tape}" "^gmachine-tape 1")
run(gmachine.validate "${tape}" "" "^gmachine-tape 1")
run(gmachine.verify-stack "${tape}" "" "not proved: dynamic types")
run(gmachine.analyze "${tape}" "" "difference arity=2 peak-stack=4")
run(gmachine.profile "${tape}" "" "result=84\nexpensive reductions=1\n")
execute_process(COMMAND "${CLI}" --plugin "${PLUGIN}" pipe traceml.gmachine.asm.v1
  gmachine.parse gmachine.rewrite gmachine.validate gmachine.run
  INPUT_FILE "${EXAMPLE}" OUTPUT_VARIABLE actual ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT actual STREQUAL "84\n")
  message(FATAL_ERROR "SDK pipeline: ${rc}: ${actual} ${err}")
endif()
run(gmachine.run "${tape}" "" "^84\n$")
run(gmachine.rewrite "${tape}" "${rewritten}" "^gmachine-tape 1")
file(READ "${rewritten}" rewritten_contents)
if(rewritten_contents MATCHES "slide 0")
  message(FATAL_ERROR "rewrite did not remove a no-op")
endif()
run(gmachine.run "${rewritten}" "" "^84\n$")

fail(gmachine.parse "def main 0: push-int 1 return; end" "expected a function definition or instruction" 1)
fail(gmachine.parse "def main 0: add; return; end" "stack underflow" 1)
fail(gmachine.parse "def main 0: push-global nope; return; end" "unknown global" 1)
fail(gmachine.verify-stack "gmachine-tape 1\ndef main 0: push -1; return; end" "bad push index" 6)
fail(gmachine.validate "gmachine-tape 1\ndef main 0: push -1; return; end" "bad push index" 6)
fail(gmachine.run "gmachine-tape 1\ndef main 0: push-global main; eval; return; end" "black hole" 3)
fail(gmachine.run "gmachine-tape 1\ndef main 0: push-int 9223372036854775807; push-int 1; add; return; end" "overflow" 3)

# Partial application survives Eval; saturated application then computes 42.
file(WRITE "${WORK}/gmachine-partial.tape" [=[gmachine-tape 1
def difference 2: push 0; push 2; sub; return; end
def main 0:
 push-int 8; push-int 50; push-global difference; mkap; eval; mkap; return;
end
]=])
run(gmachine.run "${WORK}/gmachine-partial.tape" "" "^42\n$")

# Over-application demands the graph returned by identity and uses a leftover argument.
file(WRITE "${WORK}/gmachine-over.tape" [=[gmachine-tape 1
def id 1: push 0; return; end
def main 0:
 push-int 42; push-global id; push-global id; mkap; mkap; return;
end
]=])
run(gmachine.run "${WORK}/gmachine-over.tape" "" "^42\n$")

# An unused argument remains lazy even when forcing it would trap.
file(WRITE "${WORK}/gmachine-lazy.tape" [=[gmachine-tape 1
def bottom 0: push-global bottom; eval; return; end
def keep 2: push 0; return; end
def main 0:
 push-global bottom; push-int 42; push-global keep; mkap; mkap; return;
end
]=])
run(gmachine.run "${WORK}/gmachine-lazy.tape" "" "^42\n$")
