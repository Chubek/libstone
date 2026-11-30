/* C11 6.3.2.3p1: a pointer to void may be converted to or from a pointer to
 * any object type. */
int main(void) {
    int x = 0;
    char c = 0;
    void *v = &x;
    int *ip = v;
    char *cp = v;
    v = &c;
    (void)ip;
    (void)cp;
    return 0;
}
