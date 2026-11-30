/* C11 6.3.1.1p2: an object of integer type whose rank is less than or equal to
 * int and whose value range fits in int is promoted to int. */
int main(void) {
    char c = 1;
    signed char sc = 1;
    unsigned char uc = 1;
    short s = 1;
    unsigned short us = 1;
    _Bool b = 1;

    _Static_assert(_Generic(c + 0, int: 1, default: 0), "char promotes to int");
    _Static_assert(_Generic(sc + 0, int: 1, default: 0), "signed char promotes to int");
    _Static_assert(_Generic(uc + 0, int: 1, default: 0), "unsigned char promotes to int");
    _Static_assert(_Generic(s + 0, int: 1, default: 0), "short promotes to int");
    _Static_assert(_Generic(us + 0, int: 1, default: 0), "unsigned short promotes to int");
    _Static_assert(_Generic(b + 0, int: 1, default: 0), "_Bool promotes to int");
    _Static_assert(_Generic(-c, int: 1, default: 0), "unary minus promotes");
    _Static_assert(_Generic(~uc, int: 1, default: 0), "bitwise complement promotes");
    return 0;
}
