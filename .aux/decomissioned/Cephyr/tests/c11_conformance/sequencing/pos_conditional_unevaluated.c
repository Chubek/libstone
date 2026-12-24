/* C11 6.5.15p4: only one of the second and third operands of ?: is evaluated. */
int main(void) {
    _Static_assert((1 ? 2 : (1 / 0)) == 2, "only the selected arm is evaluated");
    _Static_assert((0 ? (1 / 0) : 3) == 3, "only the selected arm is evaluated");
    return 0;
}
