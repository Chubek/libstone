/* C11 6.7.2p2: permitted type-specifier multisets; 6.2.5p4-5: rank/representation.
 * Positive: each declared type must be accepted and have the LP64 rank and size. */
long x;
unsigned char c;

int main(void) {
    _Static_assert(_Generic(x, long: 1, default: 0), "long object");
    _Static_assert(_Generic(c, unsigned char: 1, default: 0), "unsigned char object");
    _Static_assert(sizeof(short) == 2, "short is 16 bits");
    _Static_assert(sizeof(int) == 4, "int is 32 bits");
    _Static_assert(sizeof(long) == 8, "long is 64 bits");
    _Static_assert(sizeof(long long) == 8, "long long is 64 bits");
    _Static_assert(sizeof(signed char) == 1, "signed char is 8 bits");
    return 0;
}
