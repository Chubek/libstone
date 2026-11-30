/* C11 6.5.7p3: the type of the result of a shift is that of the promoted
 * left operand. */
int main(void) {
    unsigned char uc = 1;
    short s = 1;

    _Static_assert(_Generic(uc << 1, int: 1, default: 0), "uchar shift promotes to int");
    _Static_assert(_Generic(s >> 1, int: 1, default: 0), "short shift promotes to int");
    _Static_assert(_Generic(1u << 1, unsigned int: 1, default: 0), "unsigned int shift stays");
    _Static_assert(_Generic(1L << 1, long: 1, default: 0), "long shift stays long");
    return 0;
}
