/* C11 6.2.5p6: _Bool is an unsigned integer type that can store 0 and 1;
 * 6.3.1.2p1: conversion to _Bool yields 0 or 1. */
int main(void) {
    _Static_assert(sizeof(_Bool) == 1, "_Bool occupies one byte");
    _Static_assert((_Bool)0 == 0, "zero converts to 0");
    _Static_assert((_Bool)5 == 1, "nonzero converts to 1");
    _Static_assert((_Bool)0.5 == 1, "nonzero floating converts to 1");
    return 0;
}
