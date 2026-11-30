/* C11 6.5.13p3: the && operator guarantees left-to-right evaluation and does
 * not evaluate the right operand when the left compares equal to 0. An
 * unevaluated division by zero is therefore not a constant-expression error. */
int main(void) {
    _Static_assert((0 && (1 / 0)) == 0, "right operand of && is not evaluated");
    _Static_assert((1 && 1) == 1, "&& result");
    return 0;
}
