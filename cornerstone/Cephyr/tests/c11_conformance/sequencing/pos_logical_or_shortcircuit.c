/* C11 6.5.14p3: the || operator does not evaluate its right operand when the
 * left compares unequal to 0. */
int main(void) {
    _Static_assert((1 || (1 / 0)) == 1, "right operand of || is not evaluated");
    _Static_assert((0 || 0) == 0, "|| result");
    return 0;
}
