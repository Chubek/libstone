#include <stddef.h>
#include <stdint.h>
#include <string.h>

__attribute__((used))
size_t moonpie_stencil_serialize_copy(
    const uint8_t* source,
    size_t source_size,
    uint8_t* destination,
    size_t destination_capacity) {
    if (source == NULL || destination == NULL || destination_capacity == 0) {
        return 0;
    }

    const size_t bytes_to_copy = source_size < destination_capacity ? source_size : destination_capacity;
    memcpy(destination, source, bytes_to_copy);
    return bytes_to_copy;
}

__attribute__((used))
size_t moonpie_stencil_serialize_string(
    const char* text,
    char* destination,
    size_t destination_capacity) {
    if (text == NULL || destination == NULL || destination_capacity == 0) {
        return 0;
    }

    const size_t text_size = strlen(text);
    const size_t bytes_to_copy = text_size < (destination_capacity - 1) ? text_size : (destination_capacity - 1);
    memcpy(destination, text, bytes_to_copy);
    destination[bytes_to_copy] = '\0';
    return bytes_to_copy;
}
