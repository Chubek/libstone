#ifndef SYSML_INTERP_H
#define SYSML_INTERP_H
#include "sysml.h"
#include <stdio.h>

/* Execute a parsed program with the reference tree-walking interpreter.
 * stdout receives program output. On failure, err (capacity errcap) receives a
 * diagnostic and the function returns 0; on success it returns 1 and stores in
 * *exit_status either the value of main (if integer) or 0. The AST and arena
 * must remain alive for the duration of the call. */
int interp_program(const Program *program, FILE *out, char *err, size_t errcap,
                   int *exit_status);

#endif
