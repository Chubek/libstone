/* C11 6.5.16.1p1: one operand may be a pointer to an object type and the other
 * a pointer to void, but not a pointer to a function type. */
int main(void) {
    void *v = 0;
    int (*f)(void) = v;
    (void)f;
    return 0;
}
