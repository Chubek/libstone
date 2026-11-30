/* C11 6.7.9p20: initializers for a subaggregate may omit the inner braces;
 * only enough initializers are consumed for that subaggregate. */
int main(void) {
    int a[2][2] = {1, 2, 3, 4};
    int b[2][2] = {{1, 2}, {3, 4}};
    return (a[1][1] - 4) + (b[0][1] - 2);
}
