file(READ "${INPUT}" image HEX)
string(REGEX REPLACE "(..)" "0x\\1," image "${image}")
file(WRITE "${OUTPUT}" "alignas(16) constexpr unsigned char archcompute_cuda_image[] = {\n${image}\n};\n")
