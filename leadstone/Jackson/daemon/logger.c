#include "dombuild/services.h"
#include <time.h>
#include <string.h>
void dbld_log(FILE *out, const char *event, const char *detail) {
    time_t now = time(NULL); struct tm tm; char timestamp[32];
    gmtime_r(&now, &tm); strftime(timestamp, sizeof timestamp, "%Y-%m-%dT%H:%M:%SZ", &tm);
    fprintf(out, "%s %s ", timestamp, event);
    /* One event per line, including diagnostics containing newlines. */
    for (const char *p = detail; *p; ++p) fputc(*p == '\n' || *p == '\r' ? ' ' : *p, out);
    fputc('\n', out); fflush(out);
}
