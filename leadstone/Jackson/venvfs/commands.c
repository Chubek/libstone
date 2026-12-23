#include "dombuild/services.h"
#include "dombuild/gitbackend.h"
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>

int dbld_env_fetch_install(dbld_store *, const char *, const char *, int);
static int print_row(const dbld_package *p, void *arg) {
    (void)arg;
    printf("%s\t%s\t%s\t%lld\n", p->name, p->version, p->sha256, (long long)p->size);
    return 0;
}
static int verify_row(const dbld_package *p, void *arg) {
    dbld_store *s = arg; dbld_package full;
    return dbld_pool_get(s, p->name, p->version, &full) || dbld_pool_verify(s, &full);
}
static int number(const char *value, unsigned *out) {
    if (!value || !*value || *value == '-' || *value == '+') return -1;
    char *end; errno = 0;
    unsigned long n = strtoul(value, &end, 10);
    if (*end || errno || n > UINT_MAX) return -1;
    *out = (unsigned)n; return 0;
}
static void usage(void) {
    fputs("DOMBuild package/environment services\n"
          "  pool add NAME VERSION SOURCE\n"
          "  pool list [QUERY] | verify | prune | status\n"
          "  pool manifest NAME VERSION OUTPUT | backup OUTPUT\n"
          "  pool watch [--interval SECONDS] [--iterations COUNT]\n"
          "  fetch MANIFEST [--offline]\n"
          "  git backend | fetch --url URL --revision REV --destination DIR [--depth N]\n"
          "  git ls-remote URL\n"
          "  registry serve [--host 127.0.0.1] [--port 8765]\n"
          "  env create NAME [--backend rootfs|lxc|qemu] | remove NAME | list NAME | root NAME\n"
          "  env backend NAME [BACKEND] | start NAME | stop NAME | status NAME\n"
          "  env install ENV PACKAGE VERSION | fetch ENV MANIFEST\n"
          "  env exec ENV -- COMMAND [ARGS...] | mount ENV MOUNTPOINT\n"
          "  env termbox ENV NAME [--backend vm|c|native]\n"
          "  env serve ENV SOCKET | connect SOCKET -- root|status|backend|list\n"
          "  env connect SOCKET -- exec COMMAND [ARGS...]\n"
          "  seal encrypt|decrypt INPUT OUTPUT KEY_HEX\n"
          "Options: --store DIRECTORY (default: DOMBUILD_STORE or .dombuild)\n"
          "         --backend BACKEND (env create only; default: rootfs)\n", stderr);
}
int dbld_services_cli(int argc, char **argv, int *handled) {
    *handled = 0;
    if (argc < 2) return 0;
    /* Git transport needs no store, so it is dispatched before the catalogue
     * is opened; this is the command the composed-project driver invokes. */
    if (!strcmp(argv[1], "git")) return dbld_git_cli(argc, argv, handled);
    if (strcmp(argv[1], "pool") && strcmp(argv[1], "env") && strcmp(argv[1], "fetch") &&
        strcmp(argv[1], "registry") && strcmp(argv[1], "seal")) return 0;
    *handled = 1;
    char **args = calloc((size_t)argc + 1, sizeof *args);
    if (!args) return 1;
    const char *store = NULL, *host = "127.0.0.1", *backend = "rootfs";
    unsigned port = 8765, interval = 60, iterations = 0; int offline = 0, count = 0, raw = 0, bad = 0;
    for (int i = 2; i < argc; ++i) {
        const char *a = argv[i];
        if (!raw && !strcmp(a, "--")) { raw = 1; continue; }
        if (!raw && !strcmp(a, "--help")) { usage(); free(args); return 0; }
        if (!raw && !strcmp(a, "--offline")) { offline = 1; continue; }
        if (!raw && (!strcmp(a, "--store") || !strcmp(a, "--host") || !strcmp(a, "--port") || !strcmp(a, "--interval") || !strcmp(a, "--iterations") || !strcmp(a, "--backend"))) {
            if (++i == argc) { bad = 1; break; }
            if (!strcmp(a, "--store")) store = argv[i];
            else if (!strcmp(a, "--host")) host = argv[i];
            else if (!strcmp(a, "--backend")) backend = argv[i];
            else if (!strcmp(a, "--port")) bad = number(argv[i], &port);
            else if (!strcmp(a, "--interval")) bad = number(argv[i], &interval);
            else bad = number(argv[i], &iterations);
            if (bad) break;
        } else if (!raw && a[0] == '-') { bad = 1; break; }
        else args[count++] = argv[i];
    }
    if (bad || !count) { usage(); free(args); return 2; }
    dbld_store *s = NULL;
    if (dbld_open(store, &s)) { free(args); return 1; }
    int rc = -1; dbld_package p; const char *command = argv[1], *sub = args[0];
    if (!strcmp(command, "pool")) {
        if (!strcmp(sub, "add") && count == 4) {
            rc = dbld_pool_add(s, args[1], args[2], args[3], &p);
            if (!rc) print_row(&p, NULL);
        } else if (!strcmp(sub, "list") && count <= 2) rc = dbld_pool_search(s, count == 2 ? args[1] : "", print_row, NULL);
        else if (!strcmp(sub, "verify") && count == 1) rc = dbld_pool_search(s, "", verify_row, s);
        else if (!strcmp(sub, "prune") && count == 1) {
            int removed; rc = dbld_pool_prune(s, &removed);
            if (!rc) printf("removed=%d\n", removed);
        } else if (!strcmp(sub, "status") && count == 1) {
            printf("store=%s\n", dbld_store_root(s)); rc = dbld_pool_search(s, "", print_row, NULL);
        } else if (!strcmp(sub, "backup") && count == 2) rc = dbld_pool_backup(s, args[1]);
        else if (!strcmp(sub, "manifest") && count == 4) {
            rc = dbld_pool_get(s, args[1], args[2], &p);
            if (!rc) rc = dbld_manifest_write(s, &p, args[3]);
        } else if (!strcmp(sub, "watch") && count == 1) rc = dbld_pool_watch(s, interval, iterations);
        else usage();
    } else if (!strcmp(command, "fetch") && count == 1) {
        rc = dbld_fetch(s, args[0], offline, &p); if (!rc) print_row(&p, NULL);
    } else if (!strcmp(command, "registry") && !strcmp(sub, "serve") && count == 1) rc = dbld_registry_serve(s, host, port);
    else if (!strcmp(command, "seal") && count == 4 && (!strcmp(sub, "encrypt") || !strcmp(sub, "decrypt")))
        rc = dbld_seal(s, args[1], args[2], args[3], !strcmp(sub, "decrypt"));
    else if (!strcmp(command, "env")) {
        if (!strcmp(sub, "termbox") && count == 3)
            rc = dbld_env_compile_termbox(s, args[1], args[2], !strcmp(backend, "rootfs") ? "vm" : backend, getenv("TERMBOX_DIRECTORY"));
        else if (!strcmp(sub, "create") && count == 2) rc = dbld_env_create_ex(s, args[1], backend);
        else if (!strcmp(sub, "remove") && count == 2) rc = dbld_env_remove(s, args[1]);
        else if (!strcmp(sub, "backend") && count == 2) {
            char current[32]; rc = dbld_env_backend(s, args[1], current, sizeof current); if (!rc) puts(current);
        } else if (!strcmp(sub, "backend") && count == 3) rc = dbld_env_set_backend(s, args[1], args[2]);
        else if (!strcmp(sub, "start") && count == 2) rc = dbld_env_start(s, args[1]);
        else if (!strcmp(sub, "stop") && count == 2) rc = dbld_env_stop(s, args[1]);
        else if (!strcmp(sub, "status") && count == 2) {
            char status[32]; rc = dbld_env_status(s, args[1], status, sizeof status); if (!rc) puts(status);
        } else if (!strcmp(sub, "install") && count == 4) rc = dbld_env_install(s, args[1], args[2], args[3]);
        else if (!strcmp(sub, "fetch") && count == 3) rc = dbld_env_fetch_install(s, args[1], args[2], offline);
        else if (!strcmp(sub, "list") && count == 2) rc = dbld_env_search(s, args[1], print_row, NULL);
        else if (!strcmp(sub, "root") && count == 2) {
            char root[4096]; rc = dbld_env_root(s, args[1], root, sizeof root); if (!rc) puts(root);
        } else if (!strcmp(sub, "exec") && count >= 3) rc = dbld_env_exec(s, args[1], args + 2);
        else if (!strcmp(sub, "mount") && count == 3) rc = dbld_env_mount(s, args[1], args[2]);
        else if (!strcmp(sub, "serve") && count == 3) rc = dbld_env_serve(s, args[1], args[2]);
        else if (!strcmp(sub, "connect") && count >= 3) rc = dbld_env_connect(s, args[1], args + 2);
        else usage();
    } else usage();
    if (rc) fprintf(stderr, "DOMBuild: %s\n", *dbld_error(s) ? dbld_error(s) : "invalid service command");
    dbld_close(s); free(args); return rc ? 1 : 0;
}
