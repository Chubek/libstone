#ifndef WETSTONE_C_API_H
#define WETSTONE_C_API_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Version 1 ABI. Input is a complete WIR1 or WIR2 function. Returned text belongs to
   the caller and must be released with wetstone_free. No C++ exceptions cross. */
unsigned wetstone_abi_version(void);
int wetstone_analyze(const char *input,size_t length,unsigned long budget,char **output);
void wetstone_free(char *output);
#ifdef __cplusplus
}
#endif
#endif
