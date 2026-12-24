/* C11 6.7.9p4: every expression in an initializer for an object with static
 * storage duration shall be a constant expression or a string literal. */
int f(void) { return 1; }

int main(void) {
    static int x = f();
    return x;
}
