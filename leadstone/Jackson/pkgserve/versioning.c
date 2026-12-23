#include "dombuild/services.h"
#include <ctype.h>
#include <string.h>

/* Natural ordering of version components; exact versions remain authoritative. */
int dbld_version_compare(const char *a, const char *b) {
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            while (*a == '0') ++a;
            while (*b == '0') ++b;
            const char *ae = a, *be = b;
            while (isdigit((unsigned char)*ae)) ++ae;
            while (isdigit((unsigned char)*be)) ++be;
            if (ae - a != be - b) return ae - a > be - b ? 1 : -1;
            int rc = strncmp(a, b, (size_t)(ae - a));
            if (rc) return rc > 0 ? 1 : -1;
            a = ae; b = be;
        } else {
            if (*a != *b) return (unsigned char)*a > (unsigned char)*b ? 1 : -1;
            ++a; ++b;
        }
    }
    return *a ? 1 : *b ? -1 : 0;
}
