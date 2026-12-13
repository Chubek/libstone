# ---------------------------------------------------------------------------
# dynamo_agents.cmake — standalone CTest targets for the header-only facet
# modules delivered by agents A01..A11 and the two integration demonstrations.
#
# Owned/maintained by A12 (integration / build engineering / release).
# Included from host/CMakeLists.txt inside its `if(BUILD_TESTING)` section by a
# single line:  include(cmake/dynamo_agents.cmake)
#
# WHY AN ALLOWLIST, NOT A BARE GLOB OF tests/*_test.cpp
#   host/tests/ already contains ~22 PRE-EXISTING *_test.cpp files that
#   host/CMakeLists.txt registers with their OWN add_executable() targets
#   (dynamo-model-test, dynamo-proof-test, ...). Globbing every *_test.cpp and
#   calling add_executable() for each would create DUPLICATE target names and
#   break configuration. A00's dependency message (task "dynamo_agents.cmake
#   allowlist", action "use-allowlist-not-glob-all") requires registering ONLY
#   the NEW agent tests. We therefore intersect a GLOB discovery (which is safe
#   and empty when the files are absent) with an explicit allowlist of the NEW
#   test stems.
#
# WHY A GLOB AT ALL
#   During the parallel run the agent test sources live in OTHER agents'
#   worktrees and are ABSENT from this sparse worktree. After the branches
#   merge, A00 re-runs cmake and they appear under host/tests/. GLOB with
#   CONFIGURE_DEPENDS discovers them (and re-triggers configuration when they
#   land); filtering by the allowlist guarantees an empty/absent set produces
#   ZERO targets, so this branch's local `cmake -S host -B <build>` still
#   configures cleanly today (empty glob -> no targets, no error).
#
# Each registered target:
#   - is a STANDALONE executable built from exactly ONE test .cpp (the header-
#     only modules include <dynamo/semantic.hpp> + their own header; no linking,
#     no other agent headers, no CMake needed — matches AGENT_BRIEF.md §"Module
#     shape"),
#   - gets host/include on its include path (target_include_directories),
#   - requires cxx_std_20 (target_compile_features),
#   - is exposed to CTest as `dynamo.agent.<stem>`.
#
# NOTE: any CLI arguments / example-directory wiring for integration_demo and
# dialect_demo_test are finalized by A00 after the merge (A00 owns those files);
# the standalone agent tests take no arguments. No benchmarking is triggered by
# this fragment (Mahak stays opt-in). Backwards compatible: it ADDS targets only
# and never edits dynamo.ir/v1, existing public headers or existing verbs.
# ---------------------------------------------------------------------------

# The host source dir (host/ when included from host/CMakeLists.txt).
# Overridable so the fragment can be validated in a standalone mini-project.
if(NOT DEFINED DYNAMO_AGENT_TESTS_DIR)
  set(DYNAMO_AGENT_TESTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# Explicit allowlist of the NEW header-only facet test stems (A01..A11) plus
# the two cross-engine demonstrations. These are the ONLY tests this fragment
# registers; the ~22 pre-existing host/tests/*_test.cpp are owned by
# host/CMakeLists.txt and are deliberately EXCLUDED here (no duplicate targets).
set(DYNAMO_AGENT_TESTS
  semantic_model_test      # A01 canonical semantic model / registry
  ccamr_profile_test       # A02 CCAMR ingestion / executable profiles
  ir_gen_test              # A03 generic IR generation / C11 emission
  abstract_analysis_test   # A04 abstract interpretation
  rewrite_engine_test      # A05 rewriting / optimization
  proof_engine_test        # A06 proof / translation validation
  synthesis_engine_test    # A07 synthesis / superoptimization
  effect_interp_test       # A08 effect system / interpreters
  lowering_test            # A09 cross-IR lowering / lifting
  pipeline_test            # A10 facet composition / pipelines
  testing_test             # A11 correctness infrastructure
  dialect_demo_test        # A11 wave-dialect demonstration
  integration_demo         # A00 post-merge cross-engine demo (no _test suffix)
  semantic_host_test       # W1 driver reachability / canonical-model report
  proof_discharge_test     # W2 solver hook + sound canonicalization
  synthesis_discharge_test # W2 verifier-gated synthesis
  lowering_ext_test        # W3 bidirectional lift + richer correspondences
  ccamr_ext_test           # W3 canonical .sem.json ingest
  forge_examples_test      # A00 sizable Forge worked-project integration test
  semantic_vectors_test    # A00 normative bit-vector / execution regression vectors
  exec_contract_test  # corrective round
  oracle_crosscheck_test  # corrective round
  proof_backend_test  # corrective round
  certificate_replay_test  # corrective round
  pipeline_authorization_test  # corrective round
  normalize_test  # corrective round
  bridge_test  # corrective round
  orchestration_test  # corrective round
  program_lowering_test  # corrective round
  adversarial_test  # corrective round
  payload_verification_test
  program_lifting_test
  strict_example_test
)

# A00 post-merge finalization: the demonstrations and the W1/W3 tests read the
# example declarations/contracts from disk. Pass the absolute example dir as
# argv[1] from CTest (CTest runs from the build dir, where the relative default
# would not resolve), and bake the same path as a compile-time fallback macro.
set(_dynamo_example_dir "${DYNAMO_AGENT_TESTS_DIR}/../examples/09-wave-dialect")
# The Forge worked project (examples 10-12) spans several directories; tests
# locate them through the examples/ root baked in as DYNAMO_EXAMPLES_DIR.
set(_dynamo_examples_root "${DYNAMO_AGENT_TESTS_DIR}/../examples")

# Stems whose test accepts the example directory as argv[1]. All other standalone
# tests take no arguments (passing none is harmless).
set(_dynamo_example_stems
  integration_demo dialect_demo_test semantic_host_test lowering_ext_test ccamr_ext_test)

if(BUILD_TESTING)
  # Discover candidate sources. We glob *.cpp (not just *_test.cpp) so that
  # integration_demo.cpp is also discovered; the allowlist below decides which
  # of the globbed files actually become targets. CONFIGURE_DEPENDS makes cmake
  # re-run when agent files land after the merge. An empty glob (files absent)
  # yields an empty list -> the foreach body never runs -> zero targets.
  file(GLOB _dynamo_agent_test_sources CONFIGURE_DEPENDS
       "${DYNAMO_AGENT_TESTS_DIR}/tests/*.cpp")

  foreach(_src IN LISTS _dynamo_agent_test_sources)
    get_filename_component(_stem "${_src}" NAME_WE)
    if(_stem IN_LIST DYNAMO_AGENT_TESTS)
      # Defensive: skip if a target of this name already exists (protects
      # backwards compatibility if the parent build ever declares it too).
      if(NOT TARGET ${_stem})
        add_executable(${_stem} "${_src}")
        target_include_directories(${_stem} PRIVATE
          "${DYNAMO_AGENT_TESTS_DIR}/include")
        target_compile_features(${_stem} PRIVATE cxx_std_20)
        target_compile_definitions(${_stem} PRIVATE
          DYNAMO_EXAMPLE_DIR="${_dynamo_example_dir}"
          DYNAMO_EXAMPLES_DIR="${_dynamo_examples_root}")
        if(_stem STREQUAL "forge_examples_test" OR _stem STREQUAL "orchestration_test"
           OR _stem STREQUAL "program_lifting_test")
          add_test(NAME dynamo.agent.${_stem}
                   COMMAND ${_stem} "${_dynamo_examples_root}")
        elseif(_stem STREQUAL "strict_example_test")
          add_test(NAME dynamo.agent.${_stem}
                   COMMAND ${_stem} "${_dynamo_examples_root}/13-strict-pipeline/pipeline.json")
        elseif(_stem STREQUAL "oracle_crosscheck_test")
          add_test(NAME dynamo.agent.${_stem} COMMAND ${_stem} --strict)
        elseif(_stem IN_LIST _dynamo_example_stems)
          add_test(NAME dynamo.agent.${_stem}
                   COMMAND ${_stem} "${_dynamo_example_dir}")
        else()
          add_test(NAME dynamo.agent.${_stem} COMMAND ${_stem})
        endif()
        # These standalone tests locate the Wave fixture relative to Dynamo's
        # source root, not relative to an arbitrary out-of-tree build directory.
        if(_stem STREQUAL "abstract_analysis_test" OR _stem STREQUAL "effect_interp_test"
           OR _stem STREQUAL "ir_gen_test" OR _stem STREQUAL "lowering_test")
          set_tests_properties(dynamo.agent.${_stem} PROPERTIES
            WORKING_DIRECTORY "${DYNAMO_AGENT_TESTS_DIR}/..")
        endif()
      endif()
    endif()
  endforeach()

  # Public-driver whole-project execution acceptance: `dynamo execute` runs the
  # Forge facet project through the real engines (examples 10-12).
  if(TARGET dynamo-execute-project AND EXISTS "${DYNAMO_AGENT_TESTS_DIR}/tests/execute_cli.py")
    add_test(NAME dynamo.execute-cli
             COMMAND "${Python3_EXECUTABLE}" "${DYNAMO_AGENT_TESTS_DIR}/tests/execute_cli.py"
                     "${dynamo_driver}" "$<TARGET_FILE:dynamo-execute-project>"
                     "${_dynamo_examples_root}")
  endif()

  # W1 driver-reachability CLI test: `dynamo semantic <FILE.sem.json>` reaches the
  # canonical C++ model through the standalone dynamo-semantic binary.
  if(TARGET dynamo-semantic AND EXISTS "${DYNAMO_AGENT_TESTS_DIR}/tests/semantic_cli.py")
    add_test(NAME dynamo.semantic-cli
             COMMAND "${Python3_EXECUTABLE}" "${DYNAMO_AGENT_TESTS_DIR}/tests/semantic_cli.py"
                     "${dynamo_driver}" "$<TARGET_FILE:dynamo-semantic>"
                     "${_dynamo_example_dir}")
  endif()

  # A00 sizable Forge worked-project CLI test: `dynamo semantic` on every public
  # declaration in examples 10-12.
  if(TARGET dynamo-semantic AND EXISTS "${DYNAMO_AGENT_TESTS_DIR}/tests/forge_examples_cli.py")
    add_test(NAME dynamo.forge-examples-cli
             COMMAND "${Python3_EXECUTABLE}" "${DYNAMO_AGENT_TESTS_DIR}/tests/forge_examples_cli.py"
                     "${dynamo_driver}" "$<TARGET_FILE:dynamo-semantic>"
                     "${_dynamo_examples_root}")
  endif()
endif()
