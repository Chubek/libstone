# Optional C++20 higher-level semantic model provider. Bundled dependencies
# are isolated from the core C ABI and other optional Shiba SDK include roots.
add_library(shiba30_semantic_model INTERFACE)
add_library(Shiba30::semantic_model ALIAS shiba30_semantic_model)
set_target_properties(shiba30_semantic_model PROPERTIES EXPORT_NAME semantic_model)
target_compile_features(shiba30_semantic_model INTERFACE cxx_std_20)
target_link_libraries(shiba30_semantic_model INTERFACE Shiba30::sdk)
set(semantic_deps "${CMAKE_INSTALL_INCLUDEDIR}/shiba30/semantic_dependencies")
target_include_directories(shiba30_semantic_model INTERFACE
  "$<BUILD_INTERFACE:${shiba30_repo}/firestone>"
  "$<BUILD_INTERFACE:${shiba30_repo}/weighstone/include>"
  "$<BUILD_INTERFACE:${shiba30_repo}/third_party/boost/include>"
  "$<INSTALL_INTERFACE:${semantic_deps}>")
install(TARGETS shiba30_semantic_model EXPORT Shiba30Targets)
install(FILES "${shiba30_repo}/firestone/libir/Common.hpp"
  DESTINATION "${semantic_deps}/libir")
install(FILES "${shiba30_repo}/firestone/libtype/Atomic.hpp"
              "${shiba30_repo}/firestone/libtype/Imperative.hpp"
              "${shiba30_repo}/firestone/libtype/TypeUniverse.hpp"
              "${shiba30_repo}/firestone/libtype/Unification.hpp"
  DESTINATION "${semantic_deps}/libtype")
install(FILES "${shiba30_repo}/firestone/libsema/ConversionCheck.hpp"
              "${shiba30_repo}/firestone/libsema/SymbolTable.hpp"
  DESTINATION "${semantic_deps}/libsema")
foreach(header IN ITEMS BigInt.hpp BitVector.hpp IntegerSemantics.hpp)
  install(FILES "${shiba30_repo}/weighstone/include/Weighstone/CCINT/${header}"
    DESTINATION "${semantic_deps}/Weighstone/CCINT")
endforeach()
install(DIRECTORY "${shiba30_repo}/third_party/boost/include/boost"
  DESTINATION "${semantic_deps}" FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h" PATTERN "*.ipp")
install(FILES "${shiba30_repo}/third_party/boost/LICENSE_1_0.txt"
  DESTINATION "${semantic_deps}/boost")
if(SHIBA30_BUILD_TESTS)
  add_executable(shiba30_semantic_database_test ../tests/semantic_database.cpp)
  target_link_libraries(shiba30_semantic_database_test PRIVATE Shiba30::semantic_model)
  add_test(NAME shiba.frontend.semantic_database COMMAND shiba30_semantic_database_test)
endif()
install(FILES README.md DESTINATION "${CMAKE_INSTALL_DATADIR}/shiba30/semantic_model")
