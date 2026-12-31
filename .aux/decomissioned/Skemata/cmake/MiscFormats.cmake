skemata_add_plugin(skemata_misc_formats plugins/misc_formats.c)
target_compile_features(skemata_misc_formats PRIVATE c_std_11)
target_include_directories(skemata_misc_formats SYSTEM PRIVATE
  "${LIBSTONE_SOURCE_DIR}/millstone/kernels")
list(APPEND SKEMATA_ENABLED_FORMATS ini sexp capnproto)
