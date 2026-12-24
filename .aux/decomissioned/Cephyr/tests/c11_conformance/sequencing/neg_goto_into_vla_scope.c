/* C11 6.8.6.1p1: a goto shall not jump from outside the scope of a
 * variable-length array to inside it. */
int main(void) {
    int n = 2;
    goto inside;
    {
        int a[n];
inside:
        a[0] = 1;
    }
    return 0;
}
