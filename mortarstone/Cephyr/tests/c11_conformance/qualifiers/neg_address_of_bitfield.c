/* C11 6.5.3.2p1: the operand of unary & may not designate a bit-field. */
struct S { int a : 3; };

int main(void) {
    struct S s = {0};
    int *p = &s.a;
    (void)p;
    return 0;
}
