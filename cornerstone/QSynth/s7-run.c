#include <stdio.h>
#include "s7.h"

void qs_register_armory(s7_scheme *s7);

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs("usage: s7-run SCRIPT [ARG ...]\n", stderr);
        return 2;
    }

    s7_scheme *s7 = s7_init();
    qs_register_armory(s7);
    s7_define_variable(s7, "*script-file*", s7_make_string(s7, argv[1]));
    s7_pointer args = s7_make_vector(s7, argc - 2);
    s7_define_variable(s7, "*script-arguments*", args);
    for (int i = 2; i < argc; ++i)
        s7_vector_set(s7, args, i - 2, s7_make_string(s7, argv[i]));

    s7_pointer status = s7_eval_c_string(s7,
        "(catch #t"
        "  (lambda () (load *script-file*) (script-main (vector->list *script-arguments*)))"
        "  (lambda (tag info)"
        "    (format (current-error-port) \"~A: \" tag)"
        "    (if (and (pair? info) (string? (car info)))"
        "        (apply format (current-error-port) info)"
        "        (write info (current-error-port)))"
        "    (newline (current-error-port))"
        "    1))");
    return s7_is_integer(status) ? (int)s7_integer(status) : 1;
}
