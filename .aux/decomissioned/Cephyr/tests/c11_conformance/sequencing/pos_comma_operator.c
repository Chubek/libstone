/* C11 6.5.17p2: the comma operator introduces a sequence point between its
 * operands. This fixture checks that the construct is accepted; actual
 * evaluation order is a runtime property not observed by -fsyntax-only. */
int main(void) {
    int a = 0;
    int b = (a = 1, a + 1);
    return b - 2;
}
