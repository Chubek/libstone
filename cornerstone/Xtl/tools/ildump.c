/* ildump - dump Xtl IL for a script (docs/il.md).
 *
 * Usage: ildump 'set a 1; expr {$a + 2}' | ildump file.tcl
 * Reads the script from argv[1] (or stdin with no arguments), lowers it to
 * IL, verifies, prints one instruction per line, and applies the constant
 * folder on request (--fold). Exit nonzero with a diagnostic on failure.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xtl.h"
#include "../src/il/il.h"

static char *read_stdin(void) {
    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    size_t n;
    if (!buf) return NULL;
    while ((n = fread(buf + len, 1, cap - len - 1, stdin)) > 0) {
        len += n;
        if (len + 1 >= cap) {
            cap *= 2;
            buf = (char *)realloc(buf, cap);
            if (!buf) return NULL;
        }
    }
    buf[len] = '\0';
    return buf;
}

static char *read_file(const char *path) {
    FILE *fp = fopen(path, "rb");
    char *buf;
    size_t cap = 4096, len = 0, n;
    if (!fp) return NULL;
    buf = (char *)malloc(cap);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    while ((n = fread(buf + len, 1, cap - len - 1, fp)) > 0) {
        len += n;
        if (len + 1 >= cap) {
            cap *= 2;
            buf = (char *)realloc(buf, cap);
            if (!buf) {
                fclose(fp);
                return NULL;
            }
        }
    }
    fclose(fp);
    buf[len] = '\0';
    return buf;
}

int main(int argc, char **argv) {
    const char *script = NULL;
    char *owned = NULL;
    int fold = 0;
    int arg = 1;
    Xtl_Interp *ip;
    Xtl_ILUnit *unit;
    char errbuf[256];
    int need;
    char *dump;
    if (arg < argc && strcmp(argv[arg], "--fold") == 0) {
        fold = 1;
        arg++;
    }
    if (arg < argc && strcmp(argv[arg], "-e") == 0 && arg + 1 < argc) {
        script = argv[arg + 1];
    } else if (arg < argc) {
        FILE *probe = fopen(argv[arg], "rb");
        if (probe) {
            fclose(probe);
            owned = read_file(argv[arg]);
            if (!owned) {
                fprintf(stderr, "ildump: cannot read '%s'\n", argv[arg]);
                return 1;
            }
            script = owned;
        } else {
            script = argv[arg];
        }
    } else {
        owned = read_stdin();
        if (!owned) {
            fprintf(stderr, "ildump: cannot read stdin\n");
            return 1;
        }
        script = owned;
    }
    ip = Xtl_CreateInterp();
    if (!ip) {
        fprintf(stderr, "ildump: cannot create interpreter\n");
        free(owned);
        return 1;
    }
    unit = Xtl_CompileScript(ip, script, errbuf, sizeof(errbuf));
    if (!unit) {
        fprintf(stderr, "ildump: %s\n", errbuf[0] ? errbuf : "lower failed");
        Xtl_DeleteInterp(ip);
        free(owned);
        return 1;
    }
    if (fold) {
        /* Constant folding is an IL-library pass (src/il/passes); the
         * tool links it like the tests do. The fold count goes to stderr
         * so stdout stays a clean dump. */
        int folds = Xtl_ILFoldConsts(unit);
        fprintf(stderr, "ildump: %d constant fold(s)\n", folds);
    }
    need = Xtl_DumpUnit(unit, NULL, 0);
    dump = (char *)malloc((size_t)(need > 0 ? need : 1));
    if (!dump) {
        fprintf(stderr, "ildump: out of memory\n");
        Xtl_FreeUnit(unit);
        Xtl_DeleteInterp(ip);
        free(owned);
        return 1;
    }
    Xtl_DumpUnit(unit, dump, need);
    fputs(dump, stdout);
    free(dump);
    Xtl_FreeUnit(unit);
    Xtl_DeleteInterp(ip);
    free(owned);
    return 0;
}
