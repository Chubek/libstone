#include <ccamr/ccamr_c.h>

#include <stdio.h>

/* The callback accepts a table from Lua or a scalar from the C host. The Lua
 * table is borrowed and is accessed only while this callback is running. */
static ccamr_status describe(ccamr_state *state, void *userdata,
                             const ccamr_value *args, size_t argc,
                             ccamr_value *results, size_t capacity, size_t *count) {
    if (argc != 1 || capacity < 2) return CCAMR_STATUS_INVALID_ARGUMENT;

    ccamr_value amount = args[0];
    if (ccamr_value_tag(&amount) == CCAMR_TAG_TABLE) {
        const ccamr_value key = ccamr_value_string("amount", sizeof("amount") - 1);
        const ccamr_status status = ccamr_gettable(state, &args[0], &key, &amount);
        if (status != CCAMR_STATUS_OK) return status;
    }
    int64_t number;
    const ccamr_status status = ccamr_value_to_integer(&amount, &number);
    if (status != CCAMR_STATUS_OK) return status;

    ++*(unsigned *)userdata;
    results[0] = ccamr_value_string("amount", sizeof("amount") - 1);
    results[1] = ccamr_value_boolean(number > 0);
    *count = 2;
    return CCAMR_STATUS_OK;
}

int main(void) {
    ccamr_state *state = NULL;
    ccamr_values *values = NULL;
    unsigned calls = 0;
    ccamr_status status = ccamr_open(NULL, &state);
    if (status != CCAMR_STATUS_OK) goto cleanup;

    status = ccamr_register_function(state, "describe", describe, &calls);
    if (status != CCAMR_STATUS_OK) goto cleanup;
    status = ccamr_execute_string(state,
        "local name, positive = describe({amount = 42}); "
        "assert(name == 'amount' and positive)");
    if (status != CCAMR_STATUS_OK) goto cleanup;

    const ccamr_value input = ccamr_value_integer(0);
    status = ccamr_call_values(state, "describe", &input, 1, &values);
    if (status != CCAMR_STATUS_OK) goto cleanup;
    ccamr_value flag;
    status = ccamr_values_get(values, 1, &flag); /* Zero-based: second result. */
    if (status == CCAMR_STATUS_OK) {
        int positive = 0;
        status = ccamr_value_to_boolean(&flag, &positive);
        if (status == CCAMR_STATUS_OK)
            printf("%u calls; zero classified as %s\n", calls, positive ? "positive" : "not positive");
    }

cleanup:
    if (status != CCAMR_STATUS_OK) {
        const char *message = state ? ccamr_error(state, NULL, NULL) : NULL;
        fprintf(stderr, "%s%s%s\n", ccamr_status_name(status),
                message && *message ? ": " : "", message ? message : "");
    }
    if (values) ccamr_values_release(values);
    if (state) ccamr_close(state);
    return status == CCAMR_STATUS_OK ? 0 : 1;
}
