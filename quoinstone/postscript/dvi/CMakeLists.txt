include(GNUInstallDirs)
set(quoinstone_root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(freetype "${quoinstone_root}/../third_party/freetype")
file(RELATIVE_PATH texlib_relative
     "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_DATADIR}/quoinstone/texlib")
add_library(quoinstone_dvi OBJECT driver.cpp metrics.c
  "${freetype}/src/base/ftbase.c" "${freetype}/src/base/ftinit.c"
  "${freetype}/src/base/ftsystem.c" "${freetype}/src/base/ftdebug.c"
  "${freetype}/src/type1/type1.c" "${freetype}/src/psaux/psaux.c"
  "${freetype}/src/psnames/psnames.c")
target_compile_features(quoinstone_dvi PRIVATE cxx_std_20)
set_target_properties(quoinstone_dvi PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(quoinstone_dvi PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/../include"
  "${quoinstone_root}/../millstone/kernels" "${freetype}/include")
target_compile_definitions(quoinstone_dvi PRIVATE
  FT2_BUILD_LIBRARY FT_CONFIG_MODULES_H="freetype-modules.h"
  QUOINSTONE_TEXLIB_SOURCE="${quoinstone_root}/texlib"
  QUOINSTONE_TEXLIB_INSTALL="${CMAKE_INSTALL_FULL_DATADIR}/quoinstone/texlib"
  QUOINSTONE_TEXLIB_RELATIVE="${texlib_relative}")
