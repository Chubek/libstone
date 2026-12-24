/* C11 6.5.16.1p1: a pointer to an array is not compatible with a pointer to
 * its element type. */
int main(void) {
    int a[3];
    int *p = &a;
    (void)p;
    return 0;
}
