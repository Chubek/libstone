/* C11 6.3.2.3p6: a pointer may be converted to an integer type only with an
 * explicit cast. */
int main(void) {
    int x = 0;
    int *p = &x;
    long n = p;
    (void)n;
    return 0;
}
