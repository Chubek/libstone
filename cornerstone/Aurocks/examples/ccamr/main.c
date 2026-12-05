#include <stdio.h>

#include "foobar.i"

void *yyparse(const char *input);

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    const char *value = yyparse(argv[1]);
    const char *message = command_diagnostic();
    if (message) {
        fprintf(stderr, "%s\n", message);
        return 1;
    }
    puts(value);
    return 0;
}
