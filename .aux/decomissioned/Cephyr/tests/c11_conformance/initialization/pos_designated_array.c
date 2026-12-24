/* C11 6.7.9p17 and p19: array designators select elements; later initializers
 * override earlier ones for the same subobject. */
int main(void) {
    int a[4] = {[2] = 7, [0] = 1, [2] = 9};
    return (a[0] - 1) + (a[2] - 9) + a[1] + a[3];
}
