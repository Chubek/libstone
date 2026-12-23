#include "dombuild/service_internal.h"
#include <ctype.h>
#include <string.h>

static char *trim(char *p) {
    while (isspace((unsigned char)*p)) ++p;
    char *end = p + strlen(p);
    while (end > p && isspace((unsigned char)end[-1])) *--end = 0;
    return p;
}
int dbld_manifest_read(dbld_store *s, const char *path, dbld_package *p) {
    FILE *in = fopen(path, "r");
    if (!in) return dbld_fail(s, "cannot open manifest: %s", path);
    memset(p, 0, sizeof *p);
    char line[8192]; unsigned seen = 0; int rc = 0;
    while (fgets(line, sizeof line, in)) {
        char *key = trim(line);
        if (!*key || *key == '#') continue;
        char *eq = strchr(key, '=');
        if (!eq) { rc = dbld_fail(s, "manifest: expected key=value"); break; }
        *eq = 0; key = trim(key); char *value = trim(eq + 1);
        size_t len = strlen(value);
        if (len >= 2 && value[0] == '"' && value[len - 1] == '"') { value[len - 1] = 0; ++value; }
        char *target = NULL; size_t cap = 0; unsigned bit = 0;
        if (!strcmp(key, "name")) { target = p->name; cap = sizeof p->name; bit = 1; }
        else if (!strcmp(key, "version")) { target = p->version; cap = sizeof p->version; bit = 2; }
        else if (!strcmp(key, "source")) { target = p->source; cap = sizeof p->source; bit = 4; }
        else if (!strcmp(key, "sha256")) { target = p->sha256; cap = sizeof p->sha256; bit = 8; }
        else { rc = dbld_fail(s, "manifest: unknown field %s", key); break; }
        if (seen & bit || strlen(value) >= cap) { rc = dbld_fail(s, "manifest: duplicate or oversized %s", key); break; }
        seen |= bit; strcpy(target, value);
    }
    if (ferror(in)) rc = dbld_fail(s, "manifest read failed");
    fclose(in);
    if (!rc && ((seen & 7) != 7 || !dbld_valid_component(p->name) || !dbld_valid_component(p->version)))
        rc = dbld_fail(s, "manifest requires valid name, version, source");
    if (!rc && *p->sha256) {
        if (strlen(p->sha256) != 64) rc = dbld_fail(s, "sha256 must be 64 lowercase hexadecimal digits");
        for (const char *c = p->sha256; !rc && *c; ++c)
            if (!isdigit((unsigned char)*c) && !(*c >= 'a' && *c <= 'f')) rc = dbld_fail(s, "invalid sha256");
    }
    return rc;
}
int dbld_manifest_write(dbld_store *s, const dbld_package *p, const char *path) {
    FILE *out = fopen(path, "w");
    if (!out) return dbld_fail(s, "cannot write manifest: %s", path);
    int rc = fprintf(out, "name=%s\nversion=%s\nsource=%s\nsha256=%s\n", p->name, p->version, p->source, p->sha256) < 0 ? -1 : 0;
    if (fclose(out)) rc = -1;
    return rc ? dbld_fail(s, "manifest write failed") : 0;
}
