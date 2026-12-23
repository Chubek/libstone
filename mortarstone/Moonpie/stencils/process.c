#include <stddef.h>
#include <stdint.h>

struct moonpie_stencil_process_result {
    int exit_code;
    size_t bytes_written;
};

__attribute__((used))
struct moonpie_stencil_process_result moonpie_stencil_process_run(
    const char* command,
    const char* input,
    char* output,
    size_t output_capacity) {
    struct moonpie_stencil_process_result result;
    size_t index = 0;
    result.exit_code = command == NULL ? -1 : 0;
    result.bytes_written = 0;

    if (input == NULL || output == NULL || output_capacity == 0) {
        return result;
    }

    while (input[index] != '\0' && index + 1 < output_capacity) {
        output[index] = input[index];
        ++index;
    }
    output[index] = '\0';
    result.bytes_written = index;
    return result;
}
