/* C11 6.7.9p4: all expressions in an initializer for an object with static
 * storage duration shall be constant expressions or string literals. */
int f(void) { return 1; }

static int x = f();

int main(void) {
    return x;
}
