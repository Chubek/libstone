#ifndef KERNCC_ARITHMETIC_H
#define KERNCC_ARITHMETIC_H
#if __STDC_VERSION__ != 201112L
#error KernCC example uses C11 preprocessing
#endif
int add(int a, int b);
int add(int a, int b) { return a + b; }
static inline unsigned sq(unsigned x) { return x * x; }
#endif
