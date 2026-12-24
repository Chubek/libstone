/* C11 6.5.16.1p1: assignment is permitted when both operands are pointers to
 * compatible function types. */
int add1(int x) { return x + 1; }

int main(void) {
    int (*p)(int) = add1;
    int (*q)(int) = p;
    (void)q;
    return p(0) - 1;
}
