/* C11 6.5.16.1p1: the left operand of a simple assignment must not be a
 * pointer to a qualified type when the right is a pointer to the
 * corresponding unqualified type (a qualifier may not be discarded). */
int main(void) {
    const int x = 0;
    const int *cp = &x;
    int *p = cp;
    (void)p;
    return 0;
}
