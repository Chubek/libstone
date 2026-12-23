#include "dombuild/services.h"
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "env")) {
        int handled;
        return dbld_services_cli(argc, argv, &handled);
    }
    /* dombuildctl status/watch/verify/prune are short forms of pool commands. */
    char **args = calloc((size_t)argc + 3, sizeof *args);
    if (!args) return 1;
    args[0] = argv[0]; args[1] = "pool";
    int n = 2;
    if (argc == 1) args[n++] = "status";
    else for (int i = 1; i < argc; ++i) args[n++] = argv[i];
    int handled, rc = dbld_services_cli(n, args, &handled);
    free(args); return handled ? rc : 2;
}
