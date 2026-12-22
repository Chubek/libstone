#include "chomsky3/util/debug.h"
#include "chomsky3/util/error.h"

#include <stdarg.h>
#include <stdio.h>

void chomsky3_log(chomsky3_error_severity_t level, const char *format, ...);

/* Route internal debug messages through the existing severity-filtered logger. */
void chomsky3_debug_print_internal(chomsky3_debug_level_t level,
                                  const char *file, int line,
                                  const char *function, const char *format, ...)
{
    char message[CHOMSKY3_ERROR_MSG_SIZE];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format ? format : "", args);
    va_end(args);

    chomsky3_error_severity_t severity = CHOMSKY3_SEVERITY_INFO;
    if (level == CHOMSKY3_DEBUG_WARN)
        severity = CHOMSKY3_SEVERITY_WARNING;
    else if (level >= CHOMSKY3_DEBUG_ERROR)
        severity = CHOMSKY3_SEVERITY_ERROR;

    chomsky3_log(severity, "%s:%d: %s: %s",
                 file ? file : "unknown", line,
                 function ? function : "unknown", message);
}
