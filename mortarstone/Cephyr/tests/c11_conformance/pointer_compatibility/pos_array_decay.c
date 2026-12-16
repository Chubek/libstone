/* C11 6.3.2.1p3: an expression of array type is converted to a pointer to the
 * initial element except when it is the operand of sizeof, _Alignof, unary &,
 * or a string literal initializer. */
int main(void) {
    int a[3] = {0, 1, 2};
    int *p = a;
    _Static_assert(_Generic(a + 0, int *: 1, default: 0), "array decays in +");
    _Static_assert(_Generic(&a, int (*)[3]: 1, default: 0), "& suppresses decay");
    return p[1] - 1;
}
