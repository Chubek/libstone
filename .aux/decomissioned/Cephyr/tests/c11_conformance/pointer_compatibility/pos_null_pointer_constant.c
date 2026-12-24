/* C11 6.3.2.3p3: an integer constant expression with the value 0 may be
 * converted to a pointer (a null pointer constant). */
int main(void) {
    int *p = 0;
    void *v = 0;
    char *c = 0;
    (void)p;
    (void)v;
    (void)c;
    return 0;
}
