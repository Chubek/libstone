/* C11 6.7.9p11: the initializer for a scalar is a single expression,
 * optionally enclosed in braces. */
int main(void) {
    int x = {1};
    double d = {2.0};
    int *p = {0};
    _Static_assert(sizeof x == sizeof(int), "scalar braces");
    return x + (int)d + (p != 0);
}
