/* C11 6.6p6: an integer constant expression may only use the permitted
 * operands; an object value is not one of them. */
int main(void) {
    int x = 1;
    _Static_assert(x, "not an integer constant expression");
    return 0;
}
