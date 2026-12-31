#ifndef SKEMATA_STANDARD_CODECS_H
#define SKEMATA_STANDARD_CODECS_H

#include <limits.h>
#include <stddef.h>
#include <string.h>

#if CHAR_BIT != 8
#error "Skemata standard codecs require eight-bit bytes"
#endif

/*
 * Each body is compiled into the plugin and emitted into generated bindings,
 * so the two entry points use the same byte-level rules. The first argument
 * to X is the indentation level in the generated source.
 *
 * All three generated APIs use the same calling convention:
 * - A null input is allowed only with size zero, subject to wire validation.
 * - output_size is required. With null output, the codec reports the required
 *   size without writing any bytes; capacity is ignored.
 * - On insufficient capacity, the codec sets output_size and returns zero
 *   without writing to output. Invalid input leaves output_size untouched.
 * - Input and output bytes may overlap; output_size must be separate.
 * - Return value 1 means success. No implicit NUL terminator is written.
 */
#define SKEMATA_STANDARD_COMMON_CODE(X) \
    X(0, static inline int skemata_std_copy(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     if (!output_size) return 0;) \
    X(1,     *output_size = size;) \
    X(1,     if (!output) return 1;) \
    X(1,     if (capacity < size) return 0;) \
    X(1,     if (size) memmove(output, input, size);) \
    X(1,     return 1;) \
    X(0, }) \
    X(0, )

#define SKEMATA_STANDARD_RAW_CODE(X) \
    X(0, static inline int skemata_raw_octets_validate(const unsigned char *input, size_t size) {) \
    X(1,     return input != NULL || size == 0;) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_raw_octets_serialize(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     return skemata_raw_octets_validate(input, size) &&) \
    X(2,         skemata_std_copy(input, size, output, capacity, output_size);) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_raw_octets_deserialize(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     return skemata_raw_octets_serialize(input, size, output, capacity, output_size);) \
    X(0, }) \
    X(0, )

#define SKEMATA_STANDARD_UTF8_CODE(X) \
    X(0, static inline int skemata_utf8_text_validate(const unsigned char *input, size_t size) {) \
    X(1,     if (!input) return size == 0;) \
    X(1,     while (size != 0) {) \
    X(2,         const unsigned char first = *input++;) \
    X(2,         --size;) \
    X(2,         if (first < 0x80) continue;) \
    X(0, ) \
    X(2,         size_t continuation;) \
    X(2,         unsigned char lower = 0x80;) \
    X(2,         unsigned char upper = 0xbf;) \
    X(2,         if (first >= 0xc2 && first <= 0xdf) {) \
    X(3,             continuation = 1;) \
    X(2,         } else if (first >= 0xe0 && first <= 0xef) {) \
    X(3,             continuation = 2;) \
    X(3,             if (first == 0xe0) lower = 0xa0;) \
    X(3,             if (first == 0xed) upper = 0x9f;) \
    X(2,         } else if (first >= 0xf0 && first <= 0xf4) {) \
    X(3,             continuation = 3;) \
    X(3,             if (first == 0xf0) lower = 0x90;) \
    X(3,             if (first == 0xf4) upper = 0x8f;) \
    X(2,         } else {) \
    X(3,             return 0;) \
    X(2,         }) \
    X(2,         if (size < continuation || input[0] < lower || input[0] > upper) return 0;) \
    X(2,         for (size_t i = 1; i < continuation; ++i) {) \
    X(3,             if (input[i] < 0x80 || input[i] > 0xbf) return 0;) \
    X(2,         }) \
    X(2,         input += continuation;) \
    X(2,         size -= continuation;) \
    X(1,     }) \
    X(1,     return 1;) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_utf8_text_serialize(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     return skemata_utf8_text_validate(input, size) &&) \
    X(2,         skemata_std_copy(input, size, output, capacity, output_size);) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_utf8_text_deserialize(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     return skemata_utf8_text_serialize(input, size, output, capacity, output_size);) \
    X(0, }) \
    X(0, )

#define SKEMATA_STANDARD_NETSTRING_CODE(X) \
    X(0, static inline int skemata_std_netstring_payload(const unsigned char *input, size_t size, size_t *offset, size_t *length) {) \
    X(1,     if (!input || size < 3 || input[0] < 0x30 || input[0] > 0x39) return 0;) \
    X(1,     if (input[0] == 0x30 && input[1] != 0x3a) return 0;) \
    X(0, ) \
    X(1,     size_t cursor = 0;) \
    X(1,     size_t count = 0;) \
    X(1,     while (cursor < size && input[cursor] >= 0x30 && input[cursor] <= 0x39) {) \
    X(2,         const size_t digit = input[cursor++] - 0x30;) \
    X(2,         if (count > ((size_t)-1 - digit) / 10) return 0;) \
    X(2,         count = count * 10 + digit;) \
    X(1,     }) \
    X(1,     if (cursor >= size - 1 || input[cursor] != 0x3a || input[size - 1] != 0x2c) return 0;) \
    X(1,     if (size - cursor - 2 != count) return 0;) \
    X(1,     *offset = cursor + 1;) \
    X(1,     *length = count;) \
    X(1,     return 1;) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_netstring_validate(const unsigned char *input, size_t size) {) \
    X(1,     size_t offset, length;) \
    X(1,     return skemata_std_netstring_payload(input, size, &offset, &length);) \
    X(0, }) \
    X(0, ) \
    X(0, static inline size_t skemata_std_netstring_prefix(size_t size, unsigned char *prefix) {) \
    X(1,     unsigned char reversed[sizeof(size_t) * CHAR_BIT];) \
    X(1,     size_t count = 0;) \
    X(1,     do {) \
    X(2,         reversed[count++] = (unsigned char)(0x30 + size % 10);) \
    X(2,         size /= 10;) \
    X(1,     } while (size != 0);) \
    X(1,     for (size_t i = 0; i < count; ++i) prefix[i] = reversed[count - 1 - i];) \
    X(1,     prefix[count] = 0x3a;) \
    X(1,     return count + 1;) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_netstring_serialize(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     if ((!input && size) || !output_size) return 0;) \
    X(0, ) \
    X(1,     unsigned char prefix[sizeof(size_t) * CHAR_BIT + 1];) \
    X(1,     const size_t prefix_size = skemata_std_netstring_prefix(size, prefix);) \
    X(1,     if (size > (size_t)-1 - prefix_size - 1) return 0;) \
    X(1,     const size_t total = size + prefix_size + 1;) \
    X(1,     *output_size = total;) \
    X(1,     if (!output) return 1;) \
    X(1,     if (capacity < total) return 0;) \
    X(0, ) \
    X(1,     if (size) memmove(output + prefix_size, input, size);) \
    X(1,     memcpy(output, prefix, prefix_size);) \
    X(1,     output[total - 1] = 0x2c;) \
    X(1,     return 1;) \
    X(0, }) \
    X(0, ) \
    X(0, static inline int skemata_netstring_deserialize(const unsigned char *input, size_t size, unsigned char *output, size_t capacity, size_t *output_size) {) \
    X(1,     size_t offset, length;) \
    X(1,     return skemata_std_netstring_payload(input, size, &offset, &length) &&) \
    X(2,         skemata_std_copy(input + offset, length, output, capacity, output_size);) \
    X(0, }) \
    X(0, )

#define SKEMATA_STANDARD_COMPILE(indent, ...) __VA_ARGS__
SKEMATA_STANDARD_COMMON_CODE(SKEMATA_STANDARD_COMPILE)
SKEMATA_STANDARD_RAW_CODE(SKEMATA_STANDARD_COMPILE)
SKEMATA_STANDARD_UTF8_CODE(SKEMATA_STANDARD_COMPILE)
SKEMATA_STANDARD_NETSTRING_CODE(SKEMATA_STANDARD_COMPILE)
#undef SKEMATA_STANDARD_COMPILE

#endif
