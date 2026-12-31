skemata_add_plugin(skemata_structured_binary plugins/structured_binary.c)
target_compile_features(skemata_structured_binary PRIVATE c_std_11)
target_include_directories(skemata_structured_binary PRIVATE
  "${LIBSTONE_SOURCE_DIR}/millstone/kernels")
list(APPEND SKEMATA_ENABLED_FORMATS bson cbor protobuf)
