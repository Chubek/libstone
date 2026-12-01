#include <ccamr/ccamr_c.h>

#include <inttypes.h>
#include <stdio.h>

int main(void) {
    ccamr_state *state = NULL;
    ccamr_status status = ccamr_open(NULL, &state);
    if (status != CCAMR_STATUS_OK) {
        fprintf(stderr, "open: %s\n", ccamr_status_name(status));
        return 1;
    }

    const ccamr_value price = ccamr_value_integer(7);
    ccamr_value result = ccamr_value_nil();
    int64_t total = 0;
    status = ccamr_global_set(state, "price", &price);
    if (status == CCAMR_STATUS_OK) status = ccamr_execute_string(state, "return price * 6");
    if (status == CCAMR_STATUS_OK) status = ccamr_result(state, &result);
    if (status == CCAMR_STATUS_OK) status = ccamr_value_to_integer(&result, &total);
    if (status == CCAMR_STATUS_OK) {
        printf("Invoice total: %" PRId64 "\n", total);
    } else {
        size_t line = 0;
        size_t column = 0;
        const char *message = ccamr_error(state, &line, &column);
        fprintf(stderr, "%s at %zu:%zu: %s\n", ccamr_status_name(status), line, column,
                message ? message : "");
    }
    ccamr_close(state);
    return status == CCAMR_STATUS_OK ? 0 : 1;
}
