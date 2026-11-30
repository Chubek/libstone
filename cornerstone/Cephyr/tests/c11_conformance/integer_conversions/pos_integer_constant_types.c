/* C11 6.4.4.1p5: the type of an integer constant is the first of the
 * corresponding list in which its value can be represented. */
int main(void) {
    _Static_assert(_Generic(2147483647, int: 1, default: 0), "INT_MAX is int");
    _Static_assert(_Generic(0x80000000, unsigned int: 1, default: 0), "0x80000000 is unsigned int");
    _Static_assert(_Generic(2147483648, long: 1, default: 0), "2147483648 is long");
    _Static_assert(_Generic(0xffffffffffffffff, unsigned long: 1, default: 0),
                   "all-ones 64-bit is unsigned long");
    _Static_assert(_Generic(1u, unsigned int: 1, default: 0), "u suffix selects unsigned int");
    _Static_assert(_Generic(1L, long: 1, default: 0), "L suffix selects long");
    return 0;
}
