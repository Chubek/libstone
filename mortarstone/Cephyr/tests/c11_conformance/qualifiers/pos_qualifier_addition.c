/* C11 6.5.16.1p1: a pointer to an unqualified type may be assigned to a
 * pointer to a qualified version of that type. */
int main(void) {
    int x = 0;
    int *p = &x;
    const int *cp = p;
    volatile int *vp = p;
    const volatile int *cvp = p;
    (void)cp;
    (void)vp;
    (void)cvp;
    return 0;
}
