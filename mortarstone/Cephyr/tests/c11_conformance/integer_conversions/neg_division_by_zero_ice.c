/* C11 6.6p4: each constant expression shall evaluate to a constant that is in
 * the range of representable values for its type. */
int main(void) {
    _Static_assert((1 / 0) == 0, "division by zero");
    return 0;
}
