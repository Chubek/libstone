/* C11 6.5.16.1p1: assignment between pointers to incompatible object types is
 * a constraint violation. */
int main(void) {
    int x = 0;
    int *p = &x;
    char *q = p;
    (void)q;
    return 0;
}
