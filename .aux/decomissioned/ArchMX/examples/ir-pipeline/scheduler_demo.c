#include "Scheduler.h"

#include <stdio.h>


int main(void) {
    char diagnostic[256];
    enum archml_scheduler_status status;

    status = archml_scheduler_emit_embedded(
        stdout, NULL, diagnostic, sizeof diagnostic);
    if (status != ARCHML_SCHEDULER_OK) {
        (void)fprintf(
            stderr,
            "scheduler-demo: %s: %s\n",
            archml_scheduler_status_name(status),
            diagnostic);
        return 1;
    }
    return 0;
}
