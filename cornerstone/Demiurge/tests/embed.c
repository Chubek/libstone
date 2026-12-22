#include "ldemiurge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int called;
static int64_t visit(const int64_t *args, size_t count) {
    assert(count == 2 && args[0] == 6 && args[1] == 7);
    called++;
    return args[0] * args[1];
}

int main(void) {
    char *result = demiurge_script("return tostring(6*7)");
    assert(result && strcmp(result, "42") == 0);
    demiurge_free(result);
    char *hex = demiurge_compile("assert(dispatch(6,7)==42)");
    if (!hex || demiurge_execute(hex, visit) != 0) {
        fprintf(stderr, "%s\n", demiurge_error());
        return 1;
    }
    demiurge_free(hex);
    assert(called == 1);
    assert(demiurge_compile("return (") == NULL);
    assert(strlen(demiurge_error()) > 0);
    return 0;
}
