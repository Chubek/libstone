include(CMakeFindDependencyMacro)
find_dependency(P8Code CONFIG)
find_dependency(Shiba30 CONFIG)
include("${CMAKE_CURRENT_LIST_DIR}/PascalP8Targets.cmake")
