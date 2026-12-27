#ifndef SHIBA30_INTEROP_FIXTURE_H
#define SHIBA30_INTEROP_FIXTURE_H
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
int32_t fixture_add(int32_t, int32_t);
double fixture_scale(double, double);
uint64_t fixture_echo(uint64_t);
int8_t fixture_narrow(int8_t);
bool fixture_flip(bool);
#ifdef __cplusplus
}
#endif
#endif
